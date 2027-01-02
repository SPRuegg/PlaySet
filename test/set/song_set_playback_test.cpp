#include "../fixture_support.hpp"
#include "set/song_set.hpp"
#include "songs/playback/song_configuration_capture.hpp"
#include "songs/playback/song_configuration_playback.hpp"

#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {
using namespace playset;
using namespace playset::test;

const SongConfiguration &saved_song(const SetEntry &entry) {
  return std::get<SongConfiguration>(entry.configuration);
}

void require(bool condition, const char *message) {
  if (!condition) throw std::runtime_error(message);
}

template <class Exception, class Action> void rejects(Action action) {
  try { action(); } catch (const Exception &) { return; }
  throw std::runtime_error("Invalid set playback operation was accepted");
}

struct OutputCounts {
  unsigned live = 0;
  unsigned maximum_live = 0;
  unsigned created = 0;
  unsigned destroyed = 0;
  unsigned calls = 0;
  bool fail = false;
};

struct SilentOutput final : PlaybackOutput {
  BufferedPlayback &playback;
  OutputCounts &counts;
  std::int64_t position = 0;
  explicit SilentOutput(BufferedPlayback &source, OutputCounts &owner) : playback(source), counts(owner) {
    ++counts.created;
    ++counts.live;
    counts.maximum_live = std::max(counts.maximum_live, counts.live);
  }
  ~SilentOutput() override { --counts.live; ++counts.destroyed; }
  void play() override { ++counts.calls; playback.settle_volumes(); }
  void pause() override { ++counts.calls; }
  void seek(std::int64_t frame) override {
    ++counts.calls;
    playback.prepare_seek(frame);
    const auto origin = playback.apply_pending_seek();
    require(origin.has_value(), "Seek was not ready");
    position = *origin;
    playback.acknowledge_seek();
  }
  std::int64_t position_frames() const override { ++counts.calls; return position; }
  bool finished() override { ++counts.calls; return playback.exhausted(); }
};

Transport::OutputFactory output_factory(OutputCounts &counts) {
  return [&counts](BufferedPlayback &playback, double) {
    if (counts.fail) throw std::runtime_error("Output initialization failed");
    return std::make_unique<SilentOutput>(playback, counts);
  };
}

struct Fixture {
  TempFolder folder;
  SongConfiguration song;
  Fixture() {
    write_pcm_wav(folder.path / "Bass.wav", 8000, 1, 16, 16000);
    write_pcm_wav(folder.path / "Piano.wav", 8000, 2, 16, 16000);
    OutputCounts counts;
    Transport transport(prepare_stems(folder.path), output_factory(counts));
    SongConfigurationCapture capture(transport, folder.path);
    song = capture.capture();
    std::reverse(song.tracks.begin(), song.tracks.end());
    song.tracks[0].volume = 0.4;
    song.tracks[0].muted = true;
    song.tracks[0].solo = true;
    song.tracks[1].volume = 0;
    song.tracks[1].solo = true;
    song.master = {0.6, true};
  }
};

void matches(Transport &transport, const SongConfiguration &song) {
  const auto tracks = transport.tracks();
  require(tracks.size() == song.tracks.size(), "Activation lost tracks");
  for (std::size_t i = 0; i < tracks.size(); ++i) {
    const auto &expected = song.tracks[i];
    require(tracks[i].name == expected.file.stem().string() && tracks[i].volume == expected.volume &&
                tracks[i].muted == expected.muted && tracks[i].solo == expected.solo,
            "Activation lost track order or mixer settings");
  }
  const auto state = transport.snapshot();
  require(state.master_volume == song.master.volume && state.master_muted == song.master.muted,
          "Activation lost master settings");
}

void stopped(SongSet &set, SetEntryId id) {
  require(set.active_entry() == id && set.transport(), "Activation did not select playback");
  const auto state = set.transport()->snapshot();
  require(state.status == TransportStatus::stopped && state.position_seconds == 0,
          "An activated song was not stopped at the beginning");
}

