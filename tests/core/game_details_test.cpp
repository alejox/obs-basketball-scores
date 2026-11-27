#include "core/court.hpp"
#include "core/game_details.hpp"

#include "fixtures.hpp"
#include "test_harness.hpp"

#include <cmath>
#include <string>

using namespace bscore;

TEST_CASE(parses_a_real_summary)
{
	const auto details = parse_summary(test_harness::read_fixture("nba_summary.json"));
	REQUIRE(details.has_value());
	CHECK_EQ(details->home_id, std::string("19"));
	CHECK_EQ(details->away_id, std::string("8"));
	CHECK_EQ(details->home_name, std::string("Orlando Magic"));
	CHECK_EQ(details->away_stats.at("fieldGoalPct"), std::string("49"));
	CHECK_EQ(details->home_stats.at("totalRebounds"), std::string("41"));
	CHECK_EQ(details->home_stats.at("assists"), std::string("22"));
	REQUIRE(details->plays.size() == 440u);
	CHECK_EQ(details->win_probability.size(), 440u);
	CHECK(std::abs(details->win_probability.front() - 0.474) < 1e-9);
	CHECK_EQ(details->venue, std::string("Kia Center"));
	CHECK_EQ(details->city, std::string("Orlando"));
	CHECK_EQ(details->attendance, 19352);

	const Play &layup = details->plays[10];
	CHECK_EQ(layup.sequence, 20);
	CHECK(layup.kind == PlayKind::Made);
	CHECK(layup.side == TeamSide::Away);
	CHECK_EQ(layup.points, 2);
	CHECK_EQ(layup.attempted, 2);
	CHECK(layup.has_position);
	CHECK_EQ(layup.x, 25.0);
	CHECK_EQ(layup.y, 2.0);
	CHECK_EQ(layup.clock, std::string("10:29"));
	CHECK_EQ(layup.period, 1);

	int field_goals = 0, placed = 0, free_throws = 0;
	for (const Play &play : details->plays) {
		field_goals += is_field_goal(play.kind);
		placed += play.has_position;
		free_throws += play.kind == PlayKind::FreeThrowMade || play.kind == PlayKind::FreeThrowMissed;
		CHECK(!play.has_position || is_field_goal(play.kind)); // free throws are never placed
	}
	CHECK_EQ(field_goals, 162);
	CHECK_EQ(placed, 162);
	CHECK(free_throws > 20);
	CHECK(details->plays.back().kind == PlayKind::PeriodEnd);
	CHECK_EQ(details->plays.back().home_score, 86);
	CHECK_EQ(details->plays.back().away_score, 104);

	// One leader per team and category.
	REQUIRE(details->leaders.size() == 6u);
	CHECK_EQ(details->leaders[0].team_id, std::string("19"));
	CHECK_EQ(details->leaders[0].category, std::string("points"));
	CHECK_EQ(details->leaders[0].name, std::string("Desmond Bane"));
	CHECK_EQ(details->leaders[0].value, std::string("21"));
	CHECK(details->leaders[0].headshot.rfind("https://", 0) == 0);
}

TEST_CASE(rejects_what_is_not_a_summary)
{
	CHECK(!parse_summary(""));
	CHECK(!parse_summary(R"({"code":404})"));
}

TEST_CASE(shots_land_on_their_own_half)
{
	Play home;
	home.side = TeamSide::Home;
	home.x = 25;
	home.y = 0.75; // at the rim
	const CourtPoint h = shot_point(home);
	CHECK(std::abs(h.x - kBasketFromBaseline / kCourtLength) < 1e-9);
	CHECK(std::abs(h.y - 0.5) < 1e-9);
	Play away = home;
	away.side = TeamSide::Away;
	away.x = 10; // left of the basket, seen from it
	const CourtPoint a = shot_point(away);
	CHECK(a.x > 0.5);
	CHECK(std::abs(a.y - 0.2) < 1e-9);
	CHECK(std::abs(shot_point(home).y - 0.5) < 1e-9);
	// A heave from beyond half court stays on its own half.
	home.y = 80;
	CHECK(shot_point(home).x <= 0.5);
}

TEST_CASE(shot_marks_are_newest_first)
{
	const auto details = parse_summary(test_harness::read_fixture("nba_summary.json"));
	REQUIRE(details.has_value());
	const auto marks = shot_marks(details->plays);
	REQUIRE(marks.size() == 162u);
	CHECK_EQ(marks.front().recency, 0);
	CHECK(marks.front().play->sequence > marks.back().play->sequence);
	for (const ShotMark &mark : marks) {
		const bool home = mark.play->side == TeamSide::Home;
		CHECK(home ? mark.at.x <= 0.5 : mark.at.x >= 0.5);
	}
}

TEST_CASE(lead_series_follows_the_score)
{
	std::vector<Play> plays(4);
	plays[0].home_score = 2;
	plays[1].home_score = 2; // a miss: no change
	plays[2].home_score = 2;
	plays[2].away_score = 3;
	plays[3].home_score = 4;
	plays[3].away_score = 3;
	const auto lead = lead_series(plays);
	REQUIRE(lead.size() == 4u);
	CHECK_EQ(lead[0], 0);
	CHECK_EQ(lead[1], 2);
	CHECK_EQ(lead[2], -1);
	CHECK_EQ(lead[3], 1);
}
