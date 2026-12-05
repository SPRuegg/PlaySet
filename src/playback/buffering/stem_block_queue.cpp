#include "stem_block_queue.hpp"

#include "playback/metering/signal_meter.hpp"

#include <algorithm>
#include <cassert>

namespace playset {

static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
static_assert(playback_prefill_blocks <= StemBlockQueue::capacity);

StemBlockQueue::StemBlockQueue(std::size_t track_count) {
  blocks_.reserve(capacity);
  for (std::size_t index = 0; index < capacity; ++index)
    blocks_.emplace_back(track_count);
}

StemBlock *StemBlockQueue::begin_write() noexcept {
  const auto write = write_index_.load(std::memory_order_relaxed);
  if (write - read_index_.load(std::memory_order_acquire) == capacity)
    return nullptr;
  return &blocks_[write % capacity];
}

void StemBlockQueue::commit_write() noexcept {
  const auto write = write_index_.load(std::memory_order_relaxed);
  assert(blocks_[write % capacity].frames > 0);
  assert(blocks_[write % capacity].frames <= playback_block_frames);
  write_index_.store(write + 1, std::memory_order_release);
}

void StemBlockQueue::reset() noexcept {
  read_index_.store(0, std::memory_order_relaxed);
  write_index_.store(0, std::memory_order_relaxed);
  read_offset_ = 0;
}

RenderResult StemBlockQueue::render(std::span<float> output, VolumeSmoother *volume,
                                    bool producer_finished, SignalMeter *signals) noexcept {
  assert(output.size() % output_channels == 0);
  std::fill(output.begin(), output.end(), 0.0F);
  RenderResult result;
  auto read = read_index_.load(std::memory_order_relaxed);
  const auto requested = output.size() / output_channels;
  assert(requested <= maximum_render_frames);
  const auto write = write_index_.load(std::memory_order_acquire);
  if (!producer_finished) {
    std::size_t available = 0;
    for (auto index = read; index != write && available < requested; ++index)
      available += blocks_[index % capacity].frames - (index == read ? read_offset_ : 0);
    if (available < requested) {
      if (signals && requested != 0) signals->silence();
      return result;
    }
  }
  while (result.frames < requested && read != write) {
    const auto &block = blocks_[read % capacity];
    const auto count =
        std::min(requested - result.frames, block.frames - read_offset_);
    const auto portion = output.subspan(result.frames * output_channels, count * output_channels);
    result.clipped_samples += signals ? signals->mix(block, read_offset_, portion, volume)
                                     : mix_stem_block(block, read_offset_, portion, volume);
    read_offset_ += count;
    result.frames += count;
    if (read_offset_ == block.frames) {
      read_offset_ = 0;
      read_index_.store(++read, std::memory_order_release);
    }
  }
  return result;
}

std::size_t StemBlockQueue::ready_blocks() const noexcept {
  // Consumer, control thread before output starts, or producer of an inactive bank.
  const auto read = read_index_.load(std::memory_order_relaxed);
  return static_cast<std::size_t>(write_index_.load(std::memory_order_acquire) -
                                  read);
}

} // namespace playset
