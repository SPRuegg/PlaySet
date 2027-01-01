#pragma once

#include "audio/loading/stem_loader.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <stop_token>
#include <vector>

namespace playset {

inline constexpr std::size_t maximum_waveform_buckets = 65536;

struct WaveformBucket {
  double minimum = 0;
  double maximum = 0;
};

struct WaveformOverview {
  double sample_rate;
  std::int64_t total_frames;
  std::int64_t frames_per_bucket;
  std::vector<WaveformBucket> buckets;
  double peak = 0;
};

// Blocking decoding with independent readers; use a background, non-audio thread.
// Sums the supplied stems at unity without clipping or applying mixer settings.
// Throws on failure or cancellation rather than returning an incomplete overview.
[[nodiscard]] WaveformOverview generate_waveform(
    std::span<const StemInfo> stems,
    std::size_t bucket_limit = maximum_waveform_buckets,
    std::stop_token cancellation = {});

} // namespace playset
