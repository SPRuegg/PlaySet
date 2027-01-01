#include "waveform_worker.hpp"

#include "audio/waveform/waveform_overview.hpp"

#include <exception>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>

namespace playset::native {

WaveformWorker::WaveformWorker() : worker_([this] { run(); }) {}

WaveformWorker::~WaveformWorker() {
  {
    std::lock_guard lock(mutex_);
    closing_ = true;
    cancellation_.request_stop();
  }
  ready_.notify_one();
  worker_.join();
}

void WaveformWorker::set_source(std::shared_ptr<const WaveformSource> source) {
  std::lock_guard lock(mutex_);
  if ((!source_ && !source) ||
      (source_ && source && source_->entry_id == source->entry_id)) return;
  source_ = std::move(source);
  if (busy_) cancellation_.request_stop();
}

std::uint64_t WaveformWorker::submit(std::uint64_t entry_id,
                                    PSWaveformCompletion completion, void *context) {
  std::lock_guard lock(mutex_);
  if (closing_ || busy_ || !completion || entry_id == 0 ||
      current_id_ == std::numeric_limits<std::uint64_t>::max()) return 0;
  cancellation_ = std::stop_source{};
  const auto id = ++current_id_;
  pending_ = Request{entry_id, source_, cancellation_.get_token(), completion, context};
  busy_ = true;
  ready_.notify_one();
  return id;
}

void WaveformWorker::cancel(std::uint64_t request_id) {
  std::lock_guard lock(mutex_);
  if (busy_ && request_id == current_id_) cancellation_.request_stop();
}

void WaveformWorker::run() {
  while (true) {
    std::optional<Request> request;
    {
      std::unique_lock lock(mutex_);
      ready_.wait(lock, [this] { return closing_ || pending_.has_value(); });
      if (!pending_) return;
      request = std::move(pending_);
      pending_.reset();
    }
    generate(*request);
  }
}

void WaveformWorker::generate(const Request &request) {
  PSWaveformResult result{};
  result.status = PSWaveformStatusFailed;
  result.entry_id = request.entry_id;
  result.error = "Unable to prepare the song waveform.";
  std::string error;
  std::vector<PSWaveformBucket> buckets;
  try {
    if (!request.source || request.source->entry_id != request.entry_id)
      throw std::runtime_error("The requested song is no longer active.");
    const auto waveform = generate_waveform(request.source->stems, maximum_waveform_buckets,
                                             request.cancellation);
    buckets.reserve(waveform.buckets.size());
    for (const auto &bucket : waveform.buckets)
      buckets.push_back({bucket.minimum, bucket.maximum});
    result.status = PSWaveformStatusReady;
    result.sample_rate = waveform.sample_rate;
    result.total_frames = waveform.total_frames;
    result.frames_per_bucket = waveform.frames_per_bucket;
    result.buckets = buckets.data();
    result.bucket_count = buckets.size();
    result.peak = waveform.peak;
    result.error = nullptr;
  } catch (const std::exception &failure) {
    try { error = failure.what(); result.error = error.c_str(); } catch (...) {}
  } catch (...) {}
  {
    std::lock_guard lock(mutex_);
    if (request.cancellation.stop_requested()) {
      result = {};
      result.status = PSWaveformStatusCancelled;
      result.entry_id = request.entry_id;
    }
    busy_ = false;
  }
  request.completion(request.context, &result);
}

} // namespace playset::native
