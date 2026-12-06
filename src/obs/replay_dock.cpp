#include "obs/replay_dock.hpp"

#include "core/league_catalog.hpp"
#include "core/narration.hpp"
#include "core/replay.hpp"
#include "feed/details_feed.hpp"
#include "feed/match_feed.hpp"
#include "obs/match_picker.hpp"
#include "obs/services.hpp"
#include "render/panel_builder.hpp"

#include <obs-frontend-api.h>
#include <obs-hotkey.h>
#include <obs-module.h>
#include <plugin-support.h>
#include <util/platform.h>

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QPointer>
#include <QPushButton>
#include <QScrollBar>
#include <QStyle>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <functional>
#include <iterator>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace bscore::obs {
namespace {

constexpr const char *kDockId = "basketball_replay_dock";
constexpr const char *kKofiUrl = "https://ko-fi.com/alejoxcode";
constexpr const char *kOptionsFile = "replay-dock.json";
constexpr int kPollMs = 500;
// An automatic replay goes back to the live game after this long: plays come fast.
constexpr int kAutoReturnMs = 8000;
constexpr int kFilterCount = 5;

const QColor kAmber(245, 165, 36);
const QColor kRed(225, 29, 46);

QString text(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

bool spanish()
{
	return QString::fromUtf8(obs_get_locale()).startsWith(QStringLiteral("es"));
}

struct HotkeyDef {
	const char *name;
	const char *text_key;
	ReplayStep step;
};

const HotkeyDef kHotkeys[] = {
	{"basketball_replay_first", "Replay.Hotkey.First", ReplayStep::First},
	{"basketball_replay_previous", "Replay.Hotkey.Previous", ReplayStep::Previous},
	{"basketball_replay_repeat", "Replay.Hotkey.Repeat", ReplayStep::Repeat},
	{"basketball_replay_next", "Replay.Hotkey.Next", ReplayStep::Next},
	{"basketball_replay_live", "Replay.Hotkey.Live", ReplayStep::Live},
};

bool blocked_shot(const Play &play)
{
	return play.kind == PlayKind::Missed && play.text.find(" blocks ") != std::string::npos;
}

QString kind_word(const Play &play)
{
	if (blocked_shot(play))
		return text("Replay.Play.Block");
	switch (play.kind) {
	case PlayKind::Made:
		return text(play.attempted == 3 ? "Panel.Shot.ThreeMade" : "Panel.Shot.Made");
	case PlayKind::Missed:
		return text(play.attempted == 3 ? "Panel.Shot.ThreeMissed" : "Panel.Shot.Missed");
	case PlayKind::Block:
		return text("Replay.Play.Block");
	case PlayKind::Steal:
		return text("Replay.Play.Steal");
	case PlayKind::Turnover:
		return text("Replay.Play.Turnover");
	default:
		return {};
	}
}

QString kind_symbol(const Play &play)
{
	if (blocked_shot(play) || play.kind == PlayKind::Block)
		return QStringLiteral("✋");
	switch (play.kind) {
	case PlayKind::Made:
		return play.attempted == 3 ? QStringLiteral("🎯") : QStringLiteral("🏀");
	case PlayKind::Missed:
		return QStringLiteral("○");
	case PlayKind::Steal:
		return QStringLiteral("🔄");
	case PlayKind::Turnover:
		return QStringLiteral("⚠");
	default:
		return QStringLiteral("•");
	}
}

QColor team_color(const Team &team, QColor fallback)
{
	if (!team.color)
		return fallback;
	const QColor c = QColor::fromRgb(*team.color);
	// Near-white and near-black jerseys vanish on the dock: keep the fallback.
	return c.lightness() > 235 || c.lightness() < 25 ? fallback : c;
}

QString pill_style(const QColor &background, const QColor &ink)
{
	return QStringLiteral("QLabel { background-color: %1; color: %2; border-radius: 9px; padding: 2px 9px; "
			      "font-weight: bold; }")
		.arg(background.name(), ink.name());
}

QString period_label(int period, bool halves)
{
	const int regular = halves ? 2 : 4;
	if (period > regular)
		return text("Basket.Period.Overtime").arg(period - regular);
	return text(halves ? "Basket.Period.Half" : "Basket.Period.Quarter").arg(period);
}

// "4C 1:32"
QString play_clock(const Play &play, bool halves)
{
	const QString period = period_label(play.period, halves);
	return play.clock.empty() ? period : period + QStringLiteral(" ") + QString::fromStdString(play.clock);
}

// The game on one line, cut into its periods, with its threes; a click picks the
// nearest play.
class TimelineBar : public QWidget {
public:
	struct Mark {
		double at = 0; // seconds into the game
		bool home = true;
	};

	std::function<void(double)> clicked;

	explicit TimelineBar(QWidget *parent) : QWidget(parent)
	{
		setMinimumHeight(34);
		setCursor(Qt::PointingHandCursor);
		setToolTip(text("Replay.Timeline.Help"));
	}

	void set(std::vector<Mark> marks, std::vector<double> periods, double end, double cursor, bool replay, QColor home,
		 QColor away)
	{
		marks_ = std::move(marks);
		periods_ = std::move(periods);
		end_ = std::max(60.0, end);
		cursor_ = cursor;
		replay_ = replay;
		home_ = home;
		away_ = away;
		update();
	}

protected:
	QSize sizeHint() const override { return {260, 34}; }

	void paintEvent(QPaintEvent *) override
	{
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing);
		const QRectF line = track();
		p.setPen(Qt::NoPen);
		p.setBrush(palette().color(QPalette::Mid));
		p.drawRoundedRect(QRectF(line.left(), line.center().y() - 2, line.width(), 4), 2, 2);
		// The ends of the periods.
		p.setBrush(palette().color(QPalette::WindowText));
		p.setOpacity(0.35);
		for (const double at : periods_)
			p.drawRect(QRectF(x_of(at) - 0.5, line.top() + 4, 1, line.height() - 8));
		p.setOpacity(1);
		if (cursor_ >= 0) {
			p.setBrush(replay_ ? kAmber : kRed);
			p.setOpacity(0.5);
			p.drawRoundedRect(QRectF(line.left(), line.center().y() - 2, x_of(cursor_) - line.left(), 4), 2, 2);
			p.setOpacity(1);
		}
		// Threes: home above the line, away below it.
		for (const Mark &m : marks_) {
			const qreal x = x_of(m.at);
			const qreal y = line.center().y() + (m.home ? -8 : 8);
			p.setPen(QPen(Qt::white, 1));
			p.setBrush(m.home ? home_ : away_);
			p.drawEllipse(QPointF(x, y), 3.5, 3.5);
		}
		if (cursor_ >= 0) {
			const qreal x = x_of(cursor_);
			p.setPen(QPen(palette().color(QPalette::Window), 2));
			p.setBrush(replay_ ? kAmber : kRed);
			p.drawEllipse(QPointF(x, line.center().y()), 5, 5);
		}
	}

	void mousePressEvent(QMouseEvent *event) override
	{
		if (!clicked || event->button() != Qt::LeftButton)
			return;
		const QRectF line = track();
		const double at = (event->position().x() - line.left()) / std::max(1.0, line.width()) * end_;
		clicked(std::clamp(at, 0.0, end_));
	}

private:
	QRectF track() const { return QRectF(8, 0, std::max(10, width() - 16), height()); }
	qreal x_of(double at) const
	{
		const QRectF line = track();
		return line.left() + line.width() * std::clamp(at / end_, 0.0, 1.0);
	}

	std::vector<Mark> marks_;
	std::vector<double> periods_;
	double end_ = 2880, cursor_ = -1;
	bool replay_ = false;
	QColor home_ = QColor(37, 99, 235), away_ = QColor(220, 38, 38);
};

class ReplayDock : public QWidget {
public:
	explicit ReplayDock(QWidget *parent);

