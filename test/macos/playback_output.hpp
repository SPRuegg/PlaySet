#pragma once

#include <cstdint>
#include <cstddef>

namespace playset::test {
// Move the silent test output without depending on wall-clock timing.
void advance_native_output(std::int64_t frames);
void finish_native_output();
void fail_next_native_output();
// Render into discarded memory buffers during the next playback inspection.
void render_native_output(std::size_t frames);
}