void edit(Transport &transport) {
  transport.set_track_volume(0, 0.25);
  transport.set_track_muted(0, false);
  transport.set_track_solo(0, false);
  transport.set_track_volume(1, 0.8);
  transport.set_track_muted(1, true);
  transport.set_master_volume(0.35);
  transport.set_master_muted(false);
}

SongConfiguration edited(SongConfiguration song) {
  song.tracks[0].volume = 0.25;
  song.tracks[0].muted = false;
  song.tracks[0].solo = false;
  song.tracks[1].volume = 0.8;
  song.tracks[1].muted = true;
  song.master = {0.35, false};
  return song;
}

void activation() {
  Fixture fixture;
  OutputCounts counts;
  SongSet set(output_factory(counts));
  require(!set.active_entry() && !set.transport(), "An empty set has active playback");
  const auto id = set.add(fixture.folder.path, fixture.song);
  require(!set.active_entry() && !set.transport() && counts.created == 0,
          "Adding an entry opened playback resources");
  set.activate(id);
  stopped(set, id);
  matches(*set.transport(), fixture.song);
  const SongSet &read_only = set;
  require(read_only.transport() == set.transport(), "Const access returned a different transport");
  rejects<std::invalid_argument>([] { SongSet invalid(Transport::OutputFactory{}); });
}

void add_and_activate() {
  Fixture fixture;
  fixture.song.name = "Repeated Song Ω";
  fixture.song.key = "F♯ minor";
  fixture.song.timing.sections = {{"verse-1", "Verse", 0, 1}, {"verse-2", "Verse", 1, 2}};
  OutputCounts counts;
  {
    SongSet set(output_factory(counts));
    const auto first = set.add_and_activate(fixture.folder.path, fixture.song);
    stopped(set, first);
    matches(*set.transport(), fixture.song);
    require(set.entries().size() == 1 && counts.created == 1 && counts.live == 1,
            "Adding the first active entry did not create exactly one transport");
    auto previous = first;
    for (int i = 0; i < 18; ++i) {
      set.transport()->play();
      set.transport()->seek(0.5);
      edit(*set.transport());
      const auto next = set.add_and_activate(fixture.folder.path, fixture.song);
      stopped(set, next);
      matches(*set.transport(), fixture.song);
      require(next != previous && set.entries().back().id == next &&
                  serialize_song_configuration(saved_song(set.entry(previous))) ==
                      serialize_song_configuration(edited(fixture.song)) &&
                  serialize_song_configuration(saved_song(set.entry(next))) ==
                      serialize_song_configuration(fixture.song),
              "Adding an active entry lost independent settings or metadata as storage grew");
      require(counts.live == 1 && counts.destroyed + 1 == counts.created,
              "Adding an active entry retained previous playback resources");
      previous = next;
    }
    set.activate(first);
    stopped(set, first);
    matches(*set.transport(), edited(fixture.song));
    require(set.entries().front().id == first && set.entries().size() == 19,
            "Adding active entries changed the existing song order");
  }
  require(counts.live == 0 && counts.created == counts.destroyed && counts.maximum_live == 2,
          "Transactional loading buffered extra songs or leaked playback resources");
}

