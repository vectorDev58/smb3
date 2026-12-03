#include "sound_driver.h"
#include "audio.h"
#include "cyc_mod.h"
#include "mod_savestate.h"
#include <array>
#include <cstring>
#include <iterator>

namespace smb3 {
namespace {

constexpr uint16_t PlayMusic = 0xe34f; // PRG0 Sound_PlayMusic in the fixed bank.
constexpr uint16_t PlayerSound = 0x4e1, LevelSound = 0x4e2, MapSound = 0x4e6;
constexpr uint16_t QueuedMapSound = 0x4f6, QueuedPauseSound = 0x4f7;
constexpr uint16_t CurrentMusicSet2 = 0x4e5;
constexpr uint8_t EnterLevel = 4, ResumeSound = 2;

// Persistent RAM used by the ROM's music sequencer. Queues stay live so
// both passes see the same song requests. The shared note helpers' scratch
// bytes are initialized by the driver before use.
constexpr uint16_t MusicRam[] = {
    0x006b, 0x006c,
    0x04d0, 0x04d1, 0x04d2, 0x04d3, 0x04d4, 0x04d5, 0x04d6, 0x04d7,
    0x04d8, 0x04d9, 0x04da, 0x04db, 0x04dc, 0x04dd, 0x04de, 0x04df,
    0x04e4, CurrentMusicSet2,
    0x04f8, 0x04f9, 0x04fa, 0x04fb, 0x04fc, 0x04fd, 0x04fe, 0x04ff,
    0x07f0, 0x07f1, 0x07f2, 0x07f3, 0x07f5, 0x07f6, 0x07f7, 0x07f8,
    0x7ae0, 0x7ae1, 0x7ae2, 0x7af0, 0x7af4, 0x7af7, 0x7aff,
};

using TrackRam = std::array<uint8_t, std::size(MusicRam)>;
constexpr size_t StateSize = 1 + 2 * std::size(MusicRam);

struct MusicDriverState {
    TrackRam track{}, last_live{};
    bool initialized = false;
} music;

TrackRam read_track() {
    TrackRam result{};
    for (size_t i = 0; i < result.size(); ++i) result[i] = cyc_mod_peek(MusicRam[i]);
    return result;
}

void sync_game_changes() {
    const auto current = read_track();
    for (size_t i = 0; i < current.size(); ++i)
        if (!music.initialized || current[i] != music.last_live[i]) music.track[i] = current[i];
    music.last_live = current;
    music.initialized = true;
}

int save_music(uint8_t *data, int capacity) {
    if (capacity < static_cast<int>(StateSize)) return -1;
    data[0] = music.initialized;
    std::memcpy(data + 1, music.track.data(), music.track.size());
    std::memcpy(data + 1 + music.track.size(), music.last_live.data(), music.last_live.size());
    return static_cast<int>(StateSize);
}

int valid_music(const uint8_t *data, int size) {
    return data ? size == static_cast<int>(StateSize) && data[0] <= 1 : size == 0;
}

int load_music(const uint8_t *data, int size) {
    if (!valid_music(data, size)) return 0;
    reset_music_driver();
    if (data) {
        music.initialized = data[0] != 0;
        std::memcpy(music.track.data(), data + 1, music.track.size());
        std::memcpy(music.last_live.data(), data + 1 + music.track.size(), music.last_live.size());
    }
    return 1;
}

}

int audio_effects_begin(uint16_t) {
    if (cyc_mod_isolated()) return 0;
    // Read external changes before effects reuse the music driver's note helpers.
    sync_game_changes();
    smb3_audio_effect_writes(true);
    const uint8_t pause = cyc_mod_peek(QueuedPauseSound);
    if (pause && pause != ResumeSound) smb3_audio_silence_music();
    return 0;
}

int audio_music_begin(uint16_t) {
    if (cyc_mod_isolated()) return 0;
    smb3_audio_effect_writes(false);
    if (!music.initialized) sync_game_changes();
    const bool entering_level = cyc_mod_peek(QueuedMapSound) == EnterLevel;
    if (entering_level) smb3_audio_silence_music();
    CycModRegs registers{};
    cyc_mod_regs(&registers);
    if (!cyc_mod_isolate_begin()) return 0;

    for (size_t i = 0; i < music.track.size(); ++i)
        cyc_mod_poke(MusicRam[i], entering_level && MusicRam[i] == CurrentMusicSet2 ? 0 : music.track[i]);
    cyc_mod_poke(PlayerSound, 0);
    cyc_mod_poke(LevelSound, 0);
    cyc_mod_poke(MapSound, 0);

    // Drive a second tone bank from the original music routine. The real
    // call still runs with its original priority, registers and cycle budget.
    smb3_audio_begin_music_tick();
    const bool ran = cyc_mod_call(PlayMusic, &registers);
    const auto updated = read_track();
    cyc_mod_isolate_end();
    if (smb3_audio_finish_music_tick(ran)) music.track = updated;
    return 0;
}

int audio_update_end(uint16_t) {
    if (cyc_mod_isolated()) return 0;
    smb3_audio_end_sound_tick();
    music.last_live = read_track();
    return 0;
}

bool register_music_state() {
    return nes_mod_register_savestate_hook("smb3.music-driver", save_music, load_music) &&
           nes_mod_register_savestate_validator("smb3.music-driver", valid_music);
}

void reset_music_driver() { music = {}; }

}
