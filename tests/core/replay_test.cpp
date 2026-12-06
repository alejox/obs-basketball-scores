#include "core/replay.hpp"

#include "fixtures.hpp"
#include "test_harness.hpp"

using namespace bscore;

namespace {

Play play(int sequence, PlayKind kind, int attempted = 0, int period = 1, const std::string &clock = "10:00")
{
	Play p;
	p.sequence = sequence;
	p.id = "p" + std::to_string(sequence);
	p.kind = kind;
	p.attempted = attempted;
	p.points = kind == PlayKind::Made ? attempted : 0;
	p.period = period;
	p.clock = clock;
	return p;
}

// Rebound 5, two in 10, three in 20, free throw 25, miss 30, steal 40, three off 50,
// substitution 55, turnover 60.
std::vector<Play> game_plays()
{
	return {play(5, PlayKind::Rebound),        play(10, PlayKind::Made, 2),   play(20, PlayKind::Made, 3),
		play(25, PlayKind::FreeThrowMade, 1), play(30, PlayKind::Missed, 2), play(40, PlayKind::Steal),
		play(50, PlayKind::Missed, 3),       play(55, PlayKind::Substitution), play(60, PlayKind::Turnover)};
}

} // namespace

TEST_CASE(the_filters_pick_their_family)
{
	auto plays = game_plays();
	plays[4].text = "Bam Adebayo blocks Jalen Brunson 's 4-foot driving layup";
	CHECK(replay_list(plays, ReplayFilter::All) == (std::vector<int>{10, 20, 30, 40, 50, 60}));
	CHECK(replay_list(plays, ReplayFilter::Baskets) == (std::vector<int>{10, 20}));
	CHECK(replay_list(plays, ReplayFilter::Threes) == (std::vector<int>{20}));
	CHECK(replay_list(plays, ReplayFilter::Misses) == (std::vector<int>{30, 50}));
	CHECK(replay_list(plays, ReplayFilter::Defense) == (std::vector<int>{30, 40}));
}

TEST_CASE(the_buttons_walk_the_list)
{
	const auto plays = game_plays();
	const ReplayFilter all = ReplayFilter::All;
	CHECK_EQ(replay_step(plays, all, -1, ReplayStep::Previous), 60); // from live: the latest play
	CHECK_EQ(replay_step(plays, all, -1, ReplayStep::Repeat), 60);
	CHECK_EQ(replay_step(plays, all, -1, ReplayStep::Next), -1);
	CHECK_EQ(replay_step(plays, all, -1, ReplayStep::First), 10);
	CHECK_EQ(replay_step(plays, all, 30, ReplayStep::Previous), 20);
	CHECK_EQ(replay_step(plays, all, 30, ReplayStep::Next), 40);
	CHECK_EQ(replay_step(plays, all, 30, ReplayStep::Repeat), 30);
	CHECK_EQ(replay_step(plays, all, 10, ReplayStep::Previous), 10); // stays on the first
	CHECK_EQ(replay_step(plays, all, 60, ReplayStep::Next), -1);     // past the last: live
	CHECK_EQ(replay_step(plays, all, 30, ReplayStep::Live), -1);
}

TEST_CASE(a_play_the_filter_hides_still_has_neighbours)
{
	const auto plays = game_plays();
	// On the miss at 30 with "Threes": the three before it, live after it.
	CHECK_EQ(replay_step(plays, ReplayFilter::Threes, 30, ReplayStep::Previous), 20);
	CHECK_EQ(replay_step(plays, ReplayFilter::Threes, 30, ReplayStep::Next), -1);
	CHECK_EQ(replay_step(plays, ReplayFilter::Threes, 10, ReplayStep::Next), 20);
}

TEST_CASE(nothing_to_replay_stays_live)
{
	const std::vector<Play> none = {play(5, PlayKind::Substitution)};
	CHECK_EQ(replay_step(none, ReplayFilter::All, -1, ReplayStep::Previous), -1);
	CHECK_EQ(replay_step(none, ReplayFilter::All, -1, ReplayStep::First), -1);
	CHECK_EQ(replay_step({}, ReplayFilter::Threes, -1, ReplayStep::Repeat), -1);
}

