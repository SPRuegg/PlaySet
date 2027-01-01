#include "waveform_overview.hpp"

#include "macos/waveform_source_version.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

namespace playset {
namespace {
constexpr std::int64_t minimum_bucket_frames = 256;
constexpr std::size_t stereo_channels = 2;
constexpr std::size_t maximum_stems = 256;

void check_cancelled(std::stop_token cancellation) {
  if (cancellation.stop_requested())
    throw std::runtime_error("Waveform generation was cancelled.");
}

bool same_attributes(const StemInfo &a, const StemInfo &b) {
  return a.format == b.format && a.sample_rate == b.sample_rate &&
      a.channels == b.channels && a.frames == b.frames;
}
}

WaveformOverview generate_waveform(std::span<const StemInfo> stems,
                                   std::size_t bucket_limit,
                                   std::stop_token cancellation) {
  check_cancelled(cancellation);
  if (stems.empty() || stems.size() > maximum_stems)
    throw std::invalid_argument("A waveform requires between 1 and 256 stems.");
  if (bucket_limit == 0 || bucket_limit > maximum_waveform_buckets)
    throw std::invalid_argument("A waveform requires between 1 and 65536 buckets.");

  std::vector<StemReader> readers;
  std::vector<detail::WaveformSourceVersion> versions;
  readers.reserve(stems.size());
  versions.reserve(stems.size());
  std::int64_t total_frames = 0;
  for (const auto &expected : stems) {
    check_cancelled(cancellation);
    versions.emplace_back(expected.path);
    readers.push_back(StemReader::open(expected.path));
    const auto &actual = readers.back().info();
    if (!same_attributes(expected, actual))
      throw std::runtime_error("Waveform source attributes have changed: " + expected.path.string());
    if (actual.sample_rate != stems.front().sample_rate || actual.format != stems.front().format)
      throw std::invalid_argument("Waveform stems must share their audio format and sample rate.");
    total_frames = std::max(total_frames, actual.frames);
  }

  const auto limit = static_cast<std::int64_t>(bucket_limit);
  const auto frames_per_bucket = std::max(minimum_bucket_frames, 1 + (total_frames - 1) / limit);
  const auto bucket_count = static_cast<std::size_t>(1 + (total_frames - 1) / frames_per_bucket);
  WaveformOverview result{stems.front().sample_rate, total_frames, frames_per_bucket,
                          std::vector<WaveformBucket>(bucket_count)};
  std::array<double, decode_block_frames * stereo_channels> combined{};
  std::array<float, decode_block_frames * stereo_channels> decoded{};
  for (std::int64_t first = 0; first < total_frames;) {
    const auto frames = static_cast<std::size_t>(std::min<std::int64_t>(decode_block_frames, total_frames - first));
    std::fill(combined.begin(), combined.end(), 0);
    for (auto &reader : readers) {
      check_cancelled(cancellation);
      const auto available = static_cast<std::size_t>(
          std::clamp<std::int64_t>(reader.info().frames - first, 0, frames));
      if (available == 0) continue;
      const auto samples = available * stereo_channels;
      if (reader.read(std::span(decoded).first(samples)) != available)
        throw std::runtime_error("Source audio ended during waveform generation: " + reader.info().path.string());
      for (std::size_t sample = 0; sample < samples; ++sample)
        combined[sample] += decoded[sample];
    }
    for (std::size_t frame = 0; frame < frames; ++frame) {
      auto &bucket = result.buckets[static_cast<std::size_t>(
          (first + static_cast<std::int64_t>(frame)) / frames_per_bucket)];
      const auto left = combined[frame * stereo_channels];
      const auto right = combined[frame * stereo_channels + 1];
      bucket.minimum = std::min({bucket.minimum, left, right});
      bucket.maximum = std::max({bucket.maximum, left, right});
      result.peak = std::max({result.peak, std::abs(left), std::abs(right)});
    }
    first += static_cast<std::int64_t>(frames);
  }
  check_cancelled(cancellation);
  for (const auto &version : versions) version.verify_unchanged();
  return result;
}

} // namespace playset
