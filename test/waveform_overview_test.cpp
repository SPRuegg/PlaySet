#include "fixture_support.hpp"
#include "audio/waveform/waveform_overview.hpp"
#include "audio/waveform/macos/waveform_source_version.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <span>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <vector>

namespace {
using namespace playset;
using namespace playset::test;
namespace fs = std::filesystem;

void require(bool condition, const char *message) {
  if (!condition) throw std::runtime_error(message);
}

template <class Action>
void rejects(Action action, const char *reason) {
  try {
    action();
  } catch (const std::exception &error) {
    require(std::string(error.what()).find(reason) != std::string::npos,
            "Unexpected waveform failure reason");
    return;
  }
  throw std::runtime_error("Expected waveform generation to fail");
}

void write_samples(const fs::path &path, std::span<const std::int16_t> samples,
                   unsigned channels = 1, std::uint32_t rate = 48000) {
  const auto bytes = static_cast<std::uint32_t>(samples.size() * sizeof(std::int16_t));
  std::ofstream out(path, std::ios::binary);
  out.write("RIFF", 4);
  write_little_endian(out, 36 + bytes, 4);
  out.write("WAVEfmt ", 8);
  write_little_endian(out, 16, 4);
  write_little_endian(out, 1, 2);
  write_little_endian(out, channels, 2);
  write_little_endian(out, rate, 4);
  write_little_endian(out, rate * channels * 2, 4);
  write_little_endian(out, channels * 2, 2);
  write_little_endian(out, 16, 2);
  out.write("data", 4);
  write_little_endian(out, bytes, 4);
  for (const auto sample : samples)
    write_little_endian(out, static_cast<std::uint16_t>(sample), 2);
  if (!out) throw std::runtime_error("Could not write waveform fixture");
}

std::vector<StemInfo> information(const PreparedSong &song) {
  std::vector<StemInfo> stems;
  for (const auto &reader : song.stems) stems.push_back(reader.info());
  return stems;
}

void levels() {
  TempFolder temp;
  const auto file = temp.path / "source.wav";
  write_samples(file, std::vector<std::int16_t>(400, 0));
  auto stems = information(prepare_stems(temp.path));
  auto overview = generate_waveform(stems);
  require(overview.peak == 0 && overview.buckets.size() == 2, "Silence retains the source duration");
  for (const auto &bucket : overview.buckets)
    require(bucket.minimum == 0 && bucket.maximum == 0, "Silence has no waveform activity");

  write_pcm_wav(file, 48000, 2, 24, 400);
  stems = information(prepare_stems(temp.path));
  overview = generate_waveform(stems);
  require(overview.peak == 0.5, "Preserve stereo peak without cancelling channels");
  for (const auto &bucket : overview.buckets)
    require(bucket.minimum == -0.5 && bucket.maximum == 0.25, "Record both stereo extents");

  const auto second = temp.path / "second.wav";
  write_samples(file, std::vector<std::int16_t>(256, 24576));
  write_samples(second, std::vector<std::int16_t>(512, 24576));
  stems = information(prepare_stems(temp.path));
  overview = generate_waveform(stems);
  require(overview.total_frames == 512 && overview.sample_rate == 48000, "Use the longest source timeline");
  require(overview.buckets[0].maximum == 1.5 && overview.peak == 1.5, "Sum stems without clipping");
  require(overview.buckets[1].maximum == 0.75, "Short sources contribute silence after ending");
  write_samples(file, std::vector<std::int16_t>(512, -24576));
  stems = information(prepare_stems(temp.path));
  overview = generate_waveform(stems);
  require(overview.peak == 0, "Opposing stems cancel before waveform reduction");
}

void buckets() {
  TempFolder temp;
  const auto file = temp.path / "source.wav";
  write_samples(file, std::vector<std::int16_t>{16384});
  auto overview = generate_waveform(information(prepare_stems(temp.path)));
  require(overview.total_frames == 1 && overview.buckets.size() == 1 && overview.peak == 0.5,
          "A one-frame source retains its exact frame count");

  std::vector<std::int16_t> samples(9001, 0);
  samples[0] = 8192;
  samples[4095] = -16384;
  samples[4096] = 24576;
  samples.back() = -24576;
  write_samples(file, samples);
  const auto stems = information(prepare_stems(temp.path));
  overview = generate_waveform(stems);
  require(overview.total_frames == 9001 && overview.frames_per_bucket == 256,
          "Retain exact length across decoder blocks");
  require(overview.buckets.size() == 36, "Keep the partial final bucket");
  require(overview.buckets[0].maximum == 0.25, "Include frame zero");
  require(overview.buckets[15].minimum == -0.5 && overview.buckets[16].maximum == 0.75,
          "Place boundary transients in their correct buckets");
  require(overview.buckets.back().minimum == -0.75, "Include the final source frame");
  const auto reduced = generate_waveform(stems, 3);
  require(reduced.frames_per_bucket == 3001 && reduced.buckets.size() == 3,
          "Respect the requested bucket bound with whole-frame boundaries");
  require(reduced.buckets[1].minimum == -0.5 && reduced.buckets[1].maximum == 0.75,
          "Reduce a whole interval rather than sampling a few frames");
  const auto single = generate_waveform(stems, 1);
  require(single.buckets.size() == 1 && single.buckets[0].minimum == -0.75 &&
          single.buckets[0].maximum == 0.75, "One bucket covers the full source");
}

void independent() {
  TempFolder temp;
  std::vector<std::int16_t> samples(9001);
  for (std::size_t i = 0; i < samples.size(); ++i) samples[i] = static_cast<std::int16_t>(i);
  const auto file = temp.path / "source.wav";
  write_samples(file, samples);
  auto song = prepare_stems(temp.path);
  const auto stems = information(song);
  std::array<float, 254> buffer{};
  require(song.stems.front().read(buffer) == 127, "Advance the existing reader");
  const auto first = generate_waveform(stems);
  require(song.stems.front().read(buffer) == 127 && buffer.front() == 127.0F / 32768,
          "Waveform generation does not move an existing reader");
  const auto second = generate_waveform(stems);
  require(first.peak == second.peak && first.buckets.size() == second.buckets.size(),
          "Repeated scans use the same source data");
  for (std::size_t i = 0; i < first.buckets.size(); ++i)
    require(first.buckets[i].minimum == second.buckets[i].minimum &&
            first.buckets[i].maximum == second.buckets[i].maximum, "Repeated scans are identical");
}

void validation() {
  TempFolder temp;
  const auto file = temp.path / "source.wav";
  write_pcm_wav(file, 48000, 1, 16, 512);
  auto stems = information(prepare_stems(temp.path));
  rejects([] { (void)generate_waveform({}); }, "between 1 and 256 stems");
  rejects([&] { (void)generate_waveform(std::vector<StemInfo>(257, stems[0])); }, "between 1 and 256 stems");
  rejects([&] { (void)generate_waveform(stems, 0); }, "buckets");
  rejects([&] { (void)generate_waveform(stems, maximum_waveform_buckets + 1); }, "buckets");
  auto wrong = stems;
  --wrong[0].frames;
  rejects([&] { (void)generate_waveform(wrong); }, "attributes have changed");
  const auto other = temp.path / "other.wav";
  write_pcm_wav(other, 44100, 1, 16, 512);
  stems.push_back(StemReader::open(other).info());
  rejects([&] { (void)generate_waveform(stems); }, "sample rate");
  fs::remove(file);
  rejects([&] { (void)generate_waveform(wrong); }, "Could not inspect waveform source");
}

void cancellation() {
  std::stop_source cancellation;
  cancellation.request_stop();
  rejects([&] { (void)generate_waveform({}, maximum_waveform_buckets, cancellation.get_token()); },
          "cancelled");
}

void sources() {
  TempFolder temp;
  const auto file = temp.path / "source.wav";
  write_pcm_wav(file, 48000, 1, 16, 512);
  const detail::WaveformSourceVersion original(file);
  original.verify_unchanged();
  const auto modified = fs::last_write_time(file);
  const auto replacement = temp.path / "replacement.wav";
  write_pcm_wav(replacement, 48000, 1, 16, 512);
  fs::last_write_time(replacement, modified);
  fs::rename(replacement, file);
  rejects([&] { original.verify_unchanged(); }, "changed during waveform");
  const detail::WaveformSourceVersion replaced(file);
  fs::resize_file(file, 48);
  rejects([&] { replaced.verify_unchanged(); }, "changed during waveform");
  const detail::WaveformSourceVersion truncated(file);
  fs::remove(file);
  rejects([&] { truncated.verify_unchanged(); }, "changed during waveform");
  rejects([&] { (void)detail::WaveformSourceVersion(temp.path); }, "regular file");
}

void compressed(const fs::path &path) {
  auto reader = StemReader::open(path);
  const std::array stems{reader.info()};
  const auto overview = generate_waveform(stems);
  require(overview.total_frames == reader.info().frames && overview.sample_rate == reader.info().sample_rate,
          "Retain compressed source timeline");
  std::vector<WaveformBucket> expected(overview.buckets.size());
  std::array<float, 254> samples{};
  std::int64_t first = 0;
  while (first < overview.total_frames) {
    const auto count = static_cast<std::size_t>(std::min<std::int64_t>(127, overview.total_frames - first));
    require(reader.read(std::span(samples).first(count * 2)) == count, "Read complete compressed audio");
    for (std::size_t frame = 0; frame < count; ++frame) {
      auto &bucket = expected[static_cast<std::size_t>((first + static_cast<std::int64_t>(frame)) / overview.frames_per_bucket)];
      const double left = samples[frame * 2];
      const double right = samples[frame * 2 + 1];
      bucket.minimum = std::min({bucket.minimum, left, right});
      bucket.maximum = std::max({bucket.maximum, left, right});
    }
    first += static_cast<std::int64_t>(count);
  }
  double difference = 0;
  for (std::size_t i = 0; i < expected.size(); ++i)
    difference = std::max({difference, std::abs(expected[i].minimum - overview.buckets[i].minimum),
                            std::abs(expected[i].maximum - overview.buckets[i].maximum)});
  // Independent AAC decoders can differ slightly in floating-point output.
  require(difference < 1e-6, "Compressed waveform matches decoded source samples across different read sizes");
  require(overview.peak > 0.2 && overview.peak < 0.4, "Measure the generated compressed fixture");

  TempFolder temp;
  const auto wav = temp.path / "source.wav";
  write_pcm_wav(wav, static_cast<std::uint32_t>(reader.info().sample_rate), 1, 16, 512);
  const std::array mixed{reader.info(), StemReader::open(wav).info()};
  rejects([&] { (void)generate_waveform(mixed); }, "audio format");
}
}

int main(int argc, char **argv) {
  try {
    if (argc < 2) throw std::runtime_error("Choose a waveform test case");
    const std::string name = argv[1];
    if (name == "levels") levels();
    else if (name == "buckets") buckets();
    else if (name == "independent") independent();
    else if (name == "validation") validation();
    else if (name == "cancellation") cancellation();
    else if (name == "sources") sources();
    else if (name == "compressed" && argc == 3) compressed(argv[2]);
    else throw std::runtime_error("Unknown waveform test case");
    return 0;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
