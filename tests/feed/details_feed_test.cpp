#include "feed/details_feed.hpp"

#include "core/espn.hpp"

#include "fake_http.hpp"
#include "fixtures.hpp"
#include "test_harness.hpp"

using namespace bscore;
using test_harness::FakeHttp;

namespace {

const std::string kSummary = summary_url("nba", "401909314");
const std::string kTable = standings_url("nba");

} // namespace

TEST_CASE(reads_the_summary_and_the_table)
{
	FakeHttp http;
	http.set(kSummary, test_harness::read_fixture("nba_summary.json"));
	http.set(kTable, test_harness::read_fixture("nba_standings.json"));
	int64_t now = 1000;
	DetailsFeed feed(http.get(), [&now] { return now; }, false);
	CHECK(!feed.snapshot().details);

	feed.set_target({"nba", "401909314", "nba", true});
	CHECK_EQ(feed.poll_once(), DetailsFeed::kLiveSeconds);
	const auto snap = feed.snapshot();
	REQUIRE(snap.details != nullptr);
	CHECK_EQ(snap.details->home_name, std::string("Orlando Magic"));
	REQUIRE(snap.standings != nullptr);
	REQUIRE(snap.standings->size() == 2u); // the two conferences
	CHECK_EQ(snap.standings->front().rows.size(), 15u);

	// Nothing due yet: no request.
	http.clear_requests();
	now += 5;
	feed.poll_once();
	CHECK(http.requests().empty());
	// The summary again after 15 s, the table only after 10 min.
	now += 10;
	feed.poll_once();
	REQUIRE(http.requests().size() == 1u);
	CHECK_EQ(http.requests()[0], kSummary);
}

TEST_CASE(a_finished_match_is_read_rarely)
{
	FakeHttp http;
	http.set(kSummary, test_harness::read_fixture("nba_summary.json"));
	int64_t now = 0;
	DetailsFeed feed(http.get(), [&now] { return now; }, false);
	feed.set_target({"nba", "401909314", "", false});
	CHECK_EQ(feed.poll_once(), DetailsFeed::kIdleSeconds);
}

TEST_CASE(a_new_match_drops_the_old_data_and_reads_at_once)
{
	FakeHttp http;
	http.set(kSummary, test_harness::read_fixture("nba_summary.json"));
	int64_t now = 0;
	DetailsFeed feed(http.get(), [&now] { return now; }, false);
	feed.set_target({"nba", "401909314", "", true});
	feed.poll_once();
	REQUIRE(feed.snapshot().details != nullptr);
	feed.set_target({"nba", "999", "", true});
	CHECK(feed.snapshot().details == nullptr);
	http.clear_requests();
	feed.poll_once();
	REQUIRE(http.requests().size() == 1u);
	CHECK_EQ(http.requests()[0], summary_url("nba", "999"));
}

TEST_CASE(failures_retry_sooner_and_keep_nothing_stale)
{
	FakeHttp http;
	http.fail(kSummary);
	int64_t now = 0;
	DetailsFeed feed(http.get(), [&now] { return now; }, false);
	feed.set_target({"nba", "401909314", "", true});
	CHECK_EQ(feed.poll_once(), DetailsFeed::kRetrySeconds);
	CHECK(feed.snapshot().details == nullptr);
}

TEST_CASE(the_worker_thread_starts_and_stops)
{
	FakeHttp http;
	http.set(kSummary, test_harness::read_fixture("nba_summary.json"));
	DetailsFeed feed(http.get(), [] { return int64_t(0); });
	feed.set_target({"nba", "401909314", "", false});
	for (int i = 0; i < 300 && !feed.snapshot().details; ++i)
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	CHECK(feed.snapshot().details != nullptr);
}

TEST_CASE(reads_the_round)
{
	FakeHttp http;
	http.set(espn::day_url("nba", espn::candidate_days(1795564800).front()), test_harness::read_fixture("nba_day.json"));
	int64_t now = 1795564800;
	DetailsFeed feed(http.get(), [&now] { return now; }, false);
	DetailsTarget target;
	target.round_league = "nba";
	feed.set_target(target);
	CHECK_EQ(feed.poll_once(), DetailsFeed::kRoundIdleSeconds); // no live game in the fixture
	const auto snap = feed.snapshot();
	REQUIRE(snap.round != nullptr);
	CHECK_EQ(snap.round->matches.size(), 3u);
}
