#include "waveform_worker.hpp"

#include "audio/waveform/waveform_overview.hpp"
#include "audio/waveform/macos/waveform_source_version.hpp"

#include <algorithm>
#include <exception>
#include <limits>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>

namespace playset::native {
namespace {
bool same_sources(std::span<const StemInfo> a, std::span<const StemInfo> b) {
  return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](const auto &left, const auto &right) {
    return left.path == right.path && left.format == right.format && left.sample_rate == right.sample_rate &&
        left.channels == right.channels && left.frames == right.frames;
  });
}

void check_cancelled(std::stop_token cancellation) {
  if (cancellation.stop_requested()) throw std::runtime_error("Waveform preparation was cancelled.");
}
}

struct CachedWaveform {
  std::vector<StemInfo> stems;
  std::vector<detail::WaveformSourceVersion> versions;
  PSWaveformResult summary{};
  std::vector<PSWaveformBucket> buckets;

  PSWaveformResult view(std::uint64_t entry_id, bool from_cache) const noexcept {
    auto result = summary;
    result.entry_id = entry_id;
    result.buckets = buckets.data();
    result.bucket_count = buckets.size();
    result.from_cache = from_cache;
    return result;
  }
};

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

void WaveformWorker::remove_entry(std::uint64_t entry_id) {
  std::lock_guard lock(mutex_);
  cached_.erase(entry_id);
}

std::shared_ptr<const CachedWaveform> WaveformWorker::find_cached(const Request &request) {
  while (true) {
    check_cancelled(request.cancellation);
    std::shared_ptr<const CachedWaveform> candidate;
    {
      std::lock_guard lock(mutex_);
      const auto selected = cached_.find(request.entry_id);
      if (selected != cached_.end() && same_sources(selected->second->stems, request.source->stems)) {
        candidate = selected->second;
      } else {
        const auto shared = std::find_if(cached_.begin(), cached_.end(), [&](const auto &entry) {
          return same_sources(entry.second->stems, request.source->stems);
        });
        if (shared != cached_.end()) candidate = shared->second;
      }
    }
    if (!candidate) return {};
    bool unchanged = true;
    try {
      for (const auto &version : candidate->versions) version.verify_unchanged();
    } catch (const std::runtime_error &) { unchanged = false; }
    if (unchanged) return candidate;
    std::lock_guard lock(mutex_);
    std::erase_if(cached_, [&](const auto &entry) { return entry.second == candidate; });
  }
}

std::shared_ptr<const CachedWaveform> WaveformWorker::prepare(const Request &request, bool &from_cache) {
  if (auto cached = find_cached(request)) {
    from_cache = true;
    return cached;
  }
  auto prepared = std::make_shared<CachedWaveform>();
  prepared->stems = request.source->stems;
  prepared->versions.reserve(prepared->stems.size());
  for (const auto &stem : prepared->stems) {
    check_cancelled(request.cancellation);
    prepared->versions.emplace_back(stem.path);
  }
  const auto waveform = generate_waveform(prepared->stems, maximum_waveform_buckets, request.cancellation);
  for (const auto &version : prepared->versions) version.verify_unchanged();
  prepared->summary.status = PSWaveformStatusReady;
  prepared->summary.sample_rate = waveform.sample_rate;
  prepared->summary.total_frames = waveform.total_frames;
  prepared->summary.frames_per_bucket = waveform.frames_per_bucket;
  prepared->summary.peak = waveform.peak;
  prepared->buckets.reserve(waveform.buckets.size());
  for (const auto &bucket : waveform.buckets)
    prepared->buckets.push_back({bucket.minimum, bucket.maximum});
  return prepared;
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
  std::shared_ptr<const CachedWaveform> waveform;
  try {
    if (!request.source || request.source->entry_id != request.entry_id)
      throw std::runtime_error("The requested song is no longer active.");
    bool from_cache = false;
    waveform = prepare(request, from_cache);
    {
      std::lock_guard lock(mutex_);
      check_cancelled(request.cancellation);
      cached_.insert_or_assign(request.entry_id, waveform);
    }
    result = waveform->view(request.entry_id, from_cache);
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
