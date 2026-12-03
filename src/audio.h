#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void smb3_audio_set_volumes(unsigned music, unsigned effects);
void smb3_audio_effect_writes(bool enabled);
void smb3_audio_end_sound_tick(void);
void smb3_audio_begin_music_tick(void);
bool smb3_audio_finish_music_tick(bool commit);
void smb3_audio_silence_music(void);
void smb3_audio_reset_routing(void);
int smb3_audio_save_routing(uint8_t *data, int size);
int smb3_audio_load_routing(const uint8_t *data, int size);
int smb3_audio_validate_routing(const uint8_t *data, int size);

#ifdef __cplusplus
}
#endif