	void go(ReplayStep step);
	void shutdown();

private:
	QToolButton *transport(QStyle::StandardPixmap icon, const char *tip_key, ReplayStep step);
	void poll();
	void follow(const Selection &selection);
	void show_play(int sequence, bool automatic);
	void rebuild_list();
	void refresh_status();
	void refresh_bar();
	QPixmap crest(const std::string &url);
	const GameDetails *details() const { return data_.details.get(); }
	std::string event_id() const { return snapshot_.match ? snapshot_.match->id : std::string(); }
	bool halves() const { return snapshot_.match && render::plays_halves(*snapshot_.match); }
	int regular_periods() const { return halves() ? 2 : 4; }
	void load_options();
	void save_options() const;
	void publish_options() const;

	QWidget *body_ = nullptr;
	QLabel *message_ = nullptr;
	QLabel *home_crest_ = nullptr, *away_crest_ = nullptr, *score_ = nullptr, *status_ = nullptr;
	TimelineBar *bar_ = nullptr;
	QListWidget *list_ = nullptr;
	QButtonGroup *filters_ = nullptr;
	QComboBox *speed_ = nullptr;
	QCheckBox *auto_threes_ = nullptr, *auto_late_ = nullptr, *badge_ = nullptr;
	QTimer *timer_ = nullptr, *auto_return_ = nullptr;