TEST_CASE(the_game_is_cut_right_after_the_play)
{
	GameDetails details;
	details.plays = game_plays();
	details.home_name = "Knicks";
	// One point per play, the last one without a play of its own.
	for (const Play &p : details.plays) {
		details.win_probability.push_back(0.5);
		details.win_probability_plays.push_back(p.id);
	}
	const GameDetails cut = details_until(details, 30);
	CHECK_EQ(cut.plays.size(), size_t(5));
	CHECK_EQ(cut.plays.back().sequence, 30);
	CHECK_EQ(cut.win_probability.size(), size_t(5));
	CHECK_EQ(cut.win_probability_plays.back(), std::string("p30"));
	CHECK_EQ(cut.home_name, std::string("Knicks"));
	// An unknown play leaves the game whole.
	CHECK_EQ(details_until(details, 999).plays.size(), size_t(9));
	CHECK_EQ(details_until(details, 999).win_probability.size(), size_t(9));
}

TEST_CASE(a_cut_without_play_ids_goes_as_far_as_the_play)
{
	GameDetails details;
	details.plays = game_plays(); // 9 plays
	details.win_probability.assign(18, 0.5);
	details.win_probability_plays.assign(18, "");
	const GameDetails cut = details_until(details, 20); // 3 of 9
	CHECK_EQ(cut.win_probability.size(), size_t(6));
}

TEST_CASE(the_score_by_period_comes_from_the_running_score)
{
	std::vector<Play> plays;
	auto add = [&](int period, int home, int away) {
		Play p = play(static_cast<int>(plays.size()) + 1, PlayKind::Other, 0, period);
		p.home_score = home;
		p.away_score = away;
		plays.push_back(p);
	};
	add(1, 0, 0);
	add(1, 20, 18);
	add(2, 25, 30);
	add(2, 41, 44);
	add(3, 41, 44); // a third period with no points yet
	const PeriodPoints points = period_points(plays);
	CHECK(points.home == (std::vector<int>{20, 21, 0}));
	CHECK(points.away == (std::vector<int>{18, 26, 0}));
	CHECK(period_points({}).home.empty());
}

TEST_CASE(the_whole_game_adds_up_to_the_scoreboard)
{
	const auto details = parse_summary(test_harness::read_fixture("nba_summary.json"));
	REQUIRE(details.has_value());
	const PeriodPoints points = period_points(details->plays);
	CHECK(points.home == (std::vector<int>{22, 14, 25, 25}));
	CHECK(points.away == (std::vector<int>{16, 32, 25, 31}));
	// Every point of the chance names one of the plays.
	REQUIRE(!details->win_probability_plays.empty());
	CHECK_EQ(details->win_probability_plays.size(), details->win_probability.size());
	CHECK_EQ(details->win_probability_plays.front(), details->plays.front().id);
	const int middle = details->plays[details->plays.size() / 2].sequence;
	const GameDetails cut = details_until(*details, middle);
	CHECK(cut.win_probability.size() > 100);
	CHECK(cut.win_probability.size() < details->win_probability.size());
}

TEST_CASE(clocks_are_read)
{
	CHECK_EQ(clock_seconds("1:45"), 105.0);
	CHECK_EQ(clock_seconds("12:00"), 720.0);
	CHECK_NEAR(clock_seconds("45.3"), 45.3, 1e-9);
	CHECK_EQ(clock_seconds("0.0"), 0.0);
	CHECK_EQ(clock_seconds(""), -1.0);
	CHECK_EQ(clock_seconds("Final"), -1.0);
}

TEST_CASE(the_last_two_minutes_are_the_last_period_and_overtime)
{
	CHECK(last_two_minutes(play(1, PlayKind::Made, 2, 4, "1:59"), 4));
	CHECK(last_two_minutes(play(1, PlayKind::Made, 2, 4, "2:00"), 4));
	CHECK(last_two_minutes(play(1, PlayKind::Made, 2, 4, "12.4"), 4));
	CHECK(!last_two_minutes(play(1, PlayKind::Made, 2, 4, "2:01"), 4));
	CHECK(!last_two_minutes(play(1, PlayKind::Made, 2, 3, "0:30"), 4));
	CHECK(last_two_minutes(play(1, PlayKind::Made, 2, 5, "1:00"), 4)); // overtime
	CHECK(last_two_minutes(play(1, PlayKind::Made, 2, 2, "1:00"), 2)); // college: second half
}

