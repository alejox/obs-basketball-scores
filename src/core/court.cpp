#include "core/court.hpp"

#include <algorithm>

namespace bscore {

CourtPoint shot_point(const Play &play)
{
	// ESPN: x across the court (0-50 ft), y out from the basket (about 0.75 ft at the rim).
	const double out = std::clamp(play.y - 0.75 + kBasketFromBaseline, 0.0, kCourtLength / 2);
	const double across = std::clamp(play.x / kCourtWidth, 0.0, 1.0);
	const bool home = !play.side || *play.side == TeamSide::Home;
	if (home)
		return {out / kCourtLength, 1.0 - across};
	return {1.0 - out / kCourtLength, across};
}

std::vector<ShotMark> shot_marks(const std::vector<Play> &plays)
{
	std::vector<ShotMark> out;
	int rank = 0;
	for (auto it = plays.rbegin(); it != plays.rend(); ++it) {
		if (!it->has_position || !is_field_goal(it->kind))
			continue;
		out.push_back({&*it, shot_point(*it), rank++});
	}
	return out;
}

std::vector<int> lead_series(const std::vector<Play> &plays)
{
	std::vector<int> out{0};
	int last = 0;
	for (const Play &play : plays) {
		const int lead = play.home_score - play.away_score;
		if (lead != last && (play.home_score > 0 || play.away_score > 0)) {
			out.push_back(lead);
			last = lead;
		}
	}
	return out;
}

} // namespace bscore