	Selection following_;
	uint64_t seen_selection_ = std::numeric_limits<uint64_t>::max();
	std::unique_ptr<MatchFeed> feed_;
	std::unique_ptr<DetailsFeed> details_feed_;
	FeedSnapshot snapshot_;
	uint64_t seen_feed_ = std::numeric_limits<uint64_t>::max();
	DetailsFeed::Snapshot data_;
	uint64_t seen_data_ = std::numeric_limits<uint64_t>::max();
	uint64_t seen_images_ = std::numeric_limits<uint64_t>::max();
	std::string shown_event_;
	ReplayFilter filter_ = ReplayFilter::All;
	int current_ = -1; // the play on replay, -1 live
	AutoReplayWatch auto_watch_;
	uint64_t auto_revision_ = 0; // the cursor revision of the automatic replay running
	std::unordered_map<std::string, QPixmap> crests_;
	bool stopped_ = false;
};

ReplayDock::ReplayDock(QWidget *parent) : QWidget(parent)
{
	setMinimumWidth(260);
	auto *outer = new QVBoxLayout(this);
	outer->setContentsMargins(8, 8, 8, 8);
	outer->setSpacing(8);

	message_ = new QLabel(text("Replay.NoMatch"), this);
	message_->setWordWrap(true);
	message_->setAlignment(Qt::AlignCenter);
	message_->setMargin(12);
	outer->addWidget(message_);

	body_ = new QWidget(this);
	auto *layout = new QVBoxLayout(body_);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(8);
	outer->addWidget(body_, 1);

	// Score and status.
	auto *score_row = new QHBoxLayout();
	score_row->setSpacing(6);
	home_crest_ = new QLabel(body_);
	away_crest_ = new QLabel(body_);
	for (QLabel *crest : {home_crest_, away_crest_})
		crest->setFixedSize(24, 24);
	score_ = new QLabel(body_);
	QFont score_font = score_->font();
	score_font.setBold(true);
	score_font.setPointSizeF(score_font.pointSizeF() * 1.25);
	score_->setFont(score_font);
	status_ = new QLabel(body_);
	score_row->addWidget(home_crest_);
	score_row->addWidget(score_);
	score_row->addWidget(away_crest_);
	score_row->addStretch(1);
	score_row->addWidget(status_);
	layout->addLayout(score_row);

	// Transport.
	auto *buttons = new QHBoxLayout();
	buttons->setSpacing(4);
	buttons->addWidget(transport(QStyle::SP_MediaSkipBackward, "Replay.First", ReplayStep::First));
	buttons->addWidget(transport(QStyle::SP_MediaSeekBackward, "Replay.Previous", ReplayStep::Previous));
	QToolButton *repeat = transport(QStyle::SP_BrowserReload, "Replay.Repeat", ReplayStep::Repeat);
	repeat->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
	repeat->setText(text("Replay.RepeatShort"));
	repeat->setStyleSheet(QStringLiteral("QToolButton { background-color: %1; color: #1B1D24; font-weight: bold; "
					     "border-radius: 6px; padding: 4px 10px; }")
				      .arg(kAmber.name()));
	buttons->addWidget(repeat, 1);
	buttons->addWidget(transport(QStyle::SP_MediaSeekForward, "Replay.Next", ReplayStep::Next));
	auto *live = new QToolButton(body_);
	live->setText(QStringLiteral("● ") + text("Replay.LiveShort"));
	live->setToolTip(text("Replay.Live"));
	live->setMinimumHeight(30);
	live->setCursor(Qt::PointingHandCursor);
	live->setStyleSheet(QStringLiteral("QToolButton { background-color: %1; color: white; font-weight: bold; "
					   "border-radius: 6px; padding: 4px 10px; }")
				    .arg(kRed.name()));
	connect(live, &QToolButton::clicked, this, [this] { go(ReplayStep::Live); });
	buttons->addWidget(live);
	layout->addLayout(buttons);

	bar_ = new TimelineBar(body_);
	bar_->clicked = [this](double at) {
		const GameDetails *d = details();
		if (!d)
			return;
		const double length = period_length(d->plays);
		const int regular = regular_periods();
		int best = -1;
		double distance = 1e18;
		for (const int sequence : replay_list(d->plays, filter_)) {
			const Play *play = find_play(d->plays, sequence);
			const double off = std::abs(game_seconds(*play, length, regular) - at);
			if (off < distance) {
				distance = off;
				best = sequence;
			}
		}
		if (best >= 0)
			show_play(best, false);
	};
	layout->addWidget(bar_);

	// Filters, in two rows: five do not fit across a narrow dock.
	filters_ = new QButtonGroup(this);
	filters_->setExclusive(true);
	const char *filter_keys[kFilterCount] = {"Replay.Filter.All", "Replay.Filter.Baskets", "Replay.Filter.Threes",
						 "Replay.Filter.Misses", "Replay.Filter.Defense"};
	auto *filter_top = new QHBoxLayout();
	auto *filter_bottom = new QHBoxLayout();
	for (QHBoxLayout *row : {filter_top, filter_bottom})
		row->setSpacing(4);
	for (int i = 0; i < kFilterCount; ++i) {
		auto *button = new QPushButton(text(filter_keys[i]), body_);
		button->setCheckable(true);
		button->setCursor(Qt::PointingHandCursor);
		filters_->addButton(button, i);
		(i < 3 ? filter_top : filter_bottom)->addWidget(button);
	}
	connect(filters_, &QButtonGroup::idClicked, this, [this](int id) {
		filter_ = static_cast<ReplayFilter>(id);
		rebuild_list();
		refresh_bar();
		save_options();
	});
	layout->addLayout(filter_top);
	layout->addLayout(filter_bottom);

	list_ = new QListWidget(body_);
	list_->setWordWrap(true);
	list_->setUniformItemSizes(false);
	list_->setTextElideMode(Qt::ElideNone);
	list_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
	list_->setSpacing(1);
	connect(list_, &QListWidget::itemClicked, this,
		[this](QListWidgetItem *item) { show_play(item->data(Qt::UserRole).toInt(), false); });
	layout->addWidget(list_, 1);

	// Options.
	auto *speed_row = new QHBoxLayout();
	speed_row->addWidget(new QLabel(text("Replay.Speed"), body_));
	speed_ = new QComboBox(body_);
	speed_->addItem(text("Replay.Speed.Slow"), 0.5);
	speed_->addItem(text("Replay.Speed.Normal"), 1.0);
	speed_->addItem(text("Replay.Speed.Fast"), 2.0);
	speed_row->addWidget(speed_, 1);
	layout->addLayout(speed_row);
	auto_threes_ = new QCheckBox(text("Replay.AutoThrees"), body_);
	auto_threes_->setToolTip(text("Replay.AutoThrees.Help"));
	auto_late_ = new QCheckBox(text("Replay.AutoLate"), body_);
	auto_late_->setToolTip(text("Replay.AutoLate.Help"));
	badge_ = new QCheckBox(text("Replay.ShowBadge"), body_);
	layout->addWidget(auto_threes_);
	layout->addWidget(auto_late_);
	layout->addWidget(badge_);
	auto *hint = new QLabel(text("Replay.Hint"), body_);
	hint->setWordWrap(true);
	QFont small = hint->font();
	small.setPointSizeF(small.pointSizeF() * 0.9);
	hint->setFont(small);
	hint->setEnabled(false);
	layout->addWidget(hint);

	auto *kofi = new QPushButton(QStringLiteral("☕  ") + text("Replay.Kofi"), this);
	kofi->setCursor(Qt::PointingHandCursor);
	kofi->setMinimumHeight(30);
	kofi->setToolTip(text("Support.Title"));
	kofi->setStyleSheet("QPushButton { background-color: #FF5E5B; color: white; font-weight: bold; border: none; "
			    "border-radius: 6px; padding: 5px 12px; } QPushButton:hover { background-color: #FF7472; }");
	connect(kofi, &QPushButton::clicked, this,
		[] { QDesktopServices::openUrl(QUrl(QString::fromLatin1(kKofiUrl))); });
	outer->addWidget(kofi);

	load_options();
	connect(speed_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
		publish_options();
		save_options();
	});
	connect(badge_, &QCheckBox::toggled, this, [this](bool) {
		publish_options();
		save_options();
	});
	connect(auto_threes_, &QCheckBox::toggled, this, [this](bool) { save_options(); });
	connect(auto_late_, &QCheckBox::toggled, this, [this](bool) { save_options(); });
	publish_options();

