#pragma once
#include <stdint.h>
#include <string>
#include "mc/timeutil.h"

namespace mc {

std::string lunarZh(const TzRule& tz, int64_t epoch);

} // namespace mc
