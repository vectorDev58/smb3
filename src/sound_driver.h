#pragma once

#include <cstdint>

namespace smb3 {

int audio_effects_begin(uint16_t);
int audio_music_begin(uint16_t);
int audio_update_end(uint16_t);
bool register_music_state();
void reset_music_driver();

}
