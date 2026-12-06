#include "core/game_details.hpp"

#include "core/espn.hpp"

#include <json.hpp>

#include <cstdlib>

namespace bscore {
namespace {

using nlohmann::json;

const json &child(const json &object, const char *key)
{
	static const json empty;
	if (!object.is_object())
		return empty;
	const auto it = object.find(key);
	return it == object.end() ? empty : *it;
}

std::string str(const json &object, const char *key)
{
	const json &value = child(object, key);
	if (value.is_string())
		return value.get<std::string>();
	if (value.is_number_integer())
		return std::to_string(value.get<long long>());
	return {};
}

bool flag(const json &object, const char *key)
{
	const json &value = child(object, key);
	return value.is_boolean() && value.get<bool>();
}

int integer(const json &object, const char *key)
{
	const json &value = child(object, key);
	if (value.is_number())
		return static_cast<int>(value.get<double>());
	if (value.is_string())
		return std::atoi(value.get<std::string>().c_str());
	return 0;
}

bool contains(const std::string &text, const char *what)
{
	return text.find(what) != std::string::npos;
}

PlayKind play_kind(const json &play, const std::string &type, const std::string &text)
{
	const bool shooting = flag(play, "shootingPlay");
	const bool scoring = flag(play, "scoringPlay");
	if (contains(type, "Free Throw") || contains(text, "free throw"))
		return scoring ? PlayKind::FreeThrowMade : PlayKind::FreeThrowMissed;
	if (shooting)
		return scoring ? PlayKind::Made : PlayKind::Missed;
	if (contains(type, "End Period") || contains(type, "End Game") || contains(text, "End of"))
		return PlayKind::PeriodEnd;
	if (contains(type, "Rebound") || contains(text, "ebound"))
		return PlayKind::Rebound;
	if (contains(type, "Turnover") || contains(text, "turnover"))
		return PlayKind::Turnover;
	if (contains(type, "Steal") || contains(text, " Steal."))
		return PlayKind::Steal;
	if (contains(type, "Block") || contains(text, " blocks ") || contains(text, " Block."))
		return PlayKind::Block;
	if (contains(type, "Foul") || contains(type, "Charge") || contains(text, " foul"))
		return PlayKind::Foul;
	if (contains(type, "Substitution") || contains(text, "enters the game") || contains(text, "subbing"))
		return PlayKind::Substitution;
	if (contains(type, "imeout") || contains(text, "imeout"))
		return PlayKind::Timeout;
	if (contains(type, "Jump") && contains(type, "ball"))
		return PlayKind::JumpBall;
	if (contains(type, "Jumpball") || contains(text, "gains possession"))
		return PlayKind::JumpBall;
	return PlayKind::Other;
}

void read_team_stats(const json &statistics, std::map<std::string, std::string> &out)
{
	if (!statistics.is_array())
		return;
	for (const json &stat : statistics) {
		const std::string name = str(stat, "name");
		if (!name.empty())
			out[name] = str(stat, "displayValue");
	}
}

} // namespace

bool is_field_goal(PlayKind kind)
{
	return kind == PlayKind::Made || kind == PlayKind::Missed;
}

std::optional<GameDetails> parse_summary(const std::string &body)
{
	const json root = json::parse(body, nullptr, false);
	if (root.is_discarded() || !root.is_object())
		return std::nullopt;
	const json &header = child(root, "header");
	const json &competitions = child(header, "competitions");
	if (!competitions.is_array() || competitions.empty())
		return std::nullopt;

	GameDetails details;
	const json &competitors = child(competitions.front(), "competitors");
	if (competitors.is_array()) {
		for (const json &competitor : competitors) {
			const json &team = child(competitor, "team");
			const bool home = str(competitor, "homeAway") == "home";
			(home ? details.home_id : details.away_id) = str(team, "id");
			(home ? details.home_name : details.away_name) = str(team, "displayName");
		}
	}

	const json &box_teams = child(child(root, "boxscore"), "teams");
	if (box_teams.is_array()) {
		for (const json &entry : box_teams) {
			const std::string id = str(child(entry, "team"), "id");
			if (id == details.home_id)
				read_team_stats(child(entry, "statistics"), details.home_stats);
			else if (id == details.away_id)
				read_team_stats(child(entry, "statistics"), details.away_stats);
		}
	}

	const json &plays = child(root, "plays");
	if (plays.is_array()) {
		for (const json &entry : plays) {
			Play play;
			play.sequence = integer(entry, "sequenceNumber");
			play.id = str(entry, "id");
			play.text = str(entry, "text");
			play.type = str(child(entry, "type"), "text");
			play.kind = play_kind(entry, play.type, play.text);
			play.period = integer(child(entry, "period"), "number");
			play.clock = str(child(entry, "clock"), "displayValue");
			const std::string team = str(child(entry, "team"), "id");
			if (!team.empty() && team == details.home_id)
				play.side = TeamSide::Home;
			else if (!team.empty() && team == details.away_id)
				play.side = TeamSide::Away;
			play.points = flag(entry, "scoringPlay") ? integer(entry, "scoreValue") : 0;
			play.attempted = integer(entry, "pointsAttempted");
			if (play.attempted == 0 && is_field_goal(play.kind))
				play.attempted = integer(entry, "scoreValue");
			const json &at = child(entry, "coordinate");
			const json &x = child(at, "x"), &y = child(at, "y");
			// Plays with no place come as huge negative numbers; free throws have none worth drawing.
			if (is_field_goal(play.kind) && x.is_number() && y.is_number() && x.get<double>() >= -5 &&
			    x.get<double>() <= 55 && y.get<double>() >= -5 && y.get<double>() <= 94) {
				play.has_position = true;
				play.x = x.get<double>();
				play.y = y.get<double>();
			}
			play.home_score = integer(entry, "homeScore");
			play.away_score = integer(entry, "awayScore");
			details.plays.push_back(std::move(play));
		}
	}

	// Leaders: one block per team, each with categories.
	const json &leaders = child(root, "leaders");
	if (leaders.is_array()) {
		for (const json &team_block : leaders) {
			const std::string team_id = str(child(team_block, "team"), "id");
			const json &categories = child(team_block, "leaders");
			if (!categories.is_array())
				continue;
			for (const json &category : categories) {
				const json &list = child(category, "leaders");
				if (!list.is_array() || list.empty())
					continue;
				const json &top = list.front();
				const json &athlete = child(top, "athlete");
				GameLeader leader;
				leader.category = str(category, "name");
				leader.team_id = team_id;
				leader.name = str(athlete, "displayName");
				leader.short_name = str(athlete, "shortName");
				leader.headshot = espn::https_url(str(child(athlete, "headshot"), "href"));
				leader.value = str(top, "displayValue");
				details.leaders.push_back(std::move(leader));
			}
		}
	}

	const json &chances = child(root, "winprobability");
	if (chances.is_array()) {
		for (const json &point : chances) {
			const json &home = child(point, "homeWinPercentage");
			if (home.is_number()) {
				details.win_probability.push_back(home.get<double>());
				details.win_probability_plays.push_back(str(point, "playId"));
			}
		}
	}

	const json &info = child(root, "gameInfo");
	const json &venue = child(info, "venue");
	details.venue = str(venue, "fullName");
	details.city = str(child(venue, "address"), "city");
	details.attendance = integer(info, "attendance");
	return details;
}

std::string summary_url(const std::string &league, const std::string &event_id)
{
	return std::string(espn::kApiBase) + league + "/summary?event=" + event_id;
}

} // namespace bscore
