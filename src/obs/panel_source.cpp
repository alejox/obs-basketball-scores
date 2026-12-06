#include "obs/panel_source.hpp"

#include "core/league_catalog.hpp"
#include "core/replay.hpp"
#include "feed/details_feed.hpp"
#include "feed/match_feed.hpp"
#include "obs/match_picker.hpp"
#include "obs/services.hpp"
#include "render/panel_builder.hpp"
#include "render/panel_painter.hpp"
#include "ui/support_dialog.hpp"

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <plugin-support.h>

#include <QImage>
#include <QWidget>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

namespace bscore::obs {
namespace {

using render::PanelContent;

constexpr const char *kViewKey = "view";
constexpr const char *kBallKey = "ball";
constexpr const char *kBallTestKey = "ball_test";
// How long the ball takes from the shot to the rim.
constexpr double kBallSeconds = 1.4;
constexpr const char *kRowsKey = "rows";
constexpr const char *kWidthKey = "width";
constexpr const char *kDefaultLeague = "nba";
// The latest shot's ring pulses this often; the frame is repainted ~15 times a second.
constexpr double kPulseSeconds = 1.6;
constexpr double kAnimationStep = 1.0 / 15.0;

// One OBS source type per panel.
struct PanelType {
	PanelContent content;
	const char *source_id;
	const char *name_key;
	long long default_width;
	long long default_rows; // 0: no rows setting
};

const PanelType kTypes[] = {
	{PanelContent::ShotChart, "basketball_court_source", "Panel.Source.Court", 960, 0},
	{PanelContent::Feed, "basketball_feed_source", "Panel.Source.Feed", 520, 6},
	{PanelContent::Stats, "basketball_stats_source", "Panel.Source.Stats", 800, 0},
	{PanelContent::Linescore, "basketball_linescore_source", "Panel.Source.Linescore", 800, 0},
	{PanelContent::WinProbability, "basketball_chance_source", "Panel.Source.Chance", 960, 0},
	{PanelContent::Leaders, "basketball_leaders_source", "Panel.Source.Leaders", 800, 0},
	{PanelContent::Table, "basketball_table_source", "Panel.Source.Table", 600, 10},
	{PanelContent::Round, "basketball_round_source", "Panel.Source.Round", 560, 8},
};

// League panels follow a league; the match only highlights its teams.
bool uses_match(PanelContent c)
{
	return c != PanelContent::Table && c != PanelContent::Round;
}

// Panels drawn from the scoreboard alone, with no game summary to download (the score
// by period needs the plays only while it replays).
bool needs_summary(PanelContent c)
{
	return uses_match(c) && c != PanelContent::Linescore;
}

// The panels that go back in time with the dock's replays.
bool follows_replay(PanelContent c)
{
	return c == PanelContent::ShotChart || c == PanelContent::Feed || c == PanelContent::WinProbability ||
	       c == PanelContent::Linescore;
}

QString text(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

struct PanelSource {
	obs_source_t *source = nullptr;
	const PanelType *type = nullptr;

	std::mutex update_mutex; // update (UI), tick (video)
	render::CourtView view = render::CourtView::TopDown;
	std::string league;
	std::string match_id;
	LinkState link;
	size_t rows = 10;
	std::unique_ptr<MatchFeed> feed;
	std::unique_ptr<DetailsFeed> details;

	FeedSnapshot snapshot;
	uint64_t seen_revision = std::numeric_limits<uint64_t>::max();
	DetailsFeed::Snapshot data;
	uint64_t seen_data = std::numeric_limits<uint64_t>::max();
	uint64_t seen_images = std::numeric_limits<uint64_t>::max();
	std::unordered_map<std::string, QImage> images;
	double time = 0, since_paint = 0;
	bool ball = true;         // fly the ball to the rim on every new shot
	int ball_sequence = -1;   // the latest shot the ball flew to
	double ball_started = -1e9;
	double ball_test_started = -1e9; // "test": replays the latest shot from this moment
	ReplayCursor replay;             // the dock's, as last read
	double replay_started = -1e9;
	std::shared_ptr<const GameDetails> replay_details; // the game cut at the replayed play
	uint64_t replay_details_data = 0, replay_details_revision = 0;
	bool dirty = true;

	std::atomic<uint32_t> width{960};
	std::atomic<uint32_t> height{682};

	std::mutex image_mutex;
	QImage frame;
	bool frame_dirty = false;

	gs_texture_t *texture = nullptr;
	uint32_t texture_width = 0, texture_height = 0;

	PanelContent content() const { return type->content; }
};

uint32_t height_for(PanelContent content, uint32_t width, size_t rows)
{
	const QSize natural = render::panel_natural_size(content, rows);
	return static_cast<uint32_t>(std::clamp<long long>(
		std::llround(static_cast<double>(width) * natural.height() / natural.width()), 16, 4096));
}

// Caller holds update_mutex.
QImage image_for(PanelSource &self, const std::string &url)
{
	if (url.empty())
		return {};
	if (const auto it = self.images.find(url); it != self.images.end())
		return it->second;
	ImageStore *store = image_store();
	if (!store)
		return {};
	const auto bytes = store->get(url);
	if (!bytes)
		return {};
	QImage image = QImage::fromData(reinterpret_cast<const uchar *>(bytes->data()), static_cast<int>(bytes->size()));
	if (!image.isNull())
		image = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
	self.images[url] = image;
	return image;
}

QString period_name(int period, bool halves)
{
	const int regular = halves ? 2 : 4;
	if (period > regular)
		return text("Basket.Period.Overtime").arg(period - regular);
	return text(halves ? "Basket.Period.Half" : "Basket.Period.Quarter").arg(period);
}

render::PanelLabels labels()
{
	render::PanelLabels l;
	l.no_shots = text("Panel.NoShots");
	l.made = text("Panel.Shot.Made");
	l.missed = text("Panel.Shot.Missed");
	l.three_made = text("Panel.Shot.ThreeMade");
	l.three_missed = text("Panel.Shot.ThreeMissed");
	l.field_goals = text("Panel.Stat.FieldGoals");
	l.three_points = text("Panel.Stat.Threes");
	l.free_throws = text("Panel.Stat.FreeThrows");
	l.rebounds = text("Panel.Stat.Rebounds");
	l.assists = text("Panel.Stat.Assists");
	l.steals = text("Panel.Stat.Steals");
	l.blocks = text("Panel.Stat.Blocks");
	l.turnovers = text("Panel.Stat.Turnovers");
	l.points_in_paint = text("Panel.Stat.Paint");
	const char *headers[5] = {"Panel.Table.Won", "Panel.Table.Lost", "Panel.Table.Pct", "Panel.Table.Behind",
				  "Panel.Table.Streak"};
	for (int i = 0; i < 5; ++i)
		l.table_header[i] = text(headers[i]);
	l.chance_title = text("Panel.Chance.Title");
	l.lead_title = text("Panel.Chance.Lead");
	l.points = text("Panel.Leaders.Points");
	l.rebounds_leader = text("Panel.Leaders.Rebounds");
	l.assists_leader = text("Panel.Leaders.Assists");
	l.total = text("Panel.Linescore.Total");
	l.round_title = text("Panel.Round.Title");
	l.spanish = QString::fromUtf8(obs_get_locale()).startsWith(QStringLiteral("es"));
	l.period_name = period_name;
	return l;
}

QString status_text(const Match &match)
{
	const QLocale locale = obs_locale();
	switch (match.state) {
	case MatchState::Live:
	case MatchState::HalfTime:
		return game_status(match);
	case MatchState::Interrupted:
		return text("Football.Status.Interrupted");
	case MatchState::Finished:
		return text("Football.Status.FullTime");
	case MatchState::Postponed:
		return text("Football.Status.Postponed");
	case MatchState::Scheduled:
		return day_label(match.start_utc, locale) + QStringLiteral(" · ") + kickoff_time(match.start_utc, locale);
	}
	return {};
}

// The catalog league a match belongs to: the chosen one, or its own with "all leagues".
std::string league_of(const PanelSource &self, const std::optional<Match> &match)
{
	if (self.league != kAllLeagues)
		return self.league;
	if (!match)
		return {};
	const League *own = find_league_by_espn_id(match->league_id);
	return own ? own->slug : std::string();
}

QString league_name(const std::string &slug)
{
	const League *league = find_league(slug);
	return QString::fromStdString(league ? league->name : slug);
}

QString waiting_message(const PanelSource &self)
{
	switch (self.snapshot.status) {
	case FeedStatus::NoMatches:
		return text("Football.Message.NoMatches");
	case FeedStatus::NotFound:
		return text("Football.Message.NotFound");
	case FeedStatus::Error:
		return text("Football.Message.Error");
	default:
		return text("Football.Message.Loading");
	}
}

// The game as it stood at the replayed play. Caller holds update_mutex.
const GameDetails &replayed_details(PanelSource &self)
{
	if (!self.replay_details || self.replay_details_data != self.data.revision ||
	    self.replay_details_revision != self.replay.revision) {
		self.replay_details =
			std::make_shared<const GameDetails>(details_until(*self.data.details, self.replay.sequence));
		self.replay_details_data = self.data.revision;
		self.replay_details_revision = self.replay.revision;
	}
	return *self.replay_details;
}

// The source shows the dock's replay. Caller holds update_mutex.
bool on_replay(const PanelSource &self)
{
	const std::optional<Match> &match = self.snapshot.match;
	return match && follows_replay(self.content()) && self.replay.replaying(match->id) && self.data.details &&
	       find_play(self.data.details->plays, self.replay.sequence) != nullptr;
}

// Caller holds update_mutex.
render::PanelView build_view(PanelSource &self)
{
	render::PanelView view;
	view.content = self.content();
	view.court_view = self.view;
	if (self.league.empty()) {
		view.message = text("Football.Message.ChooseLeague");
		return view;
	}
	const std::optional<Match> &match = self.snapshot.match;
	const Match *match_ptr = match ? &*match : nullptr;
	auto lookup = [&self](const std::string &url) { return image_for(self, url); };
	const render::PanelLabels l = labels();
	const std::string own_league = league_of(self, match);

	// League panels: no game needed.
	switch (self.content()) {
	case PanelContent::Table: {
		if (!self.data.standings || self.data.standings->empty()) {
			view.message = own_league.empty() && self.league == kAllLeagues ? waiting_message(self)
											 : text("Football.Message.Loading");
			return view;
		}
		const StandingsGroup *group = group_for_teams(*self.data.standings, match ? match->home.id : "",
							      match ? match->away.id : "");
		if (!group) {
			view.message = text("Panel.NoTable");
			return view;
		}
		view.has_data = true;
		render::fill_table(view, *group, match_ptr, self.rows, l, lookup);
		view.rows = self.rows;
		return view;
	}
	case PanelContent::Round:
		if (!self.data.round) {
			view.message = text("Football.Message.Loading");
			return view;
		}
		if (self.data.round->matches.empty()) {
			view.message = text("Panel.NoRound");
			return view;
		}
		view.has_data = true;
		render::fill_round(
			view, *self.data.round, match_ptr, self.rows, league_name(own_league),
			[](const Match &m) {
				return m.state == MatchState::Scheduled ? day_label(m.start_utc, obs_locale()) : status_text(m);
			},
			[](const Match &m) {
				return m.started() ? score_text(m) : kickoff_time(m.start_utc, obs_locale());
			},
			l, lookup);
		return view;
	default:
		break;
	}

	if (!match) {
		view.message = waiting_message(self);
		return view;
	}
	view.has_data = true;
	render::fill_teams(view, *match, lookup);
	view.status = status_text(*match);
	const bool replay = on_replay(self);
	const GameDetails *d_ptr = replay ? &replayed_details(self) : self.data.details.get();
	const Play *replayed = replay ? find_play(d_ptr->plays, self.replay.sequence) : nullptr;
	if (replayed) {
		// The score as it stood right after the play.
		if (match->started()) {
			view.home.score = QString::number(replayed->home_score);
			view.away.score = QString::number(replayed->away_score);
		}
		if (self.replay.badge) {
			view.replay = true;
			view.status = text("Replay.Badge") + QStringLiteral(" · ") +
				      period_name(replayed->period, render::plays_halves(*match));
			if (!replayed->clock.empty())
				view.status += QStringLiteral(" ") + QString::fromStdString(replayed->clock);
		}
	}
	view.live = match->in_progress();
	view.blink = !view.live || std::fmod(self.time, 1.0) < 0.6 ? 1.0 : 0.25;
	view.pulse = std::fmod(self.time, kPulseSeconds) / kPulseSeconds;
	view.no_shots = l.no_shots;
	// Advertising boards of the perspective arena.
	view.board_text = league_name(own_league).toUpper() + QStringLiteral("   ·   AC BASKETBALL SCORES");

	if (self.content() == PanelContent::Linescore) {
		render::fill_linescore(view, *match, l);
		if (replayed) {
			// The points of each period up to the play, from the plays' running score.
			const PeriodPoints points = period_points(d_ptr->plays);
			view.home_periods.clear();
			view.away_periods.clear();
			for (const int p : points.home)
				view.home_periods.push_back(QString::number(p));
			for (const int p : points.away)
				view.away_periods.push_back(QString::number(p));
		}
		return view;
	}
	if (!self.data.details) {
		if (self.content() != PanelContent::ShotChart) {
			view.has_data = false;
			view.message = text("Football.Message.Loading");
		}
		return view;
	}
	const GameDetails &d = *d_ptr;
	switch (self.content()) {
	case PanelContent::ShotChart: {
		render::fill_shot_chart(view, d, *match, l);
		if (replayed) {
			// The ball flies to the replayed shot at the dock's speed, every time a button
			// sends it. A play with no place on the court (a steal) has no flight.
			const double seconds = kBallSeconds / std::max(0.25, self.replay.speed);
			view.ball_progress = replayed->has_position
						     ? std::clamp((self.time - self.replay_started) / seconds, 0.0, 1.0)
						     : 1.0;
			break;
		}
		// The newest shot's sequence: a new one sends the ball to the rim (not on the first load).
		int newest = -1;
		for (auto it = d.plays.rbegin(); it != d.plays.rend(); ++it) {
			if (it->has_position) {
				newest = it->sequence;
				break;
			}
		}
		if (newest != self.ball_sequence) {
			self.ball_started = self.ball_sequence < 0 ? -1e9 : self.time;
			self.ball_sequence = newest;
		}
		const double started = std::max(self.ball_started, self.ball_test_started);
		view.ball_progress = self.ball ? std::clamp((self.time - started) / kBallSeconds, 0.0, 1.0) : 1.0;
		break;
	}
	case PanelContent::Feed:
		render::fill_feed(view, d, *match, self.rows, l);
		if (view.feed.empty()) {
			view.has_data = false;
			view.message = text("Panel.NoFeed");
		}
		break;
	case PanelContent::Stats:
		render::fill_stats(view, d, l);
		if (view.stats.empty()) {
			view.has_data = false;
			view.message = text("Panel.NoStats");
		}
		break;
	case PanelContent::WinProbability:
		render::fill_win_probability(view, d, l);
		if (replayed) {
			// Keep the whole game's scale: the line stops where the game was.
			const GameDetails &whole = *self.data.details;
			view.series_span = !whole.win_probability.empty() ? whole.win_probability.size()
									  : lead_series(whole.plays).size();
			if (view.chance.empty() && !whole.win_probability.empty()) {
				// Before the first point of the chance: an empty chart, not the lead.
				view.lead.clear();
				view.chance_title = l.chance_title;
			}
		}
		if (view.chance.empty() && view.lead.size() < 2 && !replayed) {
			view.has_data = false;
			view.message = text("Panel.NoChance");
		}
		break;
	case PanelContent::Leaders:
		render::fill_leaders(view, d, l, lookup);
		if (view.leaders.empty()) {
			view.has_data = false;
			view.message = text("Panel.NoLeaders");
		}
		break;
	default:
		break;
	}
	return view;
}

// Caller holds update_mutex.
void repaint_locked(PanelSource &self)
{
	const render::PanelView view = build_view(self);
	QImage image = render::paint_panel(view, QSize(int(self.width), int(self.height)));
	std::lock_guard lock(self.image_mutex);
	self.frame = std::move(image);
	self.frame_dirty = true;
}

// ---------------------------------------------------------------------------
// Source callbacks

void panel_update(void *data, obs_data_t *settings)
{
	auto *self = static_cast<PanelSource *>(data);
	std::unique_ptr<MatchFeed> old_feed;
	{
		std::lock_guard lock(self->update_mutex);
		const PanelType &type = *self->type;
		const Selection chosen = sync_on_update(settings, self->link, {self->league, self->match_id}, true);
		const std::string &league = chosen.league;
		const std::string &match_id = chosen.match;
		self->ball = obs_data_get_bool(settings, kBallKey);
		self->view = std::string(obs_data_get_string(settings, kViewKey)) == "perspective"
				     ? render::CourtView::Perspective
				     : render::CourtView::TopDown;
		const long long rows = obs_data_get_int(settings, kRowsKey);
		self->rows = static_cast<size_t>(std::clamp<long long>(rows > 0 ? rows : std::max(type.default_rows, 1LL), 1, 40));
		const long long width = obs_data_get_int(settings, kWidthKey);
		self->width = static_cast<uint32_t>(std::clamp(width > 0 ? width : type.default_width, 160LL, 4096LL));
		self->height = height_for(type.content, self->width, type.default_rows ? self->rows : 0);
		if (!self->feed || league != self->league || match_id != self->match_id) {
			self->league = league;
			self->match_id = match_id;
			old_feed = std::move(self->feed);
			if (!league.empty())
				self->feed = std::make_unique<MatchFeed>(FeedConfig{league, match_id}, http_get(), now_seconds);
			self->snapshot = FeedSnapshot{};
			self->seen_revision = std::numeric_limits<uint64_t>::max();
			self->ball_sequence = -1; // another game: no flight from the old one
		}
		self->dirty = true;
	}
	old_feed.reset();
}

void panel_tick(void *data, float seconds)
{
	auto *self = static_cast<PanelSource *>(data);
	std::lock_guard lock(self->update_mutex);
	self->time += seconds;
	self->since_paint += seconds;
	sync_on_tick(self->source, self->link, {self->league, self->match_id}, true);

	if (self->feed) {
		FeedSnapshot snapshot = self->feed->snapshot();
		if (snapshot.revision != self->seen_revision) {
			self->seen_revision = snapshot.revision;
			self->snapshot = std::move(snapshot);
			self->dirty = true;
		}
	}

	// What the details feed follows depends on the panel.
	DetailsTarget target;
	const std::string own = league_of(*self, self->snapshot.match);
	// The dock's replays.
	const ReplayCursor cursor = replay_channel().get();
	if (cursor.revision != self->replay.revision || cursor.speed != self->replay.speed ||
	    cursor.badge != self->replay.badge) {
		if (cursor.revision != self->replay.revision) {
			self->replay_started = self->time;
		}
		self->replay = cursor;
		self->dirty = true;
	}
	const bool replaying = self->snapshot.match && follows_replay(self->content()) &&
			       self->replay.replaying(self->snapshot.match->id);
	const bool wants_summary = needs_summary(self->content()) ||
				   (replaying && self->content() == PanelContent::Linescore);
	if (wants_summary && self->snapshot.match) {
		const Match &match = *self->snapshot.match;
		target.summary_league = own.empty() ? self->league : own;
		target.event_id = match.id;
		target.live = match.in_progress() ||
			      (match.state == MatchState::Scheduled && match.start_utc - now_seconds() < 600);
	}
	if (self->content() == PanelContent::Table)
		target.standings_league = own;
	if (self->content() == PanelContent::Round)
		target.round_league = own;
	self->details->set_target(target);
	DetailsFeed::Snapshot fresh = self->details->snapshot();
	if (fresh.revision != self->seen_data) {
		self->seen_data = fresh.revision;
		self->data = std::move(fresh);
		self->dirty = true;
	}

	if (ImageStore *store = image_store()) {
		const uint64_t generation = store->generation();
		if (generation != self->seen_images) {
			self->seen_images = generation;
			self->dirty = true;
		}
	}

	// The court and the blinking dots animate while the game is on, during a test and
	// while the ball flies to a replayed shot.
	const bool testing = self->time - self->ball_test_started < kBallSeconds + 0.2;
	const bool flying = replaying && self->content() == PanelContent::ShotChart &&
			    self->time - self->replay_started < kBallSeconds / std::max(0.25, self->replay.speed) + 0.2;
	const bool animated = testing || flying ||
			      (self->snapshot.match && self->snapshot.match->in_progress() && uses_match(self->content()));
	if (animated && self->since_paint >= kAnimationStep)
		self->dirty = true;

	if (self->dirty) {
		self->dirty = false;
		self->since_paint = 0;
		repaint_locked(*self);
	}
}

void upload_if_dirty(PanelSource &self)
{
	std::lock_guard lock(self.image_mutex);
	if (!self.frame_dirty || self.frame.isNull())
		return;
	self.frame_dirty = false;
	const auto width = static_cast<uint32_t>(self.frame.width());
	const auto height = static_cast<uint32_t>(self.frame.height());
	const uint8_t *bits = self.frame.constBits();
	const auto line_size = static_cast<uint32_t>(self.frame.bytesPerLine());
	if (self.texture && self.texture_width == width && self.texture_height == height) {
		gs_texture_set_image(self.texture, bits, line_size, false);
		return;
	}
	gs_texture_destroy(self.texture);
	self.texture = gs_texture_create(width, height, GS_BGRA, 1, &bits, GS_DYNAMIC);
	self.texture_width = self.texture ? width : 0;
	self.texture_height = self.texture ? height : 0;
}

void panel_render(void *data, gs_effect_t *effect)
{
	auto *self = static_cast<PanelSource *>(data);
	upload_if_dirty(*self);
	if (!self->texture)
		return;
	const bool previous_srgb = gs_framebuffer_srgb_enabled();
	gs_enable_framebuffer_srgb(true);
	gs_blend_state_push();
	gs_blend_function(GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);
	gs_effect_set_texture_srgb(gs_effect_get_param_by_name(effect, "image"), self->texture);
	gs_draw_sprite(self->texture, 0, self->texture_width, self->texture_height);
	gs_blend_state_pop();
	gs_enable_framebuffer_srgb(previous_srgb);
}

uint32_t panel_width(void *data)
{
	return static_cast<PanelSource *>(data)->width;
}

uint32_t panel_height(void *data)
{
	return static_cast<PanelSource *>(data)->height;
}

void *panel_create(obs_data_t *settings, obs_source_t *source)
{
	auto *self = new PanelSource();
	self->source = source;
	self->type = static_cast<const PanelType *>(obs_source_get_type_data(source));
	self->details = std::make_unique<DetailsFeed>(http_get(), now_seconds);
	panel_update(self, settings);
	return self;
}

void panel_destroy(void *data)
{
	auto *self = static_cast<PanelSource *>(data);
	std::unique_ptr<MatchFeed> feed;
	std::unique_ptr<DetailsFeed> details;
	{
		std::lock_guard lock(self->update_mutex);
		feed = std::move(self->feed);
		details = std::move(self->details);
	}
	feed.reset();
	details.reset(); // joins the workers
	obs_enter_graphics();
	gs_texture_destroy(self->texture);
	obs_leave_graphics();
	delete self;
}

void panel_defaults(void *type_data, obs_data_t *settings)
{
	const PanelType &t = *static_cast<const PanelType *>(type_data);
	obs_data_set_default_string(settings, kLeagueKey, kDefaultLeague);
	obs_data_set_default_bool(settings, kLinkedKey, true);
	obs_data_set_default_string(settings, kMatchKey, "");
	obs_data_set_default_string(settings, kViewKey, "topdown");
	obs_data_set_default_bool(settings, kBallKey, true);
	obs_data_set_default_int(settings, kRowsKey, t.default_rows);
	obs_data_set_default_int(settings, kWidthKey, t.default_width);
}

bool ball_test_clicked(obs_properties_t *, obs_property_t *, void *data)
{
	if (auto *self = static_cast<PanelSource *>(data)) {
		std::lock_guard lock(self->update_mutex);
		self->ball_test_started = self->time;
		self->dirty = true;
	}
	return false;
}

bool support_clicked(obs_properties_t *, obs_property_t *, void *)
{
	ui::run_support_dialog(static_cast<QWidget *>(obs_frontend_get_main_window()));
	return false;
}

obs_properties_t *panel_properties(void *data, void *type_data)
{
	auto *self = static_cast<PanelSource *>(data);
	const PanelType &type = *static_cast<const PanelType *>(type_data);
	std::string league = kDefaultLeague;
	std::string selected;
	if (self) {
		obs_data_t *settings = obs_source_get_settings(self->source);
		league = obs_data_get_string(settings, kLeagueKey);
		selected = obs_data_get_string(settings, kMatchKey);
		obs_data_release(settings);
	}
	obs_properties_t *props = obs_properties_create();
	add_league_and_match(props, league, selected);
	if (!uses_match(type.content)) {
		// League panels: the game only picks which teams to highlight.
		obs_property_set_long_description(obs_properties_get(props, kMatchKey),
						  obs_module_text("Panel.MatchHighlight"));
	}
	if (type.content == PanelContent::ShotChart) {
		obs_property_t *view = obs_properties_add_list(props, kViewKey, obs_module_text("Panel.View"),
							       OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
		obs_property_list_add_string(view, obs_module_text("Panel.View.TopDown"), "topdown");
		obs_property_list_add_string(view, obs_module_text("Panel.View.Perspective"), "perspective");
		obs_property_t *ball = obs_properties_add_bool(props, kBallKey, obs_module_text("Panel.Ball"));
		obs_property_set_long_description(ball, obs_module_text("Panel.Ball.Help"));
		if (self)
			obs_properties_add_button2(props, kBallTestKey, obs_module_text("Panel.Ball.Test"), ball_test_clicked,
						   self);
	}
	if (type.default_rows > 0)
		obs_properties_add_int(props, kRowsKey, obs_module_text("Panel.Rows"), 3, 30, 1);
	obs_properties_add_int(props, kWidthKey, obs_module_text("Football.Width"), 160, 4096, 10);
	const std::string support = std::string("☕ ") + obs_module_text("Support.Link");
	obs_properties_add_button2(props, "support", support.c_str(), support_clicked, nullptr);
	return props;
}

const char *panel_name(void *type_data)
{
	const PanelType *type = static_cast<const PanelType *>(type_data);
	return obs_module_text(type ? type->name_key : "Panel.Source");
}

void register_one(const char *id, const PanelType *type, uint32_t caps)
{
	obs_source_info info = {};
	info.id = id;
	info.type = OBS_SOURCE_TYPE_INPUT;
	info.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_SRGB | caps;
	info.icon_type = OBS_ICON_TYPE_TEXT;
	info.type_data = const_cast<PanelType *>(type);
	info.get_name = panel_name;
	info.create = panel_create;
	info.destroy = panel_destroy;
	info.update = panel_update;
	info.get_defaults2 = panel_defaults;
	info.get_properties2 = panel_properties;
	info.get_width = panel_width;
	info.get_height = panel_height;
	info.video_tick = panel_tick;
	info.video_render = panel_render;
	obs_register_source(&info);
}

} // namespace

void register_panel_source()
{
	for (const PanelType &type : kTypes)
		register_one(type.source_id, &type, 0);
}

} // namespace bscore::obs
