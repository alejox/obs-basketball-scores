#include "render/panel_builder.hpp"

#include "core/court.hpp"
#include "core/narration.hpp"

#include <QLocale>

#include <algorithm>
#include <cmath>

namespace bscore::render {
namespace {

QColor color_of(const Team &team, QColor fallback)
{
	if (!team.color)
		return fallback;
	const uint32_t rgb = *team.color;
	return QColor((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF);
}

int color_distance(const QColor &a, const QColor &b)
{
	const int dr = a.red() - b.red(), dg = a.green() - b.green(), db = a.blue() - b.blue();
	return static_cast<int>(std::sqrt(static_cast<double>(dr * dr + dg * dg + db * db)));
}

// Two teams in similar colors would be unreadable on the pitch: the away side then
// wears its alternate color, or a light neutral when that clashes too.
QColor distinct_away(const QColor &home, const QColor &away, const std::optional<uint32_t> &alternate)
{
	constexpr int kMinDistance = 120;
	if (color_distance(home, away) >= kMinDistance)
		return away;
	if (alternate) {
		const QColor alt((*alternate >> 16) & 0xFF, (*alternate >> 8) & 0xFF, *alternate & 0xFF);
		if (color_distance(home, alt) >= kMinDistance)
			return alt;
	}
	return color_distance(home, QColor(236, 240, 245)) >= kMinDistance ? QColor(236, 240, 245) : QColor(17, 24, 39);
}

QString stat_text(const std::map<std::string, std::string> &stats, const char *name)
{
	const auto it = stats.find(name);
	return it == stats.end() ? QString() : QString::fromStdString(it->second);
}

double stat_number(const std::map<std::string, std::string> &stats, const char *name)
{
	const QString value = stat_text(stats, name);
	return value.isEmpty() ? 0 : value.section(QLatin1Char('-'), 0, 0).toDouble();
}

// "39-79" -> "39/79"
QString made_of(const QString &value)
{
	return QString(value).replace(QLatin1Char('-'), QLatin1Char('/'));
}

StatRow make_row(const QString &label, const QString &home, const QString &away, double hv, double av)
{
	StatRow row;
	row.label = label;
	row.home = home;
	row.away = away;
	row.home_share = hv + av > 0 ? hv / (hv + av) : 0.5;
	return row;
}

// "L. James" from "LeBron James".
QString short_name(const std::string &name)
{
	const QString full = QString::fromStdString(name).trimmed();
	const qsizetype space = full.indexOf(QLatin1Char(' '));
	if (space <= 0)
		return full;
	return full.left(1) + QStringLiteral(". ") + full.mid(space + 1);
}

// The shooter: the words before "makes"/"misses".
std::string shooter(const std::string &text)
{
	for (const char *verb : {" makes ", " misses "}) {
		const size_t at = text.find(verb);
		if (at != std::string::npos)
			return text.substr(0, at);
	}
	return {};
}

QString clock_of(const Play &play, bool halves, const PanelLabels &l)
{
	const QString period = l.period_name ? l.period_name(play.period, halves) : QString::number(play.period);
	return play.clock.empty() ? period : period + QStringLiteral(" ") + QString::fromStdString(play.clock);
}

} // namespace

bool plays_halves(const Match &match)
{
	return match.detail.find("Half") != std::string::npos || match.detail.find("half") != std::string::npos ||
	       match.league_id == "41" || match.league_id == "54";
}

void fill_teams(PanelView &view, const Match &match, const ImageLookup &images)
{
	view.home.name = QString::fromStdString(match.home.short_name.empty() ? match.home.name : match.home.short_name);
	view.away.name = QString::fromStdString(match.away.short_name.empty() ? match.away.name : match.away.short_name);
	view.home.abbreviation = QString::fromStdString(match.home.abbreviation);
	view.away.abbreviation = QString::fromStdString(match.away.abbreviation);
	view.home.logo = images(match.home.logo_url);
	view.away.logo = images(match.away.logo_url);
	view.home.color = color_of(match.home, QColor(37, 99, 235));
	view.away.color = distinct_away(view.home.color, color_of(match.away, QColor(220, 38, 38)), match.away.alternate_color);
	if (match.started()) {
		view.home.score = QString::number(match.home.score.value_or(0));
		view.away.score = QString::number(match.away.score.value_or(0));
	}
}

void fill_shot_chart(PanelView &view, const GameDetails &details, const Match &match, const PanelLabels &labels)
{
	view.shots.clear();
	view.caption.clear();
	view.latest_team.clear();
	const auto marks = shot_marks(details.plays);
	for (const ShotMark &m : marks) {
		ShotDot dot;
		dot.at = m.at;
		dot.home = !m.play->side || *m.play->side == TeamSide::Home;
		dot.made = m.play->kind == PlayKind::Made;
		dot.three = m.play->attempted == 3;
		dot.recency = m.recency;
		view.shots.push_back(dot);
	}
	if (!marks.empty()) {
		const Play &latest = *marks.front().play;
		const bool made = latest.kind == PlayKind::Made, three = latest.attempted == 3;
		const QString what = three ? (made ? labels.three_made : labels.three_missed) : (made ? labels.made : labels.missed);
		// "Triple anotado · 3C 5:32 · S. Curry"
		view.caption = what + QStringLiteral(" · ") + clock_of(latest, plays_halves(match), labels);
		const std::string who = shooter(latest.text);
		if (!who.empty())
			view.caption += QStringLiteral(" · ") + short_name(who);
		const bool home = !latest.side || *latest.side == TeamSide::Home;
		view.latest_team = home ? view.home.name : view.away.name;
	}
	view.no_shots = labels.no_shots;

	view.strip.clear();
	const auto &h = details.home_stats, &a = details.away_stats;
	if (!h.empty() && !a.empty()) {
		view.strip.push_back(make_row(labels.field_goals, stat_text(h, "fieldGoalPct") + QStringLiteral("%"),
					      stat_text(a, "fieldGoalPct") + QStringLiteral("%"), stat_number(h, "fieldGoalPct"),
					      stat_number(a, "fieldGoalPct")));
		view.strip.push_back(make_row(labels.three_points,
					      made_of(stat_text(h, "threePointFieldGoalsMade-threePointFieldGoalsAttempted")),
					      made_of(stat_text(a, "threePointFieldGoalsMade-threePointFieldGoalsAttempted")), 0, 0));
		view.strip.push_back(make_row(labels.free_throws, made_of(stat_text(h, "freeThrowsMade-freeThrowsAttempted")),
					      made_of(stat_text(a, "freeThrowsMade-freeThrowsAttempted")), 0, 0));
		view.strip.push_back(make_row(labels.rebounds, stat_text(h, "totalRebounds"), stat_text(a, "totalRebounds"), 0, 0));
	}
}

void fill_feed(PanelView &view, const GameDetails &details, const Match &match, size_t rows, const PanelLabels &labels)
{
	view.feed.clear();
	const bool halves = plays_halves(match);
	for (auto it = details.plays.rbegin(); it != details.plays.rend() && view.feed.size() < rows; ++it) {
		const Play &play = *it;
		if (play.text.empty())
			continue;
		FeedLine line;
		line.clock = clock_of(play, halves, labels);
		const std::optional<std::string> spanish = labels.spanish ? narrate_es(play.text) : std::nullopt;
		line.text = QString::fromStdString(spanish.value_or(play.text)).simplified();
		line.kind = play.kind;
		line.side = !play.side ? 0 : *play.side == TeamSide::Home ? 1 : -1;
		line.points = play.points;
		view.feed.push_back(line);
	}
	view.rows = rows;
}

void fill_stats(PanelView &view, const GameDetails &details, const PanelLabels &labels)
{
	view.stats.clear();
	const auto &h = details.home_stats, &a = details.away_stats;
	if (h.empty() || a.empty())
		return;
	auto percent = [&](const QString &label, const char *pct, const char *made) {
		const QString hm = made_of(stat_text(h, made)), am = made_of(stat_text(a, made));
		view.stats.push_back(make_row(label,
					      stat_text(h, pct) + QStringLiteral("%  (") + hm + QStringLiteral(")"),
					      stat_text(a, pct) + QStringLiteral("%  (") + am + QStringLiteral(")"),
					      stat_number(h, pct), stat_number(a, pct)));
	};
	auto plain = [&](const QString &label, const char *name) {
		if (stat_text(h, name).isEmpty())
			return;
		view.stats.push_back(make_row(label, stat_text(h, name), stat_text(a, name), stat_number(h, name),
					      stat_number(a, name)));
	};
	percent(labels.field_goals, "fieldGoalPct", "fieldGoalsMade-fieldGoalsAttempted");
	percent(labels.three_points, "threePointFieldGoalPct", "threePointFieldGoalsMade-threePointFieldGoalsAttempted");
	percent(labels.free_throws, "freeThrowPct", "freeThrowsMade-freeThrowsAttempted");
	plain(labels.rebounds, "totalRebounds");
	plain(labels.assists, "assists");
	plain(labels.steals, "steals");
	plain(labels.blocks, "blocks");
	plain(labels.turnovers, "turnovers");
	if (view.stats.size() < 8)
		plain(labels.points_in_paint, "pointsInPaint");
	view.stats.resize(std::min<size_t>(view.stats.size(), 8));
}

void fill_linescore(PanelView &view, const Match &match, const PanelLabels &labels)
{
	const bool halves = plays_halves(match);
	const size_t periods = std::max({match.home.linescores.size(), match.away.linescores.size(), size_t(halves ? 2 : 4)});
	view.period_names.clear();
	view.home_periods.clear();
	view.away_periods.clear();
	for (size_t i = 0; i < periods; ++i) {
		const QString name = labels.period_name ? labels.period_name(int(i + 1), halves) : QString::number(i + 1);
		view.period_names.push_back(name);
		if (i < match.home.linescores.size())
			view.home_periods.push_back(QString::number(match.home.linescores[i]));
		if (i < match.away.linescores.size())
			view.away_periods.push_back(QString::number(match.away.linescores[i]));
	}
	view.total_label = labels.total;
	view.home_record = QString::fromStdString(match.home.record);
	view.away_record = QString::fromStdString(match.away.record);
}

void fill_win_probability(PanelView &view, const GameDetails &details, const PanelLabels &labels)
{
	view.chance = details.win_probability;
	view.lead.clear();
	if (!view.chance.empty()) {
		view.chance_title = labels.chance_title;
		const double now = view.chance.back();
		view.home_chance = QString::number(std::lround(now * 100)) + QStringLiteral("%");
		view.away_chance = QString::number(100 - std::lround(now * 100)) + QStringLiteral("%");
	} else {
		view.chance_title = labels.lead_title;
		view.lead = lead_series(details.plays);
		view.home_chance = view.home.score;
		view.away_chance = view.away.score;
	}
}

void fill_leaders(PanelView &view, const GameDetails &details, const PanelLabels &labels, const ImageLookup &images)
{
	view.leaders.clear();
	const std::pair<const char *, QString> categories[] = {
		{"points", labels.points}, {"rebounds", labels.rebounds_leader}, {"assists", labels.assists_leader}};
	for (const auto &[name, label] : categories) {
		LeaderRow row;
		row.category = label;
		bool any = false;
		for (const GameLeader &leader : details.leaders) {
			if (leader.category != name)
				continue;
			LeaderCell cell{QString::fromStdString(leader.short_name.empty() ? leader.name : leader.short_name),
					QString::fromStdString(leader.value), images(leader.headshot)};
			if (leader.team_id == details.home_id)
				row.home = cell;
			else if (leader.team_id == details.away_id)
				row.away = cell;
			any = true;
		}
		if (any)
			view.leaders.push_back(row);
	}
}

void fill_table(PanelView &view, const StandingsGroup &group, const Match *match, size_t max_rows,
		const PanelLabels &labels, const ImageLookup &images)
{
	const std::string home_id = match ? match->home.id : std::string();
	const std::string away_id = match ? match->away.id : std::string();
	view.table.clear();
	view.table_title = QString::fromStdString(group.name);
	if (labels.spanish) {
		view.table_title.replace(QStringLiteral("Eastern Conference"), QStringLiteral("Conferencia Este"));
		view.table_title.replace(QStringLiteral("Western Conference"), QStringLiteral("Conferencia Oeste"));
		view.table_title.replace(QStringLiteral(" Conference"), QString());
	}
	for (int i = 0; i < 5; ++i)
		view.table_header[i] = labels.table_header[i];
	for (const StandingRow &row : visible_rows(group, max_rows, home_id, away_id)) {
		TableRow out;
		out.rank = QString::number(row.rank);
		out.name = QString::fromStdString(row.short_name);
		out.logo = images(row.logo_url);
		out.wins = QString::number(row.wins);
		out.losses = QString::number(row.losses);
		out.pct = QString::fromStdString(row.win_pct);
		out.games_behind = QString::fromStdString(row.games_behind);
		out.streak = QString::fromStdString(row.streak);
		out.highlighted = !row.team_id.empty() && (row.team_id == home_id || row.team_id == away_id);
		view.table.push_back(out);
	}
}

void fill_round(PanelView &view, const Scoreboard &round, const Match *match, size_t rows, const QString &league_name,
		const std::function<QString(const Match &)> &status, const std::function<QString(const Match &)> &center,
		const PanelLabels &labels, const ImageLookup &images)
{
	std::vector<const Match *> order;
	for (const Match &m : round.matches)
		order.push_back(&m);
	auto rank = [](const Match &m) { return m.in_progress() ? 0 : m.state == MatchState::Scheduled ? 1 : 2; };
	std::stable_sort(order.begin(), order.end(), [&](const Match *a, const Match *b) {
		if (rank(*a) != rank(*b))
			return rank(*a) < rank(*b);
		return a->start_utc < b->start_utc;
	});
	view.round.clear();
	view.round_title = labels.round_title + QStringLiteral(" · ") + league_name;
	for (const Match *m : order) {
		if (view.round.size() >= rows)
			break;
		RoundRow row;
		row.home = QString::fromStdString(m->home.short_name.empty() ? m->home.name : m->home.short_name);
		row.away = QString::fromStdString(m->away.short_name.empty() ? m->away.name : m->away.short_name);
		row.home_logo = images(m->home.logo_url);
		row.away_logo = images(m->away.logo_url);
		row.center = center(*m);
		row.status = status(*m);
		row.live = m->in_progress();
		row.highlighted = match && m->id == match->id;
		view.round.push_back(row);
	}
	view.rows = rows;
}

} // namespace bscore::render
