#pragma once

#include <string>

#include "serialize.h"

// Render a reply the way redis-cli does, one line per value, ending in a
// newline. Strings are quoted with unprintable bytes escaped, and nested
// arrays line up under their parent's item number.
std::string format_value(const Value &v);
