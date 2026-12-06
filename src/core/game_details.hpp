// Pure core: no OBS, no Qt. What one game's ESPN summary holds beyond the score:
// the plays (shots with their place on the court), team stats, the game leaders
// and the home team's win probability after each play.
#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace bscore {

enum class TeamSide { Home, Away };

enum class PlayKind {
	Made,            // a field goal in
	Missed,          // a field goal off
	FreeThrowMade,
	FreeThrowMissed,
	Rebound,
	Turnover,
	Steal,
	Block,
	Foul,
	Substitution,
	Timeout,
	PeriodEnd,       // end of a quarter, half or the game
	JumpBall,
	Other,
};

struct Play {
	int sequence = 0;
	std::string id;        // the feed's play id, which the win probability points refer to
	PlayKind kind = PlayKind::Other;
	std::optional<TeamSide> side;
	int period = 0;        // 1..4 (college: 1..2), 5+ overtime
	std::string clock;     // "10:29"
	std::string text;      // the feed's sentence, in English
	std::string type;      // the feed's play type: "Pullup Jump Shot"
	int points = 0;        // points scored by the play (made shots and free throws)
	int attempted = 0;     // points the shot was worth: 1, 2 or 3
	bool has_position = false; // a field goal with its place on the court
	double x = 0, y = 0;   // feet: x across the court (0-50), y out from the basket
	int home_score = 0, away_score = 0; // the score after the play
};

struct GameLeader {
	std::string category; // "points", "rebounds", "assists"
	std::string team_id;
	std::string name;       // "Desmond Bane"
	std::string short_name; // "D. Bane"
	std::string headshot;
	std::string value;      // "21"
};

struct GameDetails {
	std::string home_id, away_id;
	std::string home_name, away_name;
	// Team stats by ESPN name ("fieldGoalPct" -> "49"), as displayed.
	std::map<std::string, std::string> home_stats, away_stats;
	std::vector<Play> plays;          // in game order
	std::vector<GameLeader> leaders;  // both teams
	std::vector<double> win_probability; // the home team's chance after each play, 0..1; empty when none
	std::vector<std::string> win_probability_plays; // the play id of each point (empty ids when the feed has none)
	std::string venue, city;
	int attendance = 0;
};

// Parses /apis/site/v2/sports/basketball/<league>/summary?event=<id>. nullopt for a body
// that is not a summary.
std::optional<GameDetails> parse_summary(const std::string &body);

std::string summary_url(const std::string &league, const std::string &event_id);

bool is_field_goal(PlayKind kind);

} // namespace bscore
