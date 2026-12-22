#pragma once

#include <cstdint>

namespace playset::test {
// Move the silent test output without depending on wall-clock timing.
void advance_native_output(std::int64_t frames);
void finish_native_output();
}