void add_failures() {
  Fixture fixture;
  Fixture candidate;
  OutputCounts counts;
  bool replace_source = false;
  const auto factory = output_factory(counts);
  SongSet set([&](BufferedPlayback &playback, double rate) {
    auto device = factory(playback, rate);
    if (replace_source) {
      const auto replacement = candidate.folder.path / "replacement";
      write_pcm_wav(replacement, 8000, 1, 16, 8000);
      std::filesystem::rename(replacement, candidate.folder.path / "Bass.wav");
    }
    return device;
  });
  auto missing = candidate.song;
  missing.stem_folder /= "missing";
  rejects<SongSourceError>([&] { (void)set.add_and_activate(missing.stem_folder, missing); });
  counts.fail = true;
  rejects<std::runtime_error>([&] { (void)set.add_and_activate(candidate.folder.path, candidate.song); });
  counts.fail = false;
  require(set.entries().empty() && !set.active_entry() && !set.transport(),
          "A failed first load left an orphan entry or active playback");
  const auto first = set.add_and_activate(fixture.folder.path, fixture.song);
  const auto inactive = set.add(fixture.folder.path, fixture.song);
  edit(*set.transport());
  set.transport()->play();
  set.transport()->seek(0.5);
  auto *const current = set.transport();
  const auto stored = serialize_song_configuration(saved_song(set.entry(first)));
  const auto unchanged = [&] {
    require(set.transport() == current && set.active_entry() == first && counts.live == 1 &&
                set.entries().size() == 2 && set.entries()[0].id == first && set.entries()[1].id == inactive &&
                serialize_song_configuration(saved_song(set.entry(first))) == stored,
            "Failed loading changed the set, active identity, or stored settings");
    const auto state = current->snapshot();
    require(state.status == TransportStatus::playing && state.position_seconds == 0.5,
            "Failed loading changed current playback state or position");
    matches(*current, edited(fixture.song));
  };
  rejects<std::invalid_argument>([&] {
    (void)set.add_and_activate(std::filesystem::path("relative"), candidate.song);
  });
  unchanged();
  auto invalid = candidate.song;
  invalid.key = "";
  rejects<std::invalid_argument>([&] { (void)set.add_and_activate(candidate.folder.path, invalid); });
  unchanged();
  rejects<SongSourceError>([&] { (void)set.add_and_activate(missing.stem_folder, missing); });
  unchanged();
  invalid = candidate.song;
  invalid.fingerprint.digest[0] ^= 1;
  rejects<SongSourceError>([&] { (void)set.add_and_activate(candidate.folder.path, invalid); });
  unchanged();
  counts.fail = true;
  rejects<std::runtime_error>([&] { (void)set.add_and_activate(candidate.folder.path, candidate.song); });
  counts.fail = false;
  unchanged();
  replace_source = true;
  rejects<SongSourceError>([&] { (void)set.add_and_activate(candidate.folder.path, candidate.song); });
  replace_source = false;
  unchanged();
  const auto next = set.add_and_activate(fixture.folder.path, fixture.song);
  require(next == inactive + 1, "Failed loading consumed entry identities");
  stopped(set, next);
  require(serialize_song_configuration(saved_song(set.entry(first))) ==
              serialize_song_configuration(edited(fixture.song)),
          "Successful recovery did not retain outgoing mixer edits");
}