	auto_return_ = new QTimer(this);
	auto_return_->setSingleShot(true);
	connect(auto_return_, &QTimer::timeout, this, [this] {
		// Back to live unless someone pressed a button meanwhile.
		if (replay_channel().get().revision == auto_revision_)
			show_play(-1, true);
	});
	timer_ = new QTimer(this);
	connect(timer_, &QTimer::timeout, this, [this] { poll(); });
	timer_->start(kPollMs);
	body_->setVisible(false);
	poll();
}

QToolButton *ReplayDock::transport(QStyle::StandardPixmap icon, const char *tip_key, ReplayStep step)
{
	auto *button = new QToolButton(body_);
	button->setIcon(style()->standardIcon(icon));
	button->setToolTip(text(tip_key));
	button->setMinimumSize(30, 30);
	button->setCursor(Qt::PointingHandCursor);
	connect(button, &QToolButton::clicked, this, [this, step] { go(step); });
	return button;
}

void ReplayDock::go(ReplayStep step)
{
	if (stopped_)
		return;
	const GameDetails *d = details();
	const int next = d ? replay_step(d->plays, filter_, current_, step) : -1;
	show_play(next, false);
}

void ReplayDock::show_play(int sequence, bool automatic)
{
	const std::string event = event_id();
	if (event.empty())
		return;
	if (!automatic)
		auto_return_->stop();
	current_ = sequence;
	replay_channel().show(event, sequence);
	if (automatic && sequence >= 0) {
		auto_revision_ = replay_channel().get().revision;
		auto_return_->start(kAutoReturnMs);
	}
	refresh_status();
	refresh_bar();
	for (int row = 0; row < list_->count(); ++row) {
		QListWidgetItem *item = list_->item(row);
		if (sequence >= 0 && item->data(Qt::UserRole).toInt() == sequence) {
			list_->setCurrentItem(item);
			list_->scrollToItem(item);
			return;
		}
	}
	list_->clearSelection();
	list_->setCurrentItem(nullptr);
}

