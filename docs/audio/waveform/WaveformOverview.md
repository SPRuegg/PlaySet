# WaveformOverview

`WaveformOverview` gives you a compact picture of source audio across a song's duration. You can use it to draw a waveform without keeping the whole song's decoded samples in memory.

## Definition

Declared in `src/audio/waveform/waveform_overview.hpp`:

```cpp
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

[[nodiscard]] WaveformOverview generate_waveform(
    std::span<const StemInfo> stems,
    std::size_t bucket_limit = maximum_waveform_buckets,
    std::stop_token cancellation = {});
```

Link your target to `PlaySet::Audio`. Pass the source information from the loaded song's readers or transport, keeping that information alive and unchanged until the call returns.

| Field | What it tells you |
| --- | --- |
| `sample_rate` | How many source frames make up one second. |
| `total_frames` | The longest stem's frame count, which defines the overview's duration. |
| `frames_per_bucket` | How many consecutive source frames each bucket covers, except for a shorter final bucket. |
| `buckets` | The waveform's negative and positive extents in playback order. |
| `peak` | The largest absolute sample value after the source stems have been combined. Silence has a peak of zero. |

## Preparing an overview

```cpp
std::vector<playset::StemInfo> sources;
for (const auto &reader : song.stems)
  sources.push_back(reader.info());

const auto waveform = playset::generate_waveform(sources);
```

The function opens its own [StemReader](../loading/StemReader.md) for every source. It accepts PCM WAV or AAC/ALAC M4A collections, with between 1 and 256 stems sharing their format and sample rate. Mono sources become stereo in the same way as playback.

Your existing readers keep their positions. Preparing the overview does not start, pause, seek, or otherwise change playback.

This call reads the complete source audio and can take time, especially for a large collection. Run it on a background thread, separate from both audio rendering and the thread handling playback commands. The function itself does not create a worker or publish updates to an interface.

## What the waveform measures

For each source frame, the function adds the stems' left samples together and does the same for their right samples. A shorter stem contributes silence after it ends. All supplied stems participate, including reference tracks; nothing is filtered by filename.

The calculation uses original volume throughout. Track volume, mute, solo, master settings, and smoothing do not affect the result. Samples are not clipped, so several stems can produce values above `1` or below `-1`. Opposing samples from different stems can cancel before the waveform is reduced.

Left and right remain separate when those extents are measured. A positive left sample and an equally negative right sample both remain visible rather than cancelling each other. Each bucket also includes the zero baseline, so its minimum is never positive and its maximum is never negative.

You get the original values and the overall peak. The function does not normalize them. If you use the peak to scale a drawing, handle a peak of zero as silence rather than dividing by it.

## Mapping buckets to time

Every bucket covers consecutive frames, with at least 256 frames per full bucket. For longer songs, that range grows so the result stays within your requested bucket limit. The default and maximum limit is 65,536; you can request any limit from 1 through that value.

Bucket `i` begins at:

```text
start in seconds = i × frames_per_bucket ÷ sample_rate
```

Its end is the next bucket's start or the song's end, whichever comes first. The final bucket includes the remaining source frames, even when it is shorter. For a one-frame recording, you still get one bucket and an exact `total_frames` value of `1`.

Every decoded frame contributes. Reducing the bucket count combines larger intervals; it does not skip through the recording and miss brief transients. You can combine adjacent buckets again when drawing at a smaller width.

## Memory and cancellation

The function reads at most 4,096 stereo frames per stem at a time. It reuses its working buffers and retains only the finished buckets, source information, and independent decoders. Memory use grows with the number of stems and buckets, rather than the recording's duration.

If a request is no longer needed, pass a stop token and request cancellation from its owner:

```cpp
std::stop_source request;
// Run on a background thread:
const auto waveform = playset::generate_waveform(
    sources, playset::maximum_waveform_buckets, request.get_token());
```

Calling `request.request_stop()` from another thread asks the calculation to stop. Cancellation is checked before opening each source, before reading each stem's next block, and before returning the completed scan. An individual file or decoder operation must return before cancellation can be noticed.

## Failures and source changes

The call throws if a source cannot be opened or decoded, ends before its reported frame count, or no longer matches the supplied format, sample rate, channel count, and frame count. Empty collections, mixed formats or sample rates, and unsupported bucket limits are rejected too.

File identity, size, and modification and change timestamps are checked across the scan. A detected replacement, removal, or edit causes the call to fail rather than return an overview assembled from changing sources. These checks are not content fingerprints and do not prove that a file is unchanged since an earlier song load.

Cancellation also throws. In every failure case, no partial overview is returned. Your caller decides how to report a failure or discard a cancelled request. Source files and existing playback remain untouched.