void audio_entries(const std::optional<std::filesystem::path> &compressed = std::nullopt) {
  TempFolder first_folder, second_folder;
  const auto filename = compressed ? "Stem.m4a" : "Stem.wav";
  const std::vector<std::filesystem::path> files{
      second_folder.path / filename, first_folder.path / filename};
  for (const auto &file : files) {
    if (compressed) std::filesystem::copy_file(*compressed, file);
    else write_pcm_wav(file, 8000, 1, 16, 16000);
  }
  OutputCounts counts;
  SongSet set(output_factory(counts));
  const auto first = set.add_and_activate(files, prepare_stems(files));
  stopped(set, first);
  auto *const original = set.transport();
  original->set_track_volume(0, 0.2);
  original->set_track_volume(1, 0.7);
  original->set_track_muted(1, true);
  const TrackId solos[]{0, 1};
  original->set_tracks_soli(solos, true);
  original->set_master_volume(0.4);
  original->set_master_muted(true);
  const auto position = original->snapshot().duration_seconds / 2;
  original->play();
  original->seek(position);
  const auto second = set.add_and_activate(files, prepare_stems(files));
  stopped(set, second);
  require(first != second && set.transport()->tracks()[0].volume == 1 &&
              !set.transport()->tracks()[1].muted && !set.transport()->snapshot().master_muted,
          "Repeated audio entries shared their live mixer settings");
  const auto &retained = std::get<SetAudioConfiguration>(set.entry(first).configuration);
  require(retained.tracks.size() == 2 && retained.tracks[0].source.path == std::filesystem::canonical(files[0]) &&
              retained.tracks[1].source.path == std::filesystem::canonical(files[1]) && retained.tracks[0].volume == 0.2 &&
              retained.tracks[1].volume == 0.7 && retained.tracks[1].muted &&
              retained.tracks[0].solo && retained.tracks[1].solo &&
              retained.master.volume == 0.4 && retained.master.muted &&
              !restore_song_timing(retained.timing) && !retained.artwork,
          "Audio entry lost selected order, exact source paths, or independent settings");
  write_pcm_wav(first_folder.path / "Extra.wav", 8000, 1, 16, 8000);
  set.move(first, 1);
  set.activate(first);
  stopped(set, first);
  const auto tracks = set.transport()->tracks();
  const auto state = set.transport()->snapshot();
  require(tracks.size() == 2 && tracks[0].volume == 0.2 && tracks[1].volume == 0.7 &&
              tracks[1].muted && tracks[0].solo && tracks[1].solo &&
              state.master_volume == 0.4 && state.master_muted &&
              set.transport()->stems()[0].path == std::filesystem::canonical(files[0]) && set.transport()->stems()[1].path == std::filesystem::canonical(files[1]),
          "Returning to selected audio lost settings or loaded unselected files");
  set.transport()->play();
  set.transport()->seek(position);
  const auto resumed_position = set.transport()->snapshot().position_seconds;
  auto *const active = set.transport();
  const auto created = counts.created;
  std::filesystem::remove(files.front());
  set.activate(first);
  require(set.transport() == active && counts.created == created &&
              active->snapshot().position_seconds == resumed_position,
          "Reselecting an active audio entry reopened its sources");
  set.remove(second);
  require(counts.live == 1 && set.entries().size() == 1,
          "Removing inactive audio interrupted playback or retained extra resources");
  set.transport()->stop();
  set.remove(first);
  require(counts.live == 0 && !set.transport() && !set.active_entry(),
          "Removing active audio did not release playback");
}

