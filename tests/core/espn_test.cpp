#include "core/espn.hpp"

#include "fixtures.hpp"
#include "test_harness.hpp"

#include <string>

using namespace bscore;

namespace {

// One live event in the scoreboard shape, with the fields the parser reads.
std::string live_board(const std::string &status_name, const std::string &state, const std::string &home_score)
{
	return R"({"leagues":[{"name":"National Basketball Association","logos":[{"href":"http://a.espncdn.com/l.png"}]}],
	"events":[{"id":"9","uid":"s:40~l:46~e:9","date":"2026-11-22T00:30Z","status":{"displayClock":"5:32","period":3,"type":{"name":")" +
	       status_name + R"(","state":")" + state + R"(","shortDetail":"5:32 - 3rd"}},
	"competitions":[{"competitors":[
	  {"homeAway":"away","score":"70","linescores":[{"value":25},{"value":30},{"value":15}],"records":[{"name":"overall","type":"total","summary":"11-6"}],
	   "team":{"id":"2","displayName":"Boston Celtics","shortDisplayName":"Celtics","abbreviation":"BOS","logo":"https://a.espncdn.com/b.png","color":"008348"}},
	  {"homeAway":"home","score":")" +
	       home_score + R"(","team":{"id":"13","displayName":"Los Angeles Lakers","abbreviation":"LAL","logos":[{"href":"https://a.espncdn.com/l2.png"}]}}]}]}]})";
}

} // namespace

TEST_CASE(parses_a_real_day_scoreboard)
{
	const auto board = espn::parse_scoreboard(test_harness::read_fixture("nba_day.json"));
	REQUIRE(board.has_value());
	CHECK_EQ(board->league_name, std::string("National Basketball Association"));
	// The variant for dark backgrounds wins.
	CHECK(board->league_logo_url.find("500-dark/nba.png") != std::string::npos);
	REQUIRE(board->matches.size() == 3u);

	const Match &first = board->matches[0];
	CHECK_EQ(first.id, std::string("401909314"));
	CHECK_EQ(first.home.name, std::string("Orlando Magic"));
	CHECK_EQ(first.away.name, std::string("Detroit Pistons"));
	CHECK_EQ(first.home.abbreviation, std::string("ORL"));
	CHECK_EQ(first.home.color.value_or(0), 0x0150B5u);
	CHECK(first.state == MatchState::Finished);
	CHECK_EQ(first.home.score.value_or(-1), 86);
	CHECK_EQ(first.away.score.value_or(-1), 104);
	CHECK_EQ(first.league_id, std::string("46"));
	CHECK_EQ(first.period, 4);
	REQUIRE(first.home.linescores.size() == 4u);
	CHECK_EQ(first.home.linescores[0], 22);
	CHECK_EQ(first.away.linescores[3], 31);
	CHECK_EQ(first.home.record, std::string("7-10"));
	CHECK_EQ(first.away.record, std::string("11-6"));
	CHECK_EQ(first.start_utc, 1795564800);
}

TEST_CASE(home_and_away_follow_the_feed_not_the_order)
{
	const auto board = espn::parse_scoreboard(live_board("STATUS_IN_PROGRESS", "in", "64"));
	REQUIRE(board && board->matches.size() == 1u);
	const Match &match = board->matches[0];
	CHECK_EQ(match.home.name, std::string("Los Angeles Lakers"));
	CHECK_EQ(match.away.name, std::string("Boston Celtics"));
	CHECK_EQ(match.league_id, std::string("46")); // from the uid
	CHECK_EQ(match.away.short_name, std::string("Celtics"));
	CHECK_EQ(match.home.short_name, std::string("Los Angeles Lakers")); // falls back to the name
	CHECK_EQ(match.home.logo_url, std::string("https://a.espncdn.com/l2.png")); // from "logos"
	CHECK(!match.home.color.has_value());
	CHECK_EQ(match.away.color.value_or(0), 0x008348u);
	CHECK(match.state == MatchState::Live);
	CHECK_EQ(match.clock, std::string("5:32"));
	CHECK_EQ(match.period, 3);
	CHECK_EQ(match.home.score.value_or(-1), 64);
	CHECK_EQ(match.away.score.value_or(-1), 70);
	CHECK_EQ(match.away.linescores.size(), 3u);
	CHECK(match.home.linescores.empty());
	CHECK_EQ(match.away.record, std::string("11-6"));
	// http logos are upgraded to https.
	CHECK_EQ(board->league_logo_url, std::string("https://a.espncdn.com/l.png"));
}

