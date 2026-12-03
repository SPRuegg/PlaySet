#include "playback/buffering/stem_block.hpp"
#include "playback/metering/signal_accumulator.hpp"
#include "playback/metering/signal_publisher.hpp"
#include "playback/metering/signal_meter.hpp"
#include "playback/buffering/stem_block_queue.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdlib>
#include <iostream>
#include <new>
#include <stdexcept>
#include <string_view>
#include <thread>

namespace {
thread_local bool count_allocations = false;
thread_local std::size_t allocation_count = 0;

void *allocate(std::size_t size, std::size_t alignment = 0) {
  if (count_allocations) ++allocation_count;
  void *memory = nullptr;
  if (alignment == 0) memory = std::malloc(std::max(size, std::size_t{1}));
  else if (posix_memalign(&memory, alignment, std::max(size, std::size_t{1})) != 0) memory = nullptr;
  if (!memory) throw std::bad_alloc();
  return memory;
}
}

void *operator new(std::size_t size) { return allocate(size); }
void *operator new[](std::size_t size) { return allocate(size); }
void *operator new(std::size_t size, std::align_val_t alignment) {
  return allocate(size, static_cast<std::size_t>(alignment));
}
void *operator new[](std::size_t size, std::align_val_t alignment) {
  return allocate(size, static_cast<std::size_t>(alignment));
}
void operator delete(void *memory) noexcept { std::free(memory); }
void operator delete[](void *memory) noexcept { std::free(memory); }
void operator delete(void *memory, std::size_t) noexcept { std::free(memory); }
void operator delete[](void *memory, std::size_t) noexcept { std::free(memory); }
void operator delete(void *memory, std::align_val_t) noexcept { std::free(memory); }
void operator delete[](void *memory, std::align_val_t) noexcept { std::free(memory); }
void operator delete(void *memory, std::size_t, std::align_val_t) noexcept { std::free(memory); }
void operator delete[](void *memory, std::size_t, std::align_val_t) noexcept { std::free(memory); }