void audio_failures() {
  Fixture fixture;
  TempFolder folder;
  const auto file = folder.path / "Stem.wav";
  write_pcm_wav(file, 8000, 1, 16, 16000);
  OutputCounts counts;
  bool replace_source = false;
  const auto factory = output_factory(counts);
  SongSet set([&](BufferedPlayback &playback, double rate) {
    auto device = factory(playback, rate);
    if (replace_source) {
      const auto replacement = folder.path / "replacement";
      write_pcm_wav(replacement, 8000, 1, 16, 8000);
      std::filesystem::rename(replacement, file);
    }
    return device;
  });
  const auto audio_id = set.add_and_activate(file, prepare_stems(folder.path));
  set.transport()->set_track_volume(0, 0.3);
  set.transport()->set_track_muted(0, true);
  set.transport()->set_track_solo(0, true);
  const auto saved_id = set.add_and_activate(fixture.folder.path, fixture.song);
  matches(*set.transport(), fixture.song);
  edit(*set.transport());
  set.transport()->play();
  set.transport()->seek(0.5);
  auto *const current = set.transport();
  const auto stored = serialize_song_configuration(saved_song(set.entry(saved_id)));
  const auto unchanged = [&] {
    require(set.transport() == current && set.active_entry() == saved_id &&
                set.entries().size() == 2 && counts.live == 1 &&
                current->snapshot().status == TransportStatus::playing &&
                current->snapshot().position_seconds == 0.5 &&
                serialize_song_configuration(saved_song(set.entry(saved_id))) == stored,
            "A failed audio operation changed the current entry or playback");
    matches(*current, edited(fixture.song));
  };
  SongConfigurationTiming invalid;
  invalid.tempo_map = {{0, 0}};
  rejects<std::invalid_argument>([&] {
    (void)set.add_and_activate(folder.path, prepare_stems(folder.path), invalid);
  });
  unchanged();
  rejects<std::invalid_argument>([&] {
    (void)set.add_and_activate(folder.path, prepare_stems(folder.path), {}, SongArtwork{{}, 1, 1});
  });
  unchanged();
  rejects<std::invalid_argument>([&] {
    (void)set.add_and_activate(std::filesystem::path("relative"), prepare_stems(folder.path));
  });
  unchanged();
  rejects<std::invalid_argument>([&] {
    (void)set.add_and_activate(folder.path, PreparedSong{});
  });
  unchanged();
  counts.fail = true;
  rejects<std::runtime_error>([&] { set.activate(audio_id); });
  rejects<std::runtime_error>([&] {
    (void)set.add_and_activate(folder.path, prepare_stems(folder.path));
  });
  counts.fail = false;
  unchanged();
  replace_source = true;
  rejects<std::runtime_error>([&] { set.activate(audio_id); });
  replace_source = false;
  unchanged();
  rejects<std::runtime_error>([&] { set.activate(audio_id); });
  unchanged();
  write_pcm_wav(file, 8000, 1, 16, 16000);
  replace_source = true;
  rejects<std::runtime_error>([&] {
    (void)set.add_and_activate(folder.path, prepare_stems(folder.path));
  });
  replace_source = false;
  unchanged();
  std::filesystem::remove(file);
  rejects<std::runtime_error>([&] { set.activate(audio_id); });
  unchanged();
  write_pcm_wav(file, 8000, 1, 16, 16000);
  set.activate(audio_id);
  stopped(set, audio_id);
  const auto track = set.transport()->tracks().front();
  require(track.volume == 0.3 && track.muted && track.solo &&
              serialize_song_configuration(saved_song(set.entry(saved_id))) ==
                  serialize_song_configuration(edited(fixture.song)),
          "Switching between saved and raw audio entries lost mixer settings");
  const auto added = set.add_and_activate(folder.path, prepare_stems(folder.path));
  require(added == saved_id + 1, "Failed audio additions consumed entry identities");
}

void result_preparation() {
  Fixture fixture;
  OutputCounts counts;
  SongSet set(output_factory(counts));
  const auto first = set.add_and_activate(fixture.folder.path, fixture.song);
  const auto second = set.add(fixture.folder.path, fixture.song);
  edit(*set.transport());
  set.transport()->play();
  set.transport()->seek(0.5);
  auto *const original = set.transport();
  const auto stored = serialize_song_configuration(saved_song(set.entry(first)));
  unsigned preparations = 0;
  const auto fail = [&](Transport &candidate) {
    ++preparations;
    require(&candidate != original && candidate.snapshot().status == TransportStatus::stopped &&
                set.transport() == original && set.active_entry() == first,
            "Result preparation happened after switching or before candidate playback was ready");
    throw std::runtime_error("Result preparation failed");
  };
  rejects<std::runtime_error>([&] { set.activate(second, fail); });
  rejects<std::runtime_error>([&] {
    (void)set.add_and_activate(fixture.folder.path, fixture.song, fail);
  });
  rejects<std::runtime_error>([&] {
    (void)set.add_and_activate(fixture.folder.path, prepare_stems(fixture.folder.path), {}, {}, fail);
  });
  require(preparations == 3 && set.entries().size() == 2 && set.transport() == original &&
              set.active_entry() == first && counts.live == 1 &&
              original->snapshot().status == TransportStatus::playing &&
              original->snapshot().position_seconds == 0.5 &&
              serialize_song_configuration(saved_song(set.entry(first))) == stored,
          "A failed result preparation changed entries, active settings, or playback");
  matches(*original, edited(fixture.song));
  set.activate(first, fail);
  require(preparations == 3, "Reselecting an active entry prepared another result");
  const auto next = set.add_and_activate(fixture.folder.path, fixture.song);
  require(next == second + 1, "Failed result preparation consumed entry identities");
}

