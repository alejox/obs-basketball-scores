#include "core/narration.hpp"

#include <cmath>
#include <cstdio>
#include <regex>
#include <utility>
#include <vector>

namespace bscore {
namespace {

std::string squash(const std::string &text)
{
	std::string out;
	bool space = false;
	for (char c : text) {
		if (c == '\n' || c == '\r' || c == '\t' || c == ' ') {
			space = true;
			continue;
		}
		if (space && !out.empty())
			out += ' ';
		space = false;
		out += c;
	}
	return out;
}

// "24" feet -> " a 7,3 m"; nothing for shots at the rim.
std::string metres(const std::string &feet)
{
	if (feet.empty())
		return {};
	const int ft = std::atoi(feet.c_str());
	if (ft < 3)
		return {};
	char buf[32];
	std::snprintf(buf, sizeof buf, " a %.1f m", ft * 0.3048);
	std::string out = buf;
	for (char &c : out) {
		if (c == '.')
			c = ',';
	}
	return out;
}

struct Shot {
	std::string name;
	bool three = false;
	bool dunk = false;
};

// The shot description, most specific first.
Shot shot_name(std::string what)
{
	Shot shot;
	shot.three = what.find("three point") != std::string::npos || what.find("three pointer") != std::string::npos;
	const bool bank = what.find("bank") != std::string::npos;
	static const std::vector<std::pair<const char *, const char *>> names = {
		{"step back", "con paso atrás"},
		{"pullup", "tras bote"},
		{"fade away", "en caída"},
		{"fadeaway", "en caída"},
		{"turnaround hook", "gancho en giro"},
		{"turnaround", "en giro"},
		{"floating", "bombita"},
		{"alley oop dunk", "alley-oop con mate"},
		{"alley oop", "alley-oop"},
		{"tip in dunk", "palmeo con mate"},
		{"tip", "palmeo"},
		{"putback", "segunda opción"},
		{"finger roll", "bandeja a una mano"},
		{"reverse dunk", "mate reverso"},
		{"reverse layup", "bandeja reversa"},
		{"heave", "lanzamiento desde lejos"},
		{"hook", "gancho"},
	};
	std::string extra;
	for (const auto &[en, es] : names) {
		if (what.find(en) != std::string::npos) {
			extra = es;
			break;
		}
	}
	if (what.find("dunk") != std::string::npos) {
		shot.dunk = true;
		shot.name = extra.empty() || extra.find("mate") == std::string::npos ? "mate" : extra;
	} else if (what.find("layup") != std::string::npos) {
		if (extra.find("bandeja") != std::string::npos || extra == "alley-oop" || extra == "palmeo" ||
		    extra == "segunda opción")
			shot.name = extra;
		else if (what.find("driving") != std::string::npos)
			shot.name = "bandeja en penetración";
		else if (what.find("running") != std::string::npos)
			shot.name = "bandeja en carrera";
		else if (what.find("cutting") != std::string::npos)
			shot.name = "bandeja tras corte";
		else
			shot.name = "bandeja";
	} else if (shot.three) {
		shot.name = extra.empty() || extra.find("gancho") != std::string::npos ? "triple" : "triple " + extra;
	} else if (extra == "gancho" || extra == "gancho en giro" || extra == "palmeo" || extra == "bombita" ||
		   extra == "lanzamiento desde lejos") {
		shot.name = extra;
		if (extra == "bombita" && what.find("driving") != std::string::npos)
			shot.name = "bombita en penetración";
	} else if (what.find("two point") != std::string::npos) {
		shot.name = "tiro de dos";
	} else if (what.find("running") != std::string::npos) {
		shot.name = "tiro en carrera";
	} else {
		shot.name = extra.empty() ? "tiro en suspensión" : "tiro " + extra;
	}
	if (bank)
		shot.name += " a tablero";
	return shot;
}

std::string ordinal(int n, bool feminine)
{
	if (feminine)
		return std::to_string(n) + ".ª";
	if (n == 1 || n == 3)
		return std::to_string(n) + ".er";
	return std::to_string(n) + ".º";
}

std::string turnover_kind(const std::string &kind)
{
	static const std::vector<std::pair<const char *, const char *>> kinds = {
		{"bad pass", "mal pase"},
		{"lost ball", "balón perdido"},
		{"offensive foul", "falta en ataque"},
		{"offensive goaltending", "interferencia en ataque"},
		{"traveling", "pasos"},
		{"back court", "campo atrás"},
		{"shot clock", "posesión agotada"},
		{"3 second", "tres segundos"},
		{"5 second", "cinco segundos"},
		{"8 second", "ocho segundos"},
		{"double dribble", "dobles"},
		{"discontinue", "dobles"},
		{"kicked ball", "balón pateado"},
		{"out of bounds", "balón fuera"},
		{"palming", "conducción"},
		{"inbound", "saque"},
	};
	for (const auto &[en, es] : kinds) {
		if (kind.find(en) != std::string::npos)
			return es;
	}
	return {};
}

} // namespace

static std::optional<std::string> narrate_raw(const std::string &raw);

std::optional<std::string> narrate_es(const std::string &raw)
{
	std::optional<std::string> out = narrate_raw(raw);
	if (!out)
		return out;
	// A name ending in "Jr." before the sentence's own full stop.
	for (size_t at = out->find(".."); at != std::string::npos; at = out->find("..", at))
		out->erase(at, 1);
	return out;
}

static std::optional<std::string> narrate_raw(const std::string &raw)
{
	const std::string text = squash(raw);
	std::smatch m;

	// Free throws first: "makes free throw 1 of 2", "misses technical free throw".
	static const std::regex free_throw(
		R"(^(.+?) (makes|misses) (?:technical |flagrant |clear path )?free throw(?: (?:flagrant|technical|clear path))?(?: (\d) of (\d))?$)");
	if (std::regex_match(text, m, free_throw)) {
		const bool made = m[2] == "makes";
		std::string out = (made ? "Anota " : "Falla ") + m[1].str() + " el tiro libre";
		if (m[3].matched)
			out += " " + m[3].str() + " de " + m[4].str();
		return out + ".";
	}

	static const std::regex shot(
		R"(^(.+?) (makes|misses) (?:(\d+)-foot )?(.+?)(?: \((.+?) assists\))?$)");
	if (std::regex_match(text, m, shot)) {
		const Shot s = shot_name(m[4].str());
		const std::string who = m[1].str();
		const std::string where = metres(m[3].str());
		std::string out;
		if (m[2] == "makes") {
			if (s.name == "triple")
				out = "¡Triple de " + who + where + "!";
			else if (s.three)
				out = "¡Triple de " + who + " " + s.name.substr(7) + where + "!";
			else if (s.dunk)
				out = "¡" + std::string(1, char(std::toupper(s.name[0]))) + s.name.substr(1) + " de " + who + "!";
			else
				out = "Canasta de " + who + ": " + s.name + where;
			if (m[5].matched)
				out += (out.back() == '!' ? " Asistencia de " : ". Asistencia de ") + m[5].str();
		} else {
			out = "Falla " + who + " " + (s.three ? std::string("un ") : std::string("el ")) + s.name + where;
		}
		if (out.back() != '!' && out.back() != '.')
			out += '.';
		return out;
	}

	static const std::regex block_owner(R"(^(.+?) blocks (.+?) ?'s .*$)");
	if (std::regex_match(text, m, block_owner))
		return "¡Tapón de " + m[1].str() + " a " + m[2].str() + "!";
	static const std::regex block(R"(^(.+?) (?:blocks .*|Block\.)$)");
	if (std::regex_match(text, m, block))
		return "¡Tapón de " + m[1].str() + "!";

	static const std::regex team_rebound(R"(^(.+?) (defensive|offensive|Deadball) [Tt]eam [Rr]ebound\.?$)");
	if (std::regex_match(text, m, team_rebound)) {
		const std::string kind = m[2] == "defensive" ? "defensivo " : m[2] == "offensive" ? "ofensivo " : "";
		return "Rebote " + kind + "de equipo para " + m[1].str() + ".";
	}
	static const std::regex rebound(R"(^(.+?) ([Dd]efensive|[Oo]ffensive) [Rr]ebound\.?$)");
	if (std::regex_match(text, m, rebound)) {
		const bool defensive = m[2] == "defensive" || m[2] == "Defensive";
		return std::string("Rebote ") + (defensive ? "defensivo" : "ofensivo") + " de " + m[1].str() + ".";
	}
	static const std::regex steal(R"(^(.+?) Steal\.$)");
	if (std::regex_match(text, m, steal))
		return "Robo de " + m[1].str() + ".";

	static const std::regex turnover(R"(^(.*?) ?[Tt]urnover(?: \((.+?) steals\))?\.?$)");
	if (std::regex_match(text, m, turnover)) {
		// "<name> <kind> turnover": the kind is one of the known words at the end.
		std::string head = m[1].str();
		std::string kind;
		static const char *const kinds[] = {"out of bounds lost ball", "out of bounds bad pass", "step out of bounds",
						    "offensive goaltending", "offensive foul", "discontinue dribble",
						    "double dribble", "bad pass", "lost ball", "traveling", "back court",
						    "shot clock", "3 second", "5 second", "8 second", "kicked ball",
						    "palming", "inbound", "out of bounds"};
		for (const char *k : kinds) {
			const std::string word = k;
			if (head.size() >= word.size() && head.compare(head.size() - word.size(), word.size(), word) == 0) {
				kind = turnover_kind(word);
				head.erase(head.size() - word.size());
				break;
			}
		}
		while (!head.empty() && head.back() == ' ')
			head.pop_back();
		if (head == "team" || head == "Team")
			head = "equipo";
		std::string out = head.empty() ? std::string("Pérdida") : "Pérdida de " + head;
		if (!kind.empty())
			out += " (" + kind + ")";
		if (m[2].matched)
			out += "; roba " + m[2].str();
		return out + ".";
	}
	static const std::regex traveling(R"(^(.+?) traveling$)");
	if (std::regex_match(text, m, traveling))
		return "Pasos de " + m[1].str() + ".";

	static const std::regex double_tech(R"(^(?:Double )?[Tt]echnical foul: (.+?) and (.+)$)");
	if (std::regex_match(text, m, double_tech))
		return "Doble técnica: " + m[1].str() + " y " + m[2].str() + ".";
	static const std::regex double_foul(R"(^(.+?) double personal foul.*$)");
	if (std::regex_match(text, m, double_foul))
		return "Doble falta personal de " + m[1].str() + ".";
	static const std::regex charge(R"(^(.+?) offensive charge$)");
	if (std::regex_match(text, m, charge))
		return "Falta en ataque de " + m[1].str() + " (carga).";
	static const std::regex flagrant(R"(^(.+?) flagrant foul type (\d)$)");
	if (std::regex_match(text, m, flagrant))
		return "Falta flagrante " + m[2].str() + " de " + m[1].str() + ".";
	static const std::regex technical(R"(^(.+?) (?:technical foul|defensive 3-seconds.*)$)");
	if (std::regex_match(text, m, technical))
		return "Falta técnica a " + m[1].str() + ".";
	static const std::regex foul(R"(^(.+?) (personal take|transition take|personal|shooting|loose ball|offensive|away from play|clear path|inbound)? ?foul(?: \(.*\))?$)");
	if (std::regex_match(text, m, foul)) {
		static const std::vector<std::pair<const char *, const char *>> kinds = {
			{"personal take", " táctica"}, {"transition take", " táctica"}, {"personal", " personal"},
			{"shooting", " en el tiro"},  {"loose ball", " en balón suelto"}, {"offensive", " en ataque"},
			{"away from play", " lejos del balón"}, {"clear path", " en contraataque"}, {"inbound", " en el saque"},
		};
		std::string kind;
		for (const auto &[en, es] : kinds) {
			if (m[2] == en) {
				kind = es;
				break;
			}
		}
		return "Falta" + kind + " de " + m[1].str() + ".";
	}
	static const std::regex foul_on(R"(^Foul on (.+?)\.$)");
	if (std::regex_match(text, m, foul_on))
		return "Falta de " + m[1].str() + ".";

	static const std::regex sub(R"(^(.+?) enters the game for (.+)$)");
	if (std::regex_match(text, m, sub))
		return "Entra " + m[1].str() + " por " + m[2].str() + ".";
	static const std::regex sub_college(R"(^(.+?) subbing (in|out) for (.+)$)");
	if (std::regex_match(text, m, sub_college))
		return (m[2] == "in" ? "Entra " : "Sale ") + m[1].str() + " (" + m[3].str() + ").";

	static const std::regex official_timeout(R"(^(?:Official|TV|Official TV)(?: TV)? [Tt]imeout\.?$)");
	if (std::regex_match(text, m, official_timeout))
		return "Tiempo muerto oficial.";
	static const std::regex timeout(R"(^(?:\(.*?\) )?(?:\[.*?\] )?(.+?)(?: \(.*?\))?(?: \[.*?\])? (?:Full |full |20 Sec\. |30 Sec\. )?[Tt]imeout\.?$)");
	if (std::regex_match(text, m, timeout))
		return "Tiempo muerto de " + m[1].str() + ".";
	static const std::regex timeout_kept(R"(^.*?(retain their timeout|retains its timeout|charged with a timeout)$)");
	if (std::regex_match(text, m, timeout_kept))
		return m[1].str().find("charged") != std::string::npos ? "Se cobra el tiempo muerto tras la revisión."
								       : "La revisión le da la razón: conserva su tiempo muerto.";

	static const std::regex period_end(R"(^End of (?:the )?(\d)(?:st|nd|rd|th) ([Qq]uarter|[Hh]alf|[Oo]vertime)$)");
	if (std::regex_match(text, m, period_end)) {
		const int n = std::stoi(m[1].str());
		const char k = char(std::tolower(m[2].str()[0]));
		if (k == 'q')
			return "Fin del " + ordinal(n, false) + " cuarto.";
		if (k == 'h')
			return n == 1 ? std::string("Fin de la primera mitad.") : std::string("Fin de la segunda mitad.");
		return "Fin de la " + ordinal(n, true) + " prórroga.";
	}
	if (text == "End of Game" || text == "End of game")
		return "Final del partido.";
	static const std::regex won(R"(^(.+?) (won|lost) by (\d+)$)");
	if (std::regex_match(text, m, won))
		return m[1].str() + (m[2] == "won" ? " gana por " : " pierde por ") + m[3].str() + ".";
	static const std::regex period_start(R"(^Start of (?:the )?(\d)(?:st|nd|rd|th) ([Qq]uarter|[Hh]alf|[Oo]vertime)$)");
	if (std::regex_match(text, m, period_start)) {
		const int n = std::stoi(m[1].str());
		const char k = char(std::tolower(m[2].str()[0]));
		if (k == 'q')
			return "Comienza el " + ordinal(n, false) + " cuarto.";
		if (k == 'h')
			return n == 1 ? std::string("Comienza la primera mitad.") : std::string("Comienza la segunda mitad.");
		return "Comienza la " + ordinal(n, true) + " prórroga.";
	}

	static const std::regex jump_won(R"(^Jump Ball (won|lost) by (.+)$)");
	if (std::regex_match(text, m, jump_won))
		return (m[1] == "won" ? "Salto inicial ganado por " : "Salto inicial perdido por ") + m[2].str() + ".";
	if (text == "Start game" || text == "Start of game")
		return "¡Comienza el partido!";
	static const std::regex review(R"(^(?:\(.*?\) )?\[(.+?)\] (REF-INITIATED REVIEW|COACH'S CHALLENGE) \(CALL (STANDS|OVERTURNED|REPLAYCENTER)\)$)");
	if (std::regex_match(text, m, review)) {
		const std::string what = m[2] == "COACH'S CHALLENGE" ? "Challenge de " + m[1].str() : "Revisión arbitral (" + m[1].str() + ")";
		const std::string result = m[3] == "STANDS" ? ": se mantiene la decisión." : m[3] == "OVERTURNED" ? ": se revoca la decisión." : ": revisión en curso.";
		return what + result;
	}
	static const std::regex challenge(R"(^(.+?) Coach's Challenge$)");
	if (std::regex_match(text, m, challenge))
		return "Challenge del entrenador de " + m[1].str() + ".";
	static const std::regex tech_on(R"(^Technical Foul on (.+?)\.$)");
	if (std::regex_match(text, m, tech_on))
		return "Falta técnica a " + m[1].str() + ".";
	static const std::regex jump(R"(^(.+?) vs\. (.+?) \((.+?) gains possession\)$)");
	if (std::regex_match(text, m, jump))
		return "Salto entre " + m[1].str() + " y " + m[2].str() + "; la posesión es para " + m[3].str() + ".";

	static const std::vector<std::pair<std::regex, const char *>> violations = {
		{std::regex(R"(^(.+?) kicked ball violation$)"), "Balón pateado de "},
		{std::regex(R"(^(.+?) (?:defensive )?goaltending violation$)"), "Interferencia de "},
		{std::regex(R"(^(.+?) delay of game(?: violation)?$)"), "Retraso del juego de "},
		{std::regex(R"(^(.+?) lane violation$)"), "Invasión de zona de "},
		{std::regex(R"(^(.+?) jump ball violation$)"), "Violación en el salto de "},
		{std::regex(R"(^(.+?) ejected$)"), "Expulsado "},
	};
	for (const auto &[rule, lead] : violations) {
		if (std::regex_match(text, m, rule))
			return lead + m[1].str() + ".";
	}
	if (text == "delay of game violation")
		return "Retraso del juego.";
	return std::nullopt;
}

} // namespace bscore