namespace {
using namespace playset;

void require(bool condition, const char *message) {
  if (!condition) throw std::runtime_error(message);
}

SignalSnapshot sample(std::uint64_t sequence, std::size_t tracks) {
  SignalSnapshot value;
  value.readings.track_count = tracks;
  value.readings.frames = sequence;
  value.readings.clipped_samples = sequence % 3;
  value.generation = sequence / 100;
  value.first_frame = static_cast<std::int64_t>(sequence * 512);
  value.end_frame = value.first_frame + static_cast<std::int64_t>(sequence);
  for (std::size_t channel = 0; channel < 2; ++channel) {
    const auto output = static_cast<double>(sequence + 10000 + channel);
    value.readings.output[channel] = {output, output / 2};
    for (std::size_t track = 0; track < tracks; ++track) {
      const auto peak = static_cast<double>(sequence + track * 10 + channel);
      value.readings.tracks[track].pre_fader[channel] = {peak, peak / 2};
      value.readings.tracks[track].post_fader[channel] = {peak / 4, peak / 8};
    }
  }
  return value;
}

bool equal(const SignalLevel &a, const SignalLevel &b) {
  return a.peak == b.peak && a.rms == b.rms;
}

bool consistent(const SignalSnapshot &actual, std::size_t tracks) {
  const auto expected = sample(actual.readings.frames, tracks);
  if (actual.readings.track_count != tracks || actual.generation != expected.generation ||
      actual.first_frame != expected.first_frame || actual.end_frame != expected.end_frame ||
      actual.readings.clipped_samples != expected.readings.clipped_samples) return false;
  for (std::size_t channel = 0; channel < 2; ++channel) {
    if (!equal(actual.readings.output[channel], expected.readings.output[channel])) return false;
    for (std::size_t track = 0; track < tracks; ++track)
      if (!equal(actual.readings.tracks[track].pre_fader[channel], expected.readings.tracks[track].pre_fader[channel]) ||
          !equal(actual.readings.tracks[track].post_fader[channel], expected.readings.tracks[track].post_fader[channel]))
        return false;
  }
  return true;
}

void snapshots() {
  SignalPublisher publisher(2);
  auto destination = sample(77, 2);
  require(!publisher.try_read(destination) && destination.readings.frames == 77 && consistent(destination, 2),
          "An empty publisher changed the reader's destination");
  publisher.publish(sample(3, 2));
  require(publisher.try_read(destination) && destination.readings.frames == 3 && consistent(destination, 2),
          "Publication lost levels, clipping, generation, or frame range");
  require(publisher.try_read(destination) && destination.readings.frames == 3,
          "Reading consumed or cleared a snapshot");
  for (std::uint64_t sequence = 4; sequence <= 1000; ++sequence)
    publisher.publish(sample(sequence, 2));
  require(publisher.try_read(destination) && destination.readings.frames == 1000 && consistent(destination, 2),
          "A slow or absent reader prevented publication of the latest snapshot");

  SignalSnapshot silence;
  silence.readings.track_count = 2;
  silence.generation = 12;
  silence.first_frame = silence.end_frame = 9000;
  publisher.publish(silence);
  require(publisher.try_read(destination) && destination.readings.frames == 0 &&
              destination.readings.output[0].peak == 0 && destination.readings.tracks[0].pre_fader[1].rms == 0 &&
              destination.readings.clipped_samples == 0 && destination.generation == 12 && destination.end_frame == 9000,
          "A silent snapshot retained levels or metadata from earlier audio");
  for (const auto tracks : {std::size_t{0}, maximum_tracks + 1}) {
    bool rejected = false;
    try { SignalPublisher invalid(tracks); }
    catch (const std::invalid_argument &) { rejected = true; }
    require(rejected, "Unsupported publisher track count was accepted");
  }
}

void concurrent(std::size_t tracks) {
  SignalPublisher publisher(tracks);
  std::atomic<bool> started{false}, done{false}, coherent{true};
  std::array<std::jthread, 2> readers;
  for (auto &reader : readers) reader = std::jthread([&] {
    while (!started.load()) std::this_thread::yield();
    SignalSnapshot destination = sample(7, tracks);
    std::uint64_t previous = 0;
    while (!done.load()) {
      const auto before = destination.readings.frames;
      if (publisher.try_read(destination)) {
        if (!consistent(destination, tracks) || destination.readings.frames < previous) coherent.store(false);
        previous = destination.readings.frames;
      } else if (destination.readings.frames != before || !consistent(destination, tracks)) coherent.store(false);
    }
  });
  started.store(true);
  constexpr std::uint64_t publications = 5000;
  for (std::uint64_t sequence = 1; sequence <= publications; ++sequence) {
    publisher.publish(sample(sequence, tracks));
    if (sequence % 100 == 0) std::this_thread::yield();
  }
  done.store(true);
  for (auto &reader : readers) reader.join();
  SignalSnapshot final;
  require(coherent.load() && publisher.try_read(final) && final.readings.frames == publications &&
              consistent(final, tracks),
          "Concurrent readers observed torn, regressing, or incomplete meter readings");
}

void allocations() {
  count_allocations = true;
  void *probe = ::operator new(1);
  ::operator delete(probe);
  count_allocations = false;
  require(allocation_count == 1, "Allocation counter did not observe an allocation");

  StemBlock block(maximum_tracks);
  block.frames = playback_block_frames;
  for (std::size_t track = 0; track < block.track_count(); ++track)
    std::fill(block.track(track).begin(), block.track(track).end(), 0.25F);
  MixerControls controls(maximum_tracks);
  VolumeSmoother smoother(controls, 44100);
  SignalAccumulator accumulator(maximum_tracks);
  SignalPublisher publisher(maximum_tracks);
  SignalMeter integrated(maximum_tracks, 8000);
  StemBlockQueue queue(maximum_tracks);
  SignalSnapshot publication, received;
  std::array<float, playback_block_frames * output_channels> output{};
  bool readable = true;
  allocation_count = 0;
  count_allocations = true;
  for (unsigned window = 0; window < 16; ++window) {
    smoother.begin_render();
    (void)mix_stem_block(block, 0, output, &smoother, &accumulator);
    accumulator.read(publication.readings);
    publication.generation = window;
    publication.first_frame = window * playback_block_frames;
    publication.end_frame = publication.first_frame + playback_block_frames;
    publisher.publish(publication);
    readable = publisher.try_read(received) && readable;
    accumulator.reset();
    auto *queued = queue.begin_write();
    if (!queued) { readable = false; break; }
    queued->frames = block.frames;
    for (std::size_t track = 0; track < maximum_tracks; ++track)
      std::copy(block.track(track).begin(), block.track(track).end(), queued->track(track).begin());
    queue.commit_write();
    readable = queue.render(output, &smoother, false, &integrated).frames == block.frames && readable;
    integrated.flush();
    integrated.silence();
    integrated.reset(0, window + 1);
  }
  count_allocations = false;
  require(allocation_count == 0 && readable && received.generation == 15 && received.readings.frames == block.frames,
          "Rendering, measuring, publishing, reading, or resetting allocated memory or lost a snapshot");
}
}

int main(int argc, char *argv[]) {
  try {
    if (argc != 2) throw std::runtime_error("Supply a signal publisher test case");
    const std::string_view test(argv[1]);
    if (test == "snapshots") snapshots();
    else if (test == "concurrent") concurrent(3);
    else if (test == "maximum") concurrent(maximum_tracks);
    else if (test == "allocations") allocations();
    else throw std::runtime_error("Unknown signal publisher test case");
  } catch (const std::exception &error) {
    count_allocations = false;
    std::cerr << error.what() << '\n';
    return 1;
  }
}