void reselection() {
  for (const auto status : {TransportStatus::stopped, TransportStatus::playing,
                            TransportStatus::paused, TransportStatus::ended}) {
    Fixture fixture;
    fixture.song.timing.time_signatures = {{0, 4, 4}, {2, 7, 8}};
    fixture.song.timing.sections = {{"verse-1", "Verse", 0, 1}, {"verse-2", "Verse", 1, 2}};
    OutputCounts counts;
    SongSet set(output_factory(counts));
    const auto id = set.add(fixture.folder.path, fixture.song);
    const auto other = set.add(fixture.folder.path, fixture.song);
    set.activate(id);
    auto *const active = set.transport();
    if (status != TransportStatus::stopped) {
      active->seek(0.5);
      active->play();
      if (status == TransportStatus::paused) active->pause();
      if (status == TransportStatus::ended) active->seek(active->snapshot().duration_seconds);
    }
    edit(*active);
    set.move(id, 1);
    const auto state = active->snapshot();
    require(state.status == status, "Reselection fixture has the wrong status");
    const auto stored = serialize_song_configuration(saved_song(set.entry(id)));
    const auto calls = counts.calls;
    counts.fail = true;
    std::filesystem::remove(fixture.folder.path / "Bass.wav");
    std::filesystem::remove(fixture.folder.path / "Piano.wav");
    for (int i = 0; i < 3; ++i) set.activate(id);
    require(counts.calls == calls && counts.created == 1 && counts.destroyed == 0 && counts.live == 1,
            "Reselecting touched the output or replaced playback resources");
    require(set.transport() == active && set.active_entry() == id && set.entries()[0].id == other &&
                set.entries()[1].id == id && serialize_song_configuration(saved_song(set.entry(id))) == stored,
            "Reselecting changed the active identity, order, stored settings, or metadata");
    const auto after = active->snapshot();
    require(after.status == state.status && after.position_seconds == state.position_seconds,
            "Reselecting changed the playback state or position");
    matches(*active, edited(fixture.song));
  }
}

void switching() {
  Fixture fixture;
  for (const auto status : {TransportStatus::stopped, TransportStatus::paused, TransportStatus::playing}) {
    OutputCounts counts;
    SongSet set(output_factory(counts));
    const auto first = set.add(fixture.folder.path, fixture.song);
    const auto second = set.add(fixture.folder.path, fixture.song);
    set.activate(first);
    set.transport()->seek(0.5);
    if (status != TransportStatus::stopped) set.transport()->play();
    if (status == TransportStatus::paused) set.transport()->pause();
    edit(*set.transport());
    set.move(first, 1);
    require(set.active_entry() == first, "Reordering changed the active identity");
    auto *const active = set.transport();
    for (int i = 0; i < 10; ++i) (void)set.add(fixture.folder.path, fixture.song);
    require(set.transport() == active, "Growing the set replaced active playback");
    set.activate(second);
    stopped(set, second);
    matches(*set.transport(), fixture.song);
    require(serialize_song_configuration(saved_song(set.entry(first))) ==
                serialize_song_configuration(edited(fixture.song)),
            "Switching did not retain outgoing requested settings and song identities");
    set.transport()->set_master_volume(0.1);
    set.activate(first);
    stopped(set, first);
    matches(*set.transport(), edited(fixture.song));
    require(saved_song(set.entry(second)).master.volume == 0.1 &&
                saved_song(set.entry(first)).master.volume == 0.35,
            "Repeated songs shared mixer settings");
  }
}

