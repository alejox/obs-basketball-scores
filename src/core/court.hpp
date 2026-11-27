// Pure core: no OBS, no Qt. Places the shots of a game on a full court drawing.
#pragma once

#include "core/game_details.hpp"

#include <vector>

namespace bscore {

// A point on the full court: x along its length (0 = left baseline, 1 = right
// baseline), y across it (0 = top sideline, 1 = bottom sideline).
struct CourtPoint {
	double x = 0;
	double y = 0;
};

// Court size in feet, the NBA one (FIBA courts are within a foot or two of it).
inline constexpr double kCourtLength = 94.0;
inline constexpr double kCourtWidth = 50.0;
// The basket's centre, out from the baseline.
inline constexpr double kBasketFromBaseline = 5.25;

// Where a shot lands on the full court. ESPN gives every shot on a half court seen
// from the basket being attacked; the home team attacks the left basket (it is on the
// left everywhere else too) and the away team the right one, so their shots never mix.
CourtPoint shot_point(const Play &play);

struct ShotMark {
	const Play *play = nullptr;
	CourtPoint at;
	int recency = 0; // 0 = the latest shot, 1 = the one before...
};

// Every field goal with a place, newest first.
std::vector<ShotMark> shot_marks(const std::vector<Play> &plays);

// The home lead after each scoring play (negative when the away team leads), from
// 0 at tip-off, one value per play that changed the score.
std::vector<int> lead_series(const std::vector<Play> &plays);

} // namespace bscore