void ReplayDock::follow(const Selection &selection)
{
	// Leave the old game live before following another one.
	if (current_ >= 0 && !shown_event_.empty())
		replay_channel().show(shown_event_, -1);
	current_ = -1;
	auto_return_->stop();
	following_ = selection;
	feed_.reset();
	details_feed_.reset();
	snapshot_ = FeedSnapshot{};
	data_ = DetailsFeed::Snapshot{};
	seen_feed_ = seen_data_ = std::numeric_limits<uint64_t>::max();
	if (!selection.league.empty()) {
		feed_ = std::make_unique<MatchFeed>(FeedConfig{selection.league, selection.match}, http_get(), now_seconds);
		details_feed_ = std::make_unique<DetailsFeed>(http_get(), now_seconds);
	}
}

void ReplayDock::poll()
{
	if (stopped_)
		return;
	const SharedSelection::Value shared = shared_selection().get();
	if (shared.revision != seen_selection_) {
		seen_selection_ = shared.revision;
		if (shared.revision != 0 && shared.selection != following_)
			follow(shared.selection);
	}
	bool changed = false;
	if (feed_) {
		FeedSnapshot snapshot = feed_->snapshot();
		if (snapshot.revision != seen_feed_) {
			seen_feed_ = snapshot.revision;
			snapshot_ = std::move(snapshot);
			changed = true;
		}
	}
	const std::string event = event_id();
	if (event != shown_event_) {
		// Automatic mode moved on to another game.
		if (current_ >= 0 && !shown_event_.empty())
			replay_channel().show(shown_event_, -1);
		current_ = -1;
		auto_return_->stop();
		shown_event_ = event;
		data_ = DetailsFeed::Snapshot{};
		seen_data_ = std::numeric_limits<uint64_t>::max();
		changed = true;
	}
	if (details_feed_) {
		DetailsTarget target;
		if (snapshot_.match) {
			const Match &match = *snapshot_.match;
			std::string league = following_.league;
			if (league == kAllLeagues) {
				const League *own = find_league_by_espn_id(match.league_id);
				league = own ? own->slug : std::string();
			}
			target.summary_league = league.empty() ? following_.league : league;
			target.event_id = match.id;
			target.live = match.in_progress();
		}
		details_feed_->set_target(target);
		DetailsFeed::Snapshot fresh = details_feed_->snapshot();
		if (fresh.revision != seen_data_) {
			seen_data_ = fresh.revision;
			data_ = std::move(fresh);
			changed = true;
			if (const GameDetails *d = details()) {
				// The dock's own play is gone from a corrected summary: back to live.
				if (current_ >= 0 && !find_play(d->plays, current_))
					show_play(-1, true);
				AutoReplay options;
				options.threes = auto_threes_->isChecked();
				options.last_minutes = auto_late_->isChecked();
				options.regular_periods = regular_periods();
				const std::optional<int> fresh_play = auto_watch_.update(event, d->plays, options);
				const bool live = snapshot_.match && snapshot_.match->in_progress();
				// A new automatic replay may cut short the one running, never a button.
				const bool free = current_ < 0 ||
						  (auto_return_->isActive() && replay_channel().get().revision == auto_revision_);
				if (fresh_play && live && free)
					show_play(*fresh_play, true);
			}
		}
	}
	if (ImageStore *store = image_store()) {
		if (store->generation() != seen_images_) {
			seen_images_ = store->generation();
			changed = true;
		}
	}
	if (!changed)
		return;

	const bool has_match = snapshot_.match.has_value();
	message_->setVisible(!has_match);
	body_->setVisible(has_match);
	if (!has_match) {
		message_->setText(following_.league.empty() ? text("Replay.NoMatch")
				  : snapshot_.status == FeedStatus::Loading ? text("Football.Message.Loading")
									  : text("Football.Message.NoMatches"));
		return;
	}
	const Match &match = *snapshot_.match;
	home_crest_->setPixmap(crest(match.home.logo_url));
	away_crest_->setPixmap(crest(match.away.logo_url));
	const QString home = QString::fromStdString(match.home.abbreviation);
	const QString away = QString::fromStdString(match.away.abbreviation);
	score_->setText(match.started() ? QStringLiteral("%1  %2 - %3  %4")
						  .arg(home)
						  .arg(match.home.score.value_or(0))
						  .arg(match.away.score.value_or(0))
						  .arg(away)
					: QStringLiteral("%1  vs  %2").arg(home, away));
	score_->setToolTip(QString::fromStdString(match.home.name + " - " + match.away.name));
	rebuild_list();
	refresh_status();
	refresh_bar();
}