void failures() {
  Fixture fixture;
  OutputCounts counts;
  SongSet set(output_factory(counts));
  const auto first = set.add(fixture.folder.path, fixture.song);
  auto wrong = fixture.song;
  wrong.fingerprint.digest[0] ^= 1;
  const auto invalid = set.add(fixture.folder.path, wrong);
  auto missing = fixture.song;
  missing.stem_folder /= "missing";
  const auto unavailable = set.add(missing.stem_folder, missing);
  const auto second = set.add(fixture.folder.path, fixture.song);
  rejects<SongSourceError>([&] { set.activate(unavailable); });
  require(!set.active_entry() && !set.transport() && counts.live == 0,
          "A failed first activation left an active entry");
  set.activate(first);
  edit(*set.transport());
  set.transport()->seek(0.5);
  set.transport()->play();
  auto *const active = set.transport();
  const auto retained_before = serialize_song_configuration(saved_song(set.entry(first)));
  const auto unchanged = [&] {
    require(set.active_entry() == first && set.transport() == active && counts.live == 1 &&
                counts.destroyed == 0 && set.entries().size() == 4,
            "A failed switch replaced or released current playback");
    const auto state = active->snapshot();
    require(state.status == TransportStatus::playing && state.position_seconds == 0.5,
            "A failed switch changed the playback state or position");
    matches(*active, edited(fixture.song));
    require(serialize_song_configuration(saved_song(set.entry(first))) == retained_before,
            "A failed switch partially updated stored settings");
  };
  rejects<std::out_of_range>([&] { set.activate(0); });
  unchanged();
  rejects<SongSourceError>([&] { set.activate(invalid); });
  unchanged();
  rejects<SongSourceError>([&] { set.activate(unavailable); });
  unchanged();
  counts.fail = true;
  rejects<std::runtime_error>([&] { set.activate(second); });
  unchanged();
  counts.fail = false;
  set.activate(second);
  stopped(set, second);
}

void resources() {
  Fixture first_fixture;
  Fixture second_fixture;
  OutputCounts counts;
  {
    SongSet set(output_factory(counts), VolumeSmoothing::linear);
    const auto first = set.add(first_fixture.folder.path, first_fixture.song);
    const auto second = set.add(second_fixture.folder.path, second_fixture.song);
    require(counts.created == 0, "Inactive entries hold playback outputs");
    for (int i = 0; i < 6; ++i) {
      set.activate(i % 2 ? second : first);
      require(counts.live == 1 && counts.destroyed + 1 == counts.created,
              "A successful switch retained previous playback resources");
    }
    set.activate(first);
    std::filesystem::remove(first_fixture.folder.path / "Bass.wav");
    std::filesystem::remove(first_fixture.folder.path / "Piano.wav");
    set.activate(second);
    stopped(set, second);
  }
  require(counts.live == 0 && counts.created == counts.destroyed && counts.maximum_live == 2,
          "Set destruction retained playback resources or switching buffered extra songs");
}

void removal() {
  Fixture fixture;
  OutputCounts counts;
  SongSet set(output_factory(counts));
  const auto before = set.add(fixture.folder.path, fixture.song);
  const auto active_id = set.add(fixture.folder.path, fixture.song);
  const auto after = set.add(fixture.folder.path, fixture.song);
  set.activate(active_id);
  edit(*set.transport());
  set.transport()->seek(0.5);
  set.transport()->play();
  auto *const active = set.transport();
  const auto original = serialize_song_configuration(saved_song(set.entry(active_id)));
  set.remove(before);
  set.remove(after);
  require(set.entries().size() == 1 && set.entries()[0].id == active_id &&
              set.active_entry() == active_id && set.transport() == active &&
              counts.live == 1 && counts.created == 1 && counts.destroyed == 0,
          "Removing inactive entries interrupted or replaced active playback");
  const auto state = active->snapshot();
  require(state.status == TransportStatus::playing && state.position_seconds == 0.5 &&
              serialize_song_configuration(saved_song(set.entry(active_id))) == original,
          "Removing inactive entries changed playback state or stored settings");
  matches(*active, edited(fixture.song));

  const auto remaining = set.add(fixture.folder.path, fixture.song);
  set.move(active_id, 1);
  active->stop();
  set.remove(active_id);
  require(!set.active_entry() && !set.transport() && counts.live == 0 && counts.destroyed == 1 &&
              set.entries().size() == 1 && set.entries()[0].id == remaining,
          "Removing the stopped active song retained playback or selected another song");
  set.activate(remaining);
  matches(*set.transport(), fixture.song);
  stopped(set, remaining);
  set.transport()->stop();
  set.remove(remaining);
  require(set.entries().empty() && !set.active_entry() && !set.transport() && counts.live == 0,
          "Removing the last active entry left resources or selection behind");
  const auto replacement = set.add(fixture.folder.path, fixture.song);
  require(replacement > remaining, "A removed active identity was reused");
  set.activate(replacement);
  stopped(set, replacement);
}