TEST_CASE(maps_the_status_names)
{
	auto state_of = [](const char *name, const char *state) {
		const auto board = espn::parse_scoreboard(live_board(name, state, "0"));
		return board->matches.at(0).state;
	};
	CHECK(state_of("STATUS_SCHEDULED", "pre") == MatchState::Scheduled);
	CHECK(state_of("STATUS_IN_PROGRESS", "in") == MatchState::Live);
	CHECK(state_of("STATUS_HALFTIME", "in") == MatchState::HalfTime);
	CHECK(state_of("STATUS_END_PERIOD", "in") == MatchState::HalfTime);
	CHECK(state_of("STATUS_FINAL", "post") == MatchState::Finished);
	CHECK(state_of("STATUS_POSTPONED", "post") == MatchState::Postponed);
	CHECK(state_of("STATUS_SOMETHING_NEW", "in") == MatchState::Live);
}

TEST_CASE(every_on_air_status_counts_as_live)
{
	auto match_of = [](const char *name, const char *state) {
		return espn::parse_scoreboard(live_board(name, state, "1"))->matches.at(0);
	};
	// Breaks.
	for (const char *name : {"STATUS_HALFTIME", "STATUS_END_PERIOD", "STATUS_END_OF_REGULATION"}) {
		const Match m = match_of(name, "in");
		CHECK(m.state == MatchState::HalfTime);
		CHECK(m.in_progress());
		CHECK(m.home.score.has_value()); // the score stays on screen
	}
	// Stopped while on air.
	for (const char *name : {"STATUS_SUSPENDED", "STATUS_DELAYED"}) {
		const Match m = match_of(name, "in");
		CHECK(m.state == MatchState::Interrupted);
		CHECK(m.in_progress());
	}
	CHECK(match_of("STATUS_DELAYED", "pre").state == MatchState::Scheduled);
	CHECK(match_of("STATUS_POSTPONED", "pre").state == MatchState::Postponed);
	CHECK(!match_of("STATUS_SUSPENDED", "post").in_progress());
}

TEST_CASE(no_scores_before_kick_off)
{
	const auto board = espn::parse_scoreboard(live_board("STATUS_SCHEDULED", "pre", "0"));
	CHECK(!board->matches.at(0).home.score.has_value());
	CHECK(!board->matches.at(0).away.score.has_value());
}

TEST_CASE(rejects_what_is_not_a_scoreboard)
{
	CHECK(!espn::parse_scoreboard(""));
	CHECK(!espn::parse_scoreboard("not json"));
	CHECK(!espn::parse_scoreboard(R"({"code":400,"message":"Failed to get events endpoint."})"));
	const auto empty = espn::parse_scoreboard(R"({"events":[]})");
	REQUIRE(empty.has_value());
	CHECK(empty->matches.empty());
	// Broken events are skipped, not fatal.
	const auto partial = espn::parse_scoreboard(R"({"events":[{"id":"1"},{"competitions":[]}]})");
	REQUIRE(partial.has_value());
	CHECK(partial->matches.empty());
}

TEST_CASE(builds_the_urls)
{
	CHECK_EQ(espn::month_url("nba", 2026, 11),
		 std::string("https://site.api.espn.com/apis/site/v2/sports/basketball/nba/scoreboard?dates=202611&limit=1000"));
	// College boards list every Division I game, not only the ranked ones.
	CHECK_EQ(espn::day_url("mens-college-basketball", "20261106"),
		 std::string("https://site.api.espn.com/apis/site/v2/sports/basketball/mens-college-basketball/"
			     "scoreboard?dates=20261106&limit=1000&groups=50"));
}

TEST_CASE(candidate_days_start_with_the_us_eastern_date)
{
	// 01:00 UTC on the 7th is the evening of the 6th in New York.
	const auto late = espn::candidate_days(1794142800 - 36 * 3600); // 2026-11-07T01:00Z
	REQUIRE(late.size() == 2u);
	CHECK_EQ(late[0], std::string("20261106"));
	CHECK_EQ(late[1], std::string("20261107"));
	// An afternoon kick-off has a single candidate.
	const auto afternoon = espn::candidate_days(1794142800);
	REQUIRE(afternoon.size() == 1u);
	CHECK_EQ(afternoon[0], std::string("20261108"));
}