QPixmap ReplayDock::crest(const std::string &url)
{
	if (url.empty())
		return {};
	if (const auto it = crests_.find(url); it != crests_.end())
		return it->second;
	ImageStore *store = image_store();
	if (!store)
		return {};
	const auto bytes = store->get(url);
	if (!bytes)
		return {};
	QPixmap pixmap;
	pixmap.loadFromData(reinterpret_cast<const uchar *>(bytes->data()), static_cast<uint>(bytes->size()));
	const qreal ratio = devicePixelRatioF();
	if (!pixmap.isNull()) {
		pixmap = pixmap.scaled(QSize(24, 24) * ratio, Qt::KeepAspectRatio, Qt::SmoothTransformation);
		pixmap.setDevicePixelRatio(ratio);
	}
	crests_[url] = pixmap;
	return pixmap;
}

void ReplayDock::refresh_status()
{
	if (!snapshot_.match)
		return;
	const Match &match = *snapshot_.match;
	const GameDetails *d = details();
	const Play *on = d && current_ >= 0 ? find_play(d->plays, current_) : nullptr;
	if (on) {
		status_->setText(text("Replay.Badge") + QStringLiteral(" · ") + play_clock(*on, halves()));
		status_->setStyleSheet(pill_style(kAmber, QColor(27, 29, 36)));
		return;
	}
	QString label;
	switch (match.state) {
	case MatchState::Live:
		label = QStringLiteral("● ") + game_status(match);
		break;
	case MatchState::HalfTime:
		label = game_status(match);
		break;
	case MatchState::Interrupted:
		label = text("Football.Status.Interrupted");
		break;
	case MatchState::Finished:
		label = text("Football.Status.FullTime");
		break;
	case MatchState::Postponed:
		label = text("Football.Status.Postponed");
		break;
	case MatchState::Scheduled:
		label = day_label(match.start_utc, obs_locale()) + QStringLiteral(" ") +
			kickoff_time(match.start_utc, obs_locale());
		break;
	}
	status_->setText(label);
	status_->setStyleSheet(match.in_progress() ? pill_style(kRed, Qt::white)
						   : pill_style(QColor(72, 78, 94), Qt::white));
}

void ReplayDock::refresh_bar()
{
	if (!snapshot_.match)
		return;
	const Match &match = *snapshot_.match;
	const int regular = regular_periods();
	const GameDetails *d = details();
	const double length = d ? period_length(d->plays) : 12 * 60.0;
	int periods = std::max(regular, match.period);
	std::vector<TimelineBar::Mark> marks;
	double cursor = -1;
	if (d) {
		for (const Play &play : d->plays) {
			periods = std::max(periods, play.period);
			if (play.kind == PlayKind::Made && play.attempted == 3)
				marks.push_back({game_seconds(play, length, regular), !play.side || *play.side == TeamSide::Home});
		}
		if (const Play *on = current_ >= 0 ? find_play(d->plays, current_) : nullptr)
			cursor = game_seconds(*on, length, regular);
		else if (match.in_progress() && !d->plays.empty())
			cursor = game_seconds(d->plays.back(), length, regular);
	}
	const double end = game_length(periods, length, regular);
	if (cursor < 0 && match.state == MatchState::Finished)
		cursor = end;
	std::vector<double> period_ends;
	for (int p = 1; p < periods; ++p) {
		Play edge;
		edge.period = p;
		edge.clock = "0:00";
		period_ends.push_back(game_seconds(edge, length, regular));
	}
	bar_->set(std::move(marks), std::move(period_ends), end, cursor, current_ >= 0,
		  team_color(match.home, QColor(37, 99, 235)), team_color(match.away, QColor(220, 38, 38)));
}

