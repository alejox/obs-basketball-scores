// Pure core: no OBS, no Qt. Replays: which plays the dock lists, how its buttons move
// between them, the game as it stood at one play, the plays replayed on their own and
// the cursor every source reads.
#pragma once

#include "core/game_details.hpp"

#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace bscore {

enum class ReplayFilter { All, Baskets, Threes, Misses, Defense };

// Plays worth replaying. "All": every field goal, block, steal and turnover; "Baskets":
// field goals in; "Threes": threes in; "Misses": field goals off; "Defense": blocks
// (also a shot the feed files as missed with "blocks" in it) and steals. Free throws,
// rebounds, fouls, substitutions, timeouts and the ends of periods never.
bool replayable(const Play &play, ReplayFilter filter);

// The sequences of the plays that pass `filter`, in game order.
std::vector<int> replay_list(const std::vector<Play> &plays, ReplayFilter filter);

enum class ReplayStep { First, Previous, Repeat, Next, Live };

// Where a button takes the cursor. `current` is the play on replay, or -1 while live.
// Returns the play to replay, or -1 for live: "Previous" from live goes to the latest
// play, "Next" after the last one returns to live, and "Previous" on the first one
// stays there. With nothing to replay every step stays live.
int replay_step(const std::vector<Play> &plays, ReplayFilter filter, int current, ReplayStep step);

// The play with this sequence, or null.
const Play *find_play(const std::vector<Play> &plays, int sequence);

// The game as it stood right after the play `sequence`: its plays and win probability
// up to that one (stats, leaders and the rest as they are). The whole game when the
// play is not there.
GameDetails details_until(const GameDetails &details, int sequence);

// Points per period from the plays' running score: what the score by period read
// after the last of `plays`. Empty without plays.
struct PeriodPoints {
	std::vector<int> home, away;
};
PeriodPoints period_points(const std::vector<Play> &plays);

// Seconds left on a game clock: "1:45" -> 105, "45.3" -> 45.3. -1 when it is not a clock.
double clock_seconds(const std::string &clock);

// The last two minutes of the game: the last regular period (`regular_periods`: 4, or
// 2 in college) or an overtime, with two minutes or less on the clock.
bool last_two_minutes(const Play &play, int regular_periods);

// The length of a regular period in seconds, from the clock the first period starts
// with (12:00 in the NBA, 10:00 in FIBA and the WNBA, 20:00 in college halves).
// 12 minutes when the plays do not tell.
double period_length(const std::vector<Play> &plays);

// Seconds into the game when the play happened, overtimes of five minutes after
// `regular_periods` periods of `length` seconds. -1 without a period.
double game_seconds(const Play &play, double length, int regular_periods);

// The length of the whole game: the regular periods and the overtimes played.
double game_length(int periods_played, double length, int regular_periods);

// What replays on its own as soon as it comes in.
struct AutoReplay {
	bool threes = false;       // every three in
	bool last_minutes = false; // every field goal in during the last two minutes
	int regular_periods = 4;
};

bool replays_itself(const Play &play, const AutoReplay &options);

// Spots, among the plays that came in since the previous call, the newest one that
// replays itself. The first call for a game only learns the plays it already has.
class AutoReplayWatch {
public:
	std::optional<int> update(const std::string &event_id, const std::vector<Play> &plays,
				  const AutoReplay &options);

private:
	std::string event_;
	int last_ = -1; // the sequence of the last play seen
	bool primed_ = false;
};

// What the dock is replaying, read by every source. Thread-safe.
struct ReplayCursor {
	std::string event_id;  // the game being replayed
	int sequence = -1;     // the play on replay, -1: live
	uint64_t revision = 0; // changes with every button press, even on the same play
	double speed = 1.0;    // how fast the ball travels: 0.5 slow, 1 normal, 2 fast
	bool badge = true;     // sources mark the replay ("REPETICIÓN · 4C 1:32")

	bool replaying(const std::string &event) const { return sequence >= 0 && !event.empty() && event == event_id; }
};

class ReplayChannel {
public:
	ReplayCursor get() const;
	// Replays `sequence` of `event_id` (-1: back to live). Bumps the revision.
	void show(const std::string &event_id, int sequence);
	// Leaves the revision alone: a replay in progress carries on.
	void set_options(double speed, bool badge);

private:
	mutable std::mutex mutex_;
	ReplayCursor cursor_;
};

// The one the dock drives and the sources read.
ReplayChannel &replay_channel();

} // namespace bscore
