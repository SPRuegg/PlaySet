#pragma once

#include "song_backend.h"
#include "audio/loading/stem_loader.hpp"

#include <condition_variable>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <stop_token>
#include <thread>
#include <vector>

namespace playset::native {

struct WaveformSource {
  std::uint64_t entry_id;
  std::vector<StemInfo> stems;
};

struct CachedWaveform;

class WaveformWorker {
public:
  WaveformWorker();
  ~WaveformWorker();
  void set_source(std::shared_ptr<const WaveformSource> source);
  std::uint64_t submit(std::uint64_t entry_id, PSWaveformCompletion completion, void *context);
  void cancel(std::uint64_t request_id);
  void remove_entry(std::uint64_t entry_id);

private:
  struct Request {
    std::uint64_t entry_id;
    std::shared_ptr<const WaveformSource> source;
    std::stop_token cancellation;
    PSWaveformCompletion completion;
    void *context;
  };
  void run();
  void generate(const Request &request);
  std::shared_ptr<const CachedWaveform> find_cached(const Request &request);
  std::shared_ptr<const CachedWaveform> prepare(const Request &request, bool &from_cache);

  std::mutex mutex_;
  std::condition_variable ready_;
  bool closing_ = false;
  bool busy_ = false;
  std::uint64_t current_id_ = 0;
  std::stop_source cancellation_;
  std::shared_ptr<const WaveformSource> source_;
  std::optional<Request> pending_;
  std::map<std::uint64_t, std::shared_ptr<const CachedWaveform>> cached_;
  std::thread worker_;
};

} // namespace playset::native