void ReplayDock::rebuild_list()
{
	if (filters_->checkedId() != static_cast<int>(filter_)) {
		if (QAbstractButton *button = filters_->button(static_cast<int>(filter_)))
			button->setChecked(true);
	}
	const int scroll = list_->verticalScrollBar()->value();
	list_->clear();
	const GameDetails *d = details();
	if (!d || !snapshot_.match) {
		auto *item = new QListWidgetItem(text("Football.Message.Loading"), list_);
		item->setFlags(Qt::NoItemFlags);
		return;
	}
	const Match &match = *snapshot_.match;
	const bool es = spanish();
	const bool by_halves = halves();
	const std::vector<int> sequences = replay_list(d->plays, filter_);
	if (sequences.empty()) {
		auto *item = new QListWidgetItem(text(match.started() ? "Replay.NoPlays" : "Replay.NotStarted"), list_);
		item->setFlags(Qt::NoItemFlags);
		return;
	}
	QListWidgetItem *selected = nullptr;
	// Newest first: the latest play is the one people want back.
	for (auto it = sequences.rbegin(); it != sequences.rend(); ++it) {
		const Play *play = find_play(d->plays, *it);
		const bool home = !play->side || *play->side == TeamSide::Home;
		QString head = play_clock(*play, by_halves) + QStringLiteral("  ") + kind_symbol(*play) + QStringLiteral(" ") +
			       kind_word(*play).toUpper();
		if (play->side)
			head += QStringLiteral(" · ") +
				QString::fromStdString(home ? match.home.abbreviation : match.away.abbreviation);
		if (play->kind == PlayKind::Made)
			head += QStringLiteral("  (%1-%2)").arg(play->home_score).arg(play->away_score);
		std::string sentence = play->text;
		if (es) {
			if (auto told = narrate_es(sentence))
				sentence = *told;
		}
		auto *item = new QListWidgetItem(head + QStringLiteral("\n") + QString::fromStdString(sentence).simplified(),
						 list_);
		item->setData(Qt::UserRole, play->sequence);
		item->setToolTip(QString::fromStdString(sentence));
		if (play->kind == PlayKind::Made && (play->attempted == 3 || last_two_minutes(*play, regular_periods()))) {
			QFont bold = item->font();
			bold.setBold(true);
			item->setFont(bold);
		}
		if (play->sequence == current_)
			selected = item;
	}
	if (selected)
		list_->setCurrentItem(selected);
	list_->verticalScrollBar()->setValue(scroll);
}

void ReplayDock::load_options()
{
	char *path = obs_module_config_path(kOptionsFile);
	obs_data_t *data = path ? obs_data_create_from_json_file_safe(path, "bak") : nullptr;
	bfree(path);
	double speed = 1.0;
	bool auto_threes = true, auto_late = true, badge = true;
	int filter = 0;
	if (data) {
		obs_data_set_default_double(data, "speed", 1.0);
		obs_data_set_default_bool(data, "auto_threes", true);
		obs_data_set_default_bool(data, "auto_late", true);
		obs_data_set_default_bool(data, "badge", true);
		speed = obs_data_get_double(data, "speed");
		auto_threes = obs_data_get_bool(data, "auto_threes");
		auto_late = obs_data_get_bool(data, "auto_late");
		badge = obs_data_get_bool(data, "badge");
		filter = static_cast<int>(std::clamp<long long>(obs_data_get_int(data, "filter"), 0, kFilterCount - 1));
		obs_data_release(data);
	}
	const int index = speed_->findData(speed);
	speed_->setCurrentIndex(index >= 0 ? index : 1);
	auto_threes_->setChecked(auto_threes);
	auto_late_->setChecked(auto_late);
	badge_->setChecked(badge);
	filter_ = static_cast<ReplayFilter>(filter);
	if (QAbstractButton *button = filters_->button(filter))
		button->setChecked(true);
}

