# SignalPublisher

`SignalPublisher` lets one rendering thread share its latest complete meter snapshot without waiting for readers. A slow reader does not build up a queue or hold up playback; newer publications replace older ones.

## Definition

Declared in `src/playback/metering/signal_publisher.hpp`:

```cpp
class SignalPublisher {
public:
  explicit SignalPublisher(std::size_t track_count);
  [[nodiscard]] std::size_t track_count() const noexcept;
  void publish(const SignalSnapshot &snapshot) noexcept;
  [[nodiscard]] bool try_read(SignalSnapshot &snapshot) const noexcept;
};
```

Link your target to `PlaySet::Playback`. The implementation lives in `src/playback/metering/signal_publisher.cpp`.

## Publishing readings

Create the publisher before rendering starts, with the number of tracks you will measure. The constructor accepts 1 through 256 tracks and throws `std::invalid_argument` otherwise. The count stays fixed for its lifetime.

On your rendering thread, fill a [SignalSnapshot](SignalSnapshot.md) and publish it:

```cpp
signals.read(snapshot.readings);
snapshot.generation = generation;
snapshot.first_frame = first_frame;
snapshot.end_frame = end_frame;
publisher.publish(snapshot);
signals.reset();
```

Here, `signals` is the rendering thread's [SignalAccumulator](SignalAccumulator.md). You supply the generation and frame range for the samples you measured. A snapshot's track count must match the publisher; `publish()` checks that precondition with an assertion. Keep the supplied snapshot unchanged until the call returns.

Publishing copies the active track readings, output readings, clipping count, and timing fields into fixed storage. It does not retain a reference to your snapshot, so you can reuse that object immediately afterward.

Only one thread may publish to a given publisher. You can publish even if nobody has ever read from it, and readers do not acknowledge or release publications.

## Reading a snapshot

On a control thread or another reader thread:

```cpp
if (publisher.try_read(latest)) {
  // latest now holds a complete snapshot you own.
}
```

`try_read()` makes one attempt. It returns `true` after copying one complete publication. It returns `false` if nothing has been published, if a publication is in progress, or if the contents change during the copy. On failure, your destination stays unchanged.

You can keep your previous result and try again at the next refresh. Do not assume a successful read is new: reading does not consume the snapshot, and repeated reads can return the same publication. Use the generation and frame range when deciding whether readings belong to your current playback state.

Several reader threads can use the same publisher, provided each has its own destination object. Keep the publisher alive until its writer and readers have stopped using it.

This component keeps the latest snapshot rather than a history. If several windows are published between refreshes, an older window's brief peak or clipping can be missed. The clipping field belongs to that measured window; use playback's separate cumulative clipping counter when you need a running total.

## Keeping playback independent

Each shared value is stored in a lock-free atomic. A revision marks the beginning and end of a publication. The reader checks that revision before and after copying the fields, so it can reject a mixture of different publications. The revision and field operations use sequentially consistent ordering together; making only the revision atomic would not make simultaneous ordinary field reads safe.

The rendering thread does not lock, allocate memory, retry for a reader, or wait for one to finish. Readers also use fixed storage and do not wait or retry inside `try_read()`. The build checks that the required atomic types are always lock-free on the target platform.

This publisher handles the transfer of readings between threads. [SignalMeter](SignalMeter.md) uses it to publish timed windows during normal playback; the publisher itself does not schedule measurements or decide when playback is silent.

## Tests

`test/signal_publisher_test.cpp` checks complete readings, preserved generation and frame ranges, repeated reads, silent publications, invalid track counts, and publication without a reader. Concurrent tests use two readers with both small and 256-track snapshots, checking that successful reads stay coherent and failed attempts leave their destinations unchanged.

An allocation test counts C++ allocations while mixing, measuring, publishing, reading, and resetting 256 tracks. These operations must complete without allocating after setup. All tests run without an audio device.
