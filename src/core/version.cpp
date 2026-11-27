#include "core/version.hpp"

#ifndef BSCORE_VERSION
#error "BSCORE_VERSION must be defined by the build"
#endif

namespace bscore {

const char *core_version()
{
	return BSCORE_VERSION;
}

} // namespace bscore
