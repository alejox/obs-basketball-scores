#include "core/narration.hpp"

#include "fixtures.hpp"
#include "test_harness.hpp"

#include <sstream>
#include <string>

using namespace bscore;

namespace {
std::string es(const char *text)
{
	return narrate_es(text).value_or("<none>");
}
} // namespace

TEST_CASE(tells_the_shots)
{
	CHECK_EQ(es("Isaiah Joe makes 24-foot three point jumper (Kevin Huerter assists)"),
		 std::string("¡Triple de Isaiah Joe a 7,3 m! Asistencia de Kevin Huerter."));
	CHECK_EQ(es("Kevin Huerter makes 1-foot layup (Ausar Thompson assists)"),
		 std::string("Canasta de Kevin Huerter: bandeja. Asistencia de Ausar Thompson."));
	CHECK_EQ(es("Paolo Banchero misses 16-foot pullup jump shot"),
		 std::string("Falla Paolo Banchero el tiro tras bote a 4,9 m."));
	CHECK_EQ(es("Jalen Duren makes 2-foot alley oop dunk (Cade Cunningham assists)"),
		 std::string("¡Alley-oop con mate de Jalen Duren! Asistencia de Cade Cunningham."));
	CHECK_EQ(es("Franz Wagner misses 26-foot three point step back jumpshot"),
		 std::string("Falla Franz Wagner un triple con paso atrás a 7,9 m."));
	CHECK_EQ(es("Desmond Bane makes 23-foot three point step back jumpshot (Jalen Suggs assists)"),
		 std::string("¡Triple de Desmond Bane con paso atrás a 7,0 m! Asistencia de Jalen Suggs."));
	CHECK_EQ(es("Kelly Oubre Jr. offensive rebound"), std::string("Rebote ofensivo de Kelly Oubre Jr."));
	CHECK_EQ(es("Tre Norman makes free throw 1 of 2"), std::string("Anota Tre Norman el tiro libre 1 de 2."));
	CHECK_EQ(es("Tre Norman misses free throw flagrant 2 of 2"), std::string("Falla Tre Norman el tiro libre 2 de 2."));
}

TEST_CASE(tells_the_rest_of_the_game)
{
	CHECK_EQ(es("Wendell Carter Jr. blocks Cade Cunningham 's 8-foot driving layup"),
		 std::string("¡Tapón de Wendell Carter Jr. a Cade Cunningham!"));
	CHECK_EQ(es("Ausar Thompson defensive rebound"), std::string("Rebote defensivo de Ausar Thompson."));
	CHECK_EQ(es("Rueben Chinyelu Defensive Rebound."), std::string("Rebote defensivo de Rueben Chinyelu."));
	CHECK_EQ(es("Pistons offensive team rebound"), std::string("Rebote ofensivo de equipo para Pistons."));
	CHECK_EQ(es("Jalen Suggs bad pass\nturnover (Isaiah Joe steals)"),
		 std::string("Pérdida de Jalen Suggs (mal pase); roba Isaiah Joe."));
	CHECK_EQ(es("Chandler Jackson Steal."), std::string("Robo de Chandler Jackson."));
	CHECK_EQ(es("Paolo Banchero shooting foul"), std::string("Falta en el tiro de Paolo Banchero."));
	CHECK_EQ(es("Jalen Duren offensive charge"), std::string("Falta en ataque de Jalen Duren (carga)."));
	CHECK_EQ(es("Anthony Black enters the game for Jalen Suggs"), std::string("Entra Anthony Black por Jalen Suggs."));
	CHECK_EQ(es("Magic Full timeout"), std::string("Tiempo muerto de Magic."));
	CHECK_EQ(es("Official TV Timeout"), std::string("Tiempo muerto oficial."));
	CHECK_EQ(es("End of the 3rd Quarter"), std::string("Fin del 3.er cuarto."));
	CHECK_EQ(es("End of 1st half"), std::string("Fin de la primera mitad."));
	CHECK_EQ(es("End of Game"), std::string("Final del partido."));
	CHECK_EQ(es("Wendell Carter Jr. vs. Jalen Duren (Paolo Banchero gains possession)"),
		 std::string("Salto entre Wendell Carter Jr. y Jalen Duren; la posesión es para Paolo Banchero."));
	CHECK_EQ(es("team shot clock turnover"), std::string("Pérdida de equipo (posesión agotada)."));
	CHECK_EQ(es("Florida Turnover."), std::string("Pérdida de Florida."));
	CHECK(!narrate_es("Something the rules have never seen").has_value());
}

TEST_CASE(knows_almost_every_real_play)
{
	std::istringstream lines(test_harness::read_fixture("play_texts.txt"));
	std::string line;
	int total = 0, told = 0;
	while (std::getline(lines, line)) {
		if (line.empty())
			continue;
		++total;
		told += narrate_es(line).has_value();
	}
	CHECK(total > 3000);
	std::printf("narration: %d of %d plays (%.1f%%)\n", told, total, 100.0 * told / total);
	CHECK(told * 100 >= total * 97);
}
