#include "core/league_catalog.hpp"

namespace bscore {

const std::vector<League> &league_catalog()
{
	// Every slug was checked against the live API; the country codes are the
	// ones ESPN uses for its flag images.
	static const std::vector<League> leagues = {
		{"nba", "NBA", "usa", "46", "https://a.espncdn.com/i/teamlogos/leagues/500-dark/nba.png"},
		{"wnba", "WNBA", "usa", "59", "https://a.espncdn.com/i/teamlogos/leagues/500-dark/wnba.png"},
		{"nba-development", "NBA G League", "usa", "69", "https://a.espncdn.com/i/teamlogos/leagues/500/nba_gleague.png"},
		{"mens-college-basketball", "NCAA Basketball (masculino)", "usa", "41",
		 "https://a.espncdn.com/redesign/assets/img/icons/NCAASports_MensBasketball.png", "&groups=50", true},
		{"womens-college-basketball", "NCAA Basketball (femenino)", "usa", "54",
		 "https://a.espncdn.com/redesign/assets/img/icons/NCAASports_WomensBasketball.png", "&groups=50", true},
		{"nbl", "NBL Australia", "aus", "55", "https://a.espncdn.com/i/teamlogos/leagues/500-dark/nbl.png"},
		{"fiba", "FIBA (Mundial y eliminatorias)", "", "53", "https://a.espncdn.com/i/teamlogos/leagues/500-dark/fiba.png"},
		{"mens-olympics-basketball", "Juegos Olímpicos (masculino)", "", "3766",
		 "https://a.espncdn.com/i/teamlogos/leagues/500-dark/fiba.png"},
		{"womens-olympics-basketball", "Juegos Olímpicos (femenino)", "", "3767",
		 "https://a.espncdn.com/i/teamlogos/leagues/500-dark/fiba.png"},
		{"nba-summer-las-vegas", "NBA Summer League", "usa", "63", "https://a.espncdn.com/i/teamlogos/leagues/500-dark/nba.png"},
	};
	return leagues;
}

const League *find_league(const std::string &slug)
{
	for (const League &league : league_catalog()) {
		if (slug == league.slug)
			return &league;
	}
	return nullptr;
}

const League *find_league_by_espn_id(const std::string &espn_id)
{
	if (espn_id.empty())
		return nullptr;
	for (const League &league : league_catalog()) {
		if (espn_id == league.espn_id)
			return &league;
	}
	return nullptr;
}

std::string country_flag_url(const std::string &country)
{
	if (country.empty())
		return {};
	return "https://a.espncdn.com/i/teamlogos/countries/500/" + country + ".png";
}

} // namespace bscore