TEST_CASE(plays_are_placed_on_the_game_clock)
{
	std::vector<Play> nba = {play(1, PlayKind::JumpBall, 0, 1, "12:00"), play(2, PlayKind::Made, 2, 1, "11:31")};
	CHECK_EQ(period_length(nba), 720.0);
	std::vector<Play> fiba = {play(1, PlayKind::Made, 2, 1, "9:48")};
	CHECK_EQ(period_length(fiba), 600.0);
	CHECK_EQ(period_length({}), 720.0);
	CHECK_EQ(game_seconds(play(1, PlayKind::Made, 2, 1, "12:00"), 720, 4), 0.0);
	CHECK_EQ(game_seconds(play(1, PlayKind::Made, 2, 3, "6:00"), 720, 4), 1800.0);
	CHECK_EQ(game_seconds(play(1, PlayKind::Made, 2, 5, "1:00"), 720, 4), 2880.0 + 240.0); // overtime: 5 minutes
	CHECK_EQ(game_seconds(play(1, PlayKind::Made, 2, 2, "0:00"), 1200, 2), 2400.0);         // college halves
	CHECK_EQ(game_length(4, 720, 4), 2880.0);
	CHECK_EQ(game_length(6, 720, 4), 3480.0);
	CHECK_EQ(game_length(1, 720, 4), 2880.0);
}

TEST_CASE(what_replays_itself)
{
	const AutoReplay threes{true, false, 4};
	const AutoReplay late{false, true, 4};
	CHECK(replays_itself(play(1, PlayKind::Made, 3, 1), threes));
	CHECK(!replays_itself(play(1, PlayKind::Missed, 3, 1), threes));
	CHECK(!replays_itself(play(1, PlayKind::Made, 2, 1), threes));
	CHECK(replays_itself(play(1, PlayKind::Made, 2, 4, "0:40"), late));
	CHECK(!replays_itself(play(1, PlayKind::FreeThrowMade, 1, 4, "0:40"), late));
	CHECK(!replays_itself(play(1, PlayKind::Made, 3, 1), late));
	CHECK(!replays_itself(play(1, PlayKind::Made, 3, 4, "0:40"), AutoReplay{}));
}

TEST_CASE(a_new_play_is_spotted_once)
{
	AutoReplayWatch watch;
	const AutoReplay threes{true, false, 4};
	std::vector<Play> plays = game_plays();
	CHECK(!watch.update("g1", plays, threes)); // learns the three at 20
	CHECK(!watch.update("g1", plays, threes));
	plays.push_back(play(70, PlayKind::Made, 2));
	CHECK(!watch.update("g1", plays, threes));
	plays.push_back(play(80, PlayKind::Made, 3));
	plays.push_back(play(85, PlayKind::Made, 3));
	plays.push_back(play(90, PlayKind::Rebound));
	const auto three = watch.update("g1", plays, threes);
	CHECK(three && *three == 85); // the newest of the batch
	CHECK(!watch.update("g1", plays, threes));
	// Another game: learns again, no replay of its old plays.
	CHECK(!watch.update("g2", plays, threes));
}

TEST_CASE(a_corrected_summary_is_not_new)
{
	AutoReplayWatch watch;
	const AutoReplay threes{true, false, 4};
	std::vector<Play> plays = game_plays();
	CHECK(!watch.update("g1", plays, threes));
	plays.back() = play(61, PlayKind::Made, 3); // the last play seen is gone
	CHECK(!watch.update("g1", plays, threes));
	plays.push_back(play(62, PlayKind::Made, 3));
	const auto three = watch.update("g1", plays, threes);
	CHECK(three && *three == 62);
}

TEST_CASE(the_first_play_of_a_game_is_spotted)
{
	AutoReplayWatch watch;
	const AutoReplay threes{true, false, 4};
	std::vector<Play> plays;
	CHECK(!watch.update("g1", plays, threes));
	plays.push_back(play(3, PlayKind::Made, 3));
	const auto three = watch.update("g1", plays, threes);
	CHECK(three && *three == 3);
}

TEST_CASE(the_channel_bumps_the_revision_on_every_press)
{
	ReplayChannel channel;
	channel.show("g1", 30);
	const ReplayCursor a = channel.get();
	CHECK(a.replaying("g1"));
	CHECK(!a.replaying("g2"));
	channel.show("g1", 30); // "repeat"
	const ReplayCursor b = channel.get();
	CHECK(b.revision > a.revision);
	channel.set_options(2.0, false);
	const ReplayCursor c = channel.get();
	CHECK_EQ(c.revision, b.revision);
	CHECK_EQ(c.speed, 2.0);
	CHECK(!c.badge);
	channel.show("g1", -1);
	CHECK(!channel.get().replaying("g1"));
}
