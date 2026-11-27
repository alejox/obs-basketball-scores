// Pure core: no OBS, no Qt. League tables from ESPN's standings endpoint.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace bscore {

struct StandingRow {
	int rank = 0;
	std::string team_id;
	std::string name;         // "Boston Celtics"
	std::string short_name;   // "Celtics" when the feed has one
	std::string abbreviation; // "BOS"
	std::string logo_url;
	int wins = 0, losses = 0;
	std::string win_pct;      // ".684"
	std::string games_behind; // "3.5", "-" for the leader
	std::string streak;       // "W3", "L1"
	std::optional<uint32_t> zone_color; // 0xRRGGBB of a playoff / play-in zone, when the feed marks one
	std::string zone;
};

struct StandingsGroup {
	std::string name; // "Eastern Conference", "Big Ten Conference"
	std::vector<StandingRow> rows; // in rank order
};

// Parses /apis/v2/sports/basketball/<league>/standings. nullopt for a body that is not one.
std::optional<std::vector<StandingsGroup>> parse_standings(const std::string &body);

std::string standings_url(const std::string &league);

// The group holding either team (its conference), else the first group.
// nullptr for no groups.
const StandingsGroup *group_for_teams(const std::vector<StandingsGroup> &groups, const std::string &home_id,
				      const std::string &away_id);

// The rows to show when only `max_rows` fit: all of them if they fit; otherwise a
// window that keeps the highlighted teams visible, starting from the top when it can.
std::vector<StandingRow> visible_rows(const StandingsGroup &group, size_t max_rows, const std::string &home_id,
				      const std::string &away_id);

} // namespace bscore
