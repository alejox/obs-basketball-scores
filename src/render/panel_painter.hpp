// Render adapter: Qt only, no OBS. The basketball panels: the shot chart on the
// court, the play-by-play, the team stats, the score by period, the win
// probability, the game leaders, the standings and the results of the day.
#pragma once

#include "core/court.hpp"

#include <QColor>
#include <QImage>
#include <QSize>
#include <QString>

#include <vector>

namespace bscore::render {

enum class PanelContent { ShotChart, Feed, Stats, Linescore, WinProbability, Leaders, Table, Round };

// How the court is drawn: from above, or tilted like a TV camera in the stands.
enum class CourtView { TopDown, Perspective };

struct PanelTeam {
	QString name;
	QString abbreviation;
	QImage logo;
	QColor color; // always valid: the adapter picks a fallback
	QString score; // empty before tip-off
};

// One shot drawn on the court.
struct ShotDot {
	CourtPoint at;
	bool home = true;
	bool made = false;
	bool three = false;
	int recency = 0; // 0 = the latest shot
};

struct StatRow {
	QString label;
	QString home;
	QString away;
	double home_share = 0.5; // 0..1, the bar split
};

struct TableRow {
	QString rank;
	QString name;
	QImage logo;
	QString wins, losses, pct, games_behind, streak;
	bool highlighted = false;
};

struct FeedLine {
	QString clock; // "3C 5:32"
	QString text;
	PlayKind kind = PlayKind::Other;
	int side = 0;  // 1 home, -1 away, 0 neither
	int points = 0;
};

struct LeaderCell {
	QString name;
	QString value;
	QImage photo;
};

struct LeaderRow {
	QString category; // "PUNTOS"
	LeaderCell home, away;
};

struct RoundRow {
	QString home, away;
	QImage home_logo, away_logo;
	QString center; // "104 - 86" or "19:30"
	QString status; // "3C 5:32", "FINAL", "HOY"
	bool live = false;
	bool highlighted = false;
};

// Everything one frame shows, texts already localized.
struct PanelView {
	PanelContent content = PanelContent::ShotChart;
	bool has_data = false;
	QString message; // shown alone when !has_data

	PanelTeam home, away;
	QString status; // "3C 5:32", "DESCANSO", "SÁB 22 NOV 21:00"
	bool live = false;
	double blink = 1.0; // live dot
	double pulse = 0.0; // 0..1, the latest shot's ring
	// A play on replay from the dock: `status` reads "REPETICIÓN · 4C 1:32" and is drawn
	// in amber, on the panels that go back in time.
	bool replay = false;

	// For list panels, the rows the source is sized for (0: as many as there are).
	size_t rows = 0;

	// Shot chart.
	CourtView court_view = CourtView::TopDown;
	std::vector<ShotDot> shots;
	QString caption;     // the latest shot: "Triple anotado · 3C 5:32 · S. Curry"
	QString latest_team; // its team, over the caption
	double ball_progress = 1.0; // the ball flying from the latest shot to the rim (1: it is there)
	std::vector<StatRow> strip; // 4 key stats under the court
	QString no_shots;           // shown on the court while there are none
	QString board_text;         // arena boards in perspective

	// Live play-by-play.
	QString feed_title;
	std::vector<FeedLine> feed;

	// Stats.
	std::vector<StatRow> stats;

	// Score by period.
	std::vector<QString> period_names; // "1", "2", "3", "4", "PR1"
	std::vector<QString> home_periods, away_periods;
	QString total_label;
	QString home_record, away_record;

	// Win probability (or the lead when the feed has no probability).
	QString chance_title;
	std::vector<double> chance;  // home share 0..1 per play
	std::vector<int> lead;       // home lead per scoring play, when `chance` is empty
	// The points the whole game has (on replay, the series stops early but keeps its scale). 0: as many as there are.
	size_t series_span = 0;
	QString home_chance, away_chance; // "74%"

	// Leaders.
	std::vector<LeaderRow> leaders;

	// Table.
	QString table_title;
	std::vector<TableRow> table;
	QString table_header[5]; // G, P, %, DIF, RACHA

	// Round.
	QString round_title;
	std::vector<RoundRow> round;
};

QSize panel_natural_size(PanelContent content, size_t rows = 10);

// Paints one frame at `size` (the design is drawn at its natural size and scaled).
// Same threading rules as ScoreboardPainter.
QImage paint_panel(const PanelView &view, QSize size);

} // namespace bscore::render