void ReplayDock::save_options() const
{
	char *dir = obs_module_config_path("");
	if (dir)
		os_mkdirs(dir);
	bfree(dir);
	char *path = obs_module_config_path(kOptionsFile);
	if (!path)
		return;
	obs_data_t *data = obs_data_create();
	obs_data_set_double(data, "speed", speed_->currentData().toDouble());
	obs_data_set_bool(data, "auto_threes", auto_threes_->isChecked());
	obs_data_set_bool(data, "auto_late", auto_late_->isChecked());
	obs_data_set_bool(data, "badge", badge_->isChecked());
	obs_data_set_int(data, "filter", static_cast<int>(filter_));
	obs_data_save_json_safe(data, path, "tmp", "bak");
	obs_data_release(data);
	bfree(path);
}

void ReplayDock::publish_options() const
{
	replay_channel().set_options(speed_->currentData().toDouble(), badge_->isChecked());
}

void ReplayDock::shutdown()
{
	stopped_ = true;
	timer_->stop();
	auto_return_->stop();
	if (current_ >= 0 && !shown_event_.empty())
		replay_channel().show(shown_event_, -1);
	feed_.reset(); // joins the workers
	details_feed_.reset();
}

// ---------------------------------------------------------------------------
// Dock and hotkeys

std::mutex dock_mutex; // the hotkey thread reads `dock`
ReplayDock *dock = nullptr;
obs_hotkey_id hotkey_ids[std::size(kHotkeys)] = {OBS_INVALID_HOTKEY_ID, OBS_INVALID_HOTKEY_ID, OBS_INVALID_HOTKEY_ID,
						 OBS_INVALID_HOTKEY_ID, OBS_INVALID_HOTKEY_ID};

void hotkey_pressed(void *data, obs_hotkey_id, obs_hotkey_t *, bool pressed)
{
	if (!pressed)
		return;
	const ReplayStep step = static_cast<const HotkeyDef *>(data)->step;
	std::lock_guard lock(dock_mutex);
	if (!dock)
		return;
	QPointer<ReplayDock> target(dock);
	QMetaObject::invokeMethod(
		dock,
		[target, step] {
			if (target)
				target->go(step);
		},
		Qt::QueuedConnection);
}

// The hotkeys' keys live in the scene collection, like OBS's own.
void save_hotkeys(obs_data_t *save_data, bool saving, void *)
{
	for (size_t i = 0; i < std::size(kHotkeys); ++i) {
		if (hotkey_ids[i] == OBS_INVALID_HOTKEY_ID)
			continue;
		if (saving) {
			obs_data_array_t *keys = obs_hotkey_save(hotkey_ids[i]);
			obs_data_set_array(save_data, kHotkeys[i].name, keys);
			obs_data_array_release(keys);
		} else {
			obs_data_array_t *keys = obs_data_get_array(save_data, kHotkeys[i].name);
			if (keys) {
				obs_hotkey_load(hotkey_ids[i], keys);
				obs_data_array_release(keys);
			}
		}
	}
}

bool hotkeys_registered = false;

} // namespace

void create_replay_dock()
{
	auto *main_window = static_cast<QWidget *>(obs_frontend_get_main_window());
	if (!main_window)
		return; // OBS without its window (headless): no dock
	auto *widget = new ReplayDock(main_window);
	if (!obs_frontend_add_dock_by_id(kDockId, obs_module_text("Replay.DockTitle"), widget)) {
		obs_log(LOG_WARNING, "could not add the replay dock");
		widget->shutdown();
		delete widget;
		return;
	}
	{
		std::lock_guard lock(dock_mutex);
		dock = widget;
	}
	for (size_t i = 0; i < std::size(kHotkeys); ++i) {
		hotkey_ids[i] = obs_hotkey_register_frontend(kHotkeys[i].name, obs_module_text(kHotkeys[i].text_key),
							     hotkey_pressed, const_cast<HotkeyDef *>(&kHotkeys[i]));
	}
	obs_frontend_add_save_callback(save_hotkeys, nullptr);
	hotkeys_registered = true;
}

void shutdown_replay_dock()
{
	if (hotkeys_registered) {
		obs_frontend_remove_save_callback(save_hotkeys, nullptr);
		for (obs_hotkey_id &id : hotkey_ids) {
			if (id != OBS_INVALID_HOTKEY_ID)
				obs_hotkey_unregister(id);
			id = OBS_INVALID_HOTKEY_ID;
		}
		hotkeys_registered = false;
	}
	ReplayDock *widget = nullptr;
	{
		std::lock_guard lock(dock_mutex);
		widget = dock;
		dock = nullptr;
	}
	if (widget)
		widget->shutdown(); // OBS deletes the widget with its dock
}

} // namespace bscore::obs
