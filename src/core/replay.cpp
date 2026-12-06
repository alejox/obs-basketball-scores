#include "core/replay.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <set>

namespace bscore {

namespace {

bool blocked_shot(const Play &play)
{
	return play.kind == PlayKind::Missed && play.text.find(" blocks ") != std::string::npos;
}

// Index of the play with `sequence`, or -1.
long position_of(const std::vector<Play> &plays, int sequence)
{
	for (size_t i = 0; i < plays.size(); ++i) {
		if (plays[i].sequence == sequence)
			return static_cast<long>(i);
	}
	return -1;
}

} // namespace

bool replayable(const Play &play, ReplayFilter filter)
{
	switch (filter) {
	case ReplayFilter::All:
		return is_field_goal(play.kind) || play.kind == PlayKind::Block || play.kind == PlayKind::Steal ||
		       play.kind == PlayKind::Turnover;
	case ReplayFilter::Baskets:
		return play.kind == PlayKind::Made;
	case ReplayFilter::Threes:
		return play.kind == PlayKind::Made && play.attempted == 3;
	case ReplayFilter::Misses:
		return play.kind == PlayKind::Missed;
	case ReplayFilter::Defense:
		return play.kind == PlayKind::Block || play.kind == PlayKind::Steal || blocked_shot(play);
	}
	return false;
}

std::vector<int> replay_list(const std::vector<Play> &plays, ReplayFilter filter)
{
	std::vector<int> list;
	for (const Play &play : plays) {
		if (replayable(play, filter))
			list.push_back(play.sequence);
	}
	return list;
}

int replay_step(const std::vector<Play> &plays, ReplayFilter filter, int current, ReplayStep step)
{
	const std::vector<int> list = replay_list(plays, filter);
	if (step == ReplayStep::Live || list.empty())
		return -1;
	// The plays are in game order; place `current` among them by that order, so a play
	// the filter hides still has a before and an after.
	const long here = current >= 0 ? position_of(plays, current) : -1;
	switch (step) {
	case ReplayStep::First:
		return list.front();
	case ReplayStep::Repeat:
		return current >= 0 && here >= 0 ? current : list.back();
	case ReplayStep::Previous: {
		if (current < 0 || here < 0)
			return list.back();
		int previous = -1;
		for (const int sequence : list) {
			if (position_of(plays, sequence) < here)
				previous = sequence;
		}
		return previous >= 0 ? previous : current;
	}
	case ReplayStep::Next:
		if (current < 0 || here < 0)
			return -1;
		for (const int sequence : list) {
			if (position_of(plays, sequence) > here)
				return sequence;
		}
		return -1;
	case ReplayStep::Live:
		break;
	}
	return -1;
}

const Play *find_play(const std::vector<Play> &plays, int sequence)
{
	for (const Play &play : plays) {
		if (play.sequence == sequence)
			return &play;
	}
	return nullptr;
}

GameDetails details_until(const GameDetails &details, int sequence)
{
	GameDetails cut = details;
	const long at = position_of(cut.plays, sequence);
	if (at < 0)
		return cut;
	const size_t total = cut.plays.size();
	cut.plays.erase(cut.plays.begin() + at + 1, cut.plays.end());

	// The win probability up to the last point of a play still there.
	std::vector<double> &chance = cut.win_probability;
	std::vector<std::string> &ids = cut.win_probability_plays;
	const bool by_id = ids.size() == chance.size() &&
			   std::any_of(ids.begin(), ids.end(), [](const std::string &id) { return !id.empty(); });
	size_t keep = 0;
	if (by_id) {
		std::set<std::string> kept;
		for (const Play &play : cut.plays) {
			if (!play.id.empty())
				kept.insert(play.id);
		}
		for (size_t i = 0; i < ids.size(); ++i) {
			if (kept.count(ids[i]))
				keep = i + 1;
		}
	} else if (total > 0) {
		// No play ids: as far into the game as the play is.
		keep = static_cast<size_t>(std::llround(static_cast<double>(chance.size()) *
							static_cast<double>(cut.plays.size()) / static_cast<double>(total)));
	}
	keep = std::min(keep, chance.size());
	chance.resize(keep);
	if (ids.size() > keep)
		ids.resize(keep);
	return cut;
}

PeriodPoints period_points(const std::vector<Play> &plays)
{
	PeriodPoints points;
	int home_before = 0, away_before = 0, period = 0;
	int home_now = 0, away_now = 0;
	auto close_period = [&] {
		points.home.push_back(home_now - home_before);
		points.away.push_back(away_now - away_before);
		home_before = home_now;
		away_before = away_now;
	};
	for (const Play &play : plays) {
		if (play.period <= 0)
			continue;
		if (period == 0)
			period = 1;
		while (play.period > period) {
			close_period();
			++period;
		}
		// The running score never goes back; a play without one keeps the last.
		home_now = std::max(home_now, play.home_score);
		away_now = std::max(away_now, play.away_score);
	}
	if (period > 0)
		close_period();
	return points;
}

double clock_seconds(const std::string &clock)
{
	if (clock.empty())
		return -1;
	const size_t colon = clock.find(':');
	char *end = nullptr;
	if (colon == std::string::npos) {
		const double seconds = std::strtod(clock.c_str(), &end);
		return end != clock.c_str() && seconds >= 0 ? seconds : -1;
	}
	const std::string minutes_text = clock.substr(0, colon), seconds_text = clock.substr(colon + 1);
	const long minutes = std::strtol(minutes_text.c_str(), &end, 10);
	if (end == minutes_text.c_str() || minutes < 0)
		return -1;
	const double seconds = std::strtod(seconds_text.c_str(), &end);
	if (end == seconds_text.c_str() || seconds < 0)
		return -1;
	return static_cast<double>(minutes) * 60.0 + seconds;
}

bool last_two_minutes(const Play &play, int regular_periods)
{
	if (play.period < std::max(1, regular_periods))
		return false;
	const double left = clock_seconds(play.clock);
	return left >= 0 && left <= 120.0;
}

namespace {
constexpr double kOvertimeSeconds = 5 * 60;
}

double period_length(const std::vector<Play> &plays)
{
	double longest = 0;
	for (const Play &play : plays) {
		if (play.period == 1)
			longest = std::max(longest, clock_seconds(play.clock));
	}
	// Whole minutes: the first play may come a few seconds after the tip-off.
	return longest > 0 ? std::ceil(longest / 60.0) * 60.0 : 12 * 60.0;
}

double game_seconds(const Play &play, double length, int regular_periods)
{
	if (play.period <= 0)
		return -1;
	const int regular = std::max(1, regular_periods);
	const bool overtime = play.period > regular;
	const double period = overtime ? kOvertimeSeconds : length;
	const double start = overtime ? regular * length + (play.period - regular - 1) * kOvertimeSeconds
				      : (play.period - 1) * length;
	const double left = clock_seconds(play.clock);
	return start + (left >= 0 ? std::clamp(period - left, 0.0, period) : 0.0);
}

double game_length(int periods_played, double length, int regular_periods)
{
	const int regular = std::max(1, regular_periods);
	return regular * length + std::max(0, periods_played - regular) * kOvertimeSeconds;
}

bool replays_itself(const Play &play, const AutoReplay &options)
{
	if (play.kind != PlayKind::Made)
		return false;
	if (options.threes && play.attempted == 3)
		return true;
	return options.last_minutes && last_two_minutes(play, options.regular_periods);
}

std::optional<int> AutoReplayWatch::update(const std::string &event_id, const std::vector<Play> &plays,
					   const AutoReplay &options)
{
	const int last = plays.empty() ? -1 : plays.back().sequence;
	if (event_id != event_ || !primed_) {
		event_ = event_id;
		primed_ = !event_id.empty();
		last_ = last;
		return std::nullopt;
	}
	if (last == last_)
		return std::nullopt;
	// Where the new plays start. A summary that lost the last play seen (a correction)
	// starts over from here, with nothing new.
	long from = 0;
	if (last_ >= 0) {
		const long seen = position_of(plays, last_);
		if (seen < 0) {
			last_ = last;
			return std::nullopt;
		}
		from = seen + 1;
	}
	last_ = last;
	std::optional<int> newest;
	for (size_t i = static_cast<size_t>(from); i < plays.size(); ++i) {
		if (replays_itself(plays[i], options))
			newest = plays[i].sequence;
	}
	return newest;
}

ReplayCursor ReplayChannel::get() const
{
	std::lock_guard lock(mutex_);
	return cursor_;
}

void ReplayChannel::show(const std::string &event_id, int sequence)
{
	std::lock_guard lock(mutex_);
	cursor_.event_id = event_id;
	cursor_.sequence = sequence;
	++cursor_.revision;
}

void ReplayChannel::set_options(double speed, bool badge)
{
	std::lock_guard lock(mutex_);
	cursor_.speed = std::clamp(speed, 0.25, 4.0);
	cursor_.badge = badge;
}

ReplayChannel &replay_channel()
{
	static ReplayChannel channel;
	return channel;
}

} // namespace bscore