void removal_failures() {
  Fixture fixture;
  OutputCounts counts;
  SongSet set(output_factory(counts));
  const auto id = set.add(fixture.folder.path, fixture.song);
  const auto other = set.add(fixture.folder.path, fixture.song);
  set.activate(id);
  edit(*set.transport());
  auto *const active = set.transport();
  const auto original = serialize_song_configuration(saved_song(set.entry(id)));
  const auto unchanged = [&](TransportStatus status, double position) {
    require(set.active_entry() == id && set.transport() == active && counts.live == 1 &&
                counts.destroyed == 0 && set.entries().size() == 2 &&
                set.entries()[0].id == id && set.entries()[1].id == other &&
                serialize_song_configuration(saved_song(set.entry(id))) == original,
            "Rejected removal changed the set or released playback");
    const auto state = active->snapshot();
    require(state.status == status && state.position_seconds == position,
            "Rejected removal changed the playback state or position");
    matches(*active, edited(fixture.song));
  };
  active->play();
  rejects<std::logic_error>([&] { set.remove(id); });
  unchanged(TransportStatus::playing, 0);
  active->pause();
  rejects<std::logic_error>([&] { set.remove(id); });
  unchanged(TransportStatus::paused, 0);
  active->seek(0.5);
  rejects<std::logic_error>([&] { set.remove(id); });
  unchanged(TransportStatus::paused, 0.5);
  rejects<std::out_of_range>([&] { set.remove(0); });
  unchanged(TransportStatus::paused, 0.5);
  active->play();
  const auto duration = active->snapshot().duration_seconds;
  active->seek(duration);
  rejects<std::logic_error>([&] { set.remove(id); });
  unchanged(TransportStatus::ended, duration);
  active->stop();
  rejects<std::out_of_range>([&] { set.remove(other + 1); });
  unchanged(TransportStatus::stopped, 0);
  set.remove(id);
  require(!set.active_entry() && !set.transport() && set.entries()[0].id == other,
          "Stopping after a rejected removal did not allow removal");
}

} // namespace

int main(int argc, char **argv) {
  try {
    if (argc < 2 || argc > 3) throw std::runtime_error("Expected a set playback test case");
    const std::string_view test = argv[1];
    if (test == "activation") activation();
    else if (test == "add_and_activate") add_and_activate();
    else if (test == "add_failures") add_failures();
    else if (test == "audio_entries") audio_entries();
    else if (test == "audio_failures") audio_failures();
    else if (test == "result_preparation") result_preparation();
    else if (test == "audio_compressed" && argc == 3) audio_entries(std::filesystem::path(argv[2]));
    else if (test == "reselection") reselection();
    else if (test == "switching") switching();
    else if (test == "failures") failures();
    else if (test == "resources") resources();
    else if (test == "removal") removal();
    else if (test == "removal_failures") removal_failures();
    else throw std::runtime_error("Unknown set playback test case");
    return 0;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
