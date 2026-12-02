#pragma once
// Included by the build-only APU source so volume changes invalidate its cached level.
#include "audio.h"

static unsigned smb3_music_volume = 100, smb3_effects_volume = 100;
static uint8_t smb3_effect_voices;
static bool smb3_writing_effects;

void smb3_audio_set_volumes(unsigned music, unsigned effects)
{
    if (smb3_music_volume == music && smb3_effects_volume == effects) return;
    APU_SYNC();
    smb3_music_volume = music;
    smb3_effects_volume = effects;
    audio.level_dirty = 1;
}

void smb3_audio_effect_writes(bool enabled) { smb3_writing_effects = enabled; }

static void smb3_audio_write(uint16_t address)
{
    // The original driver chooses the active voice. Keep its owner until another track writes it.
    // DMC is sequenced by the music driver. Status and frame counter writes have no voice.
    if (hw_isolated || address < 0x4000 || address >= 0x4010) return;
    uint8_t voice = (uint8_t)(1u << ((address - 0x4000u) / 4u));
    if (smb3_writing_effects) smb3_effect_voices |= voice;
    else smb3_effect_voices &= (uint8_t)~voice;
}

static float smb3_audio_lookup(const float *table, unsigned hundredths)
{
    const unsigned index = hundredths / 100;
    const unsigned fraction = hundredths % 100;
    if (!fraction) return table[index];
    return table[index] + (table[index + 1] - table[index]) * (fraction / 100.0f);
}

static double smb3_audio_level(const uint8_t out[5])
{
    const unsigned pulse = out[0] + out[1];
    const unsigned tnd = 3 * out[2] + 2 * out[3] + out[4];
    if (smb3_music_volume == 100 && smb3_effects_volume == 100)
        return audio.pulse_mix[pulse] + audio.tnd_mix[tnd];

    const unsigned effect_pulse = ((smb3_effect_voices & 1) ? out[0] : 0) +
                                  ((smb3_effect_voices & 2) ? out[1] : 0);
    const unsigned effect_tnd = ((smb3_effect_voices & 4) ? 3 * out[2] : 0) +
                                ((smb3_effect_voices & 8) ? 2 * out[3] : 0);
    return smb3_audio_lookup(audio.pulse_mix, (pulse - effect_pulse) * smb3_music_volume +
                                             effect_pulse * smb3_effects_volume) +
           smb3_audio_lookup(audio.tnd_mix, (tnd - effect_tnd) * smb3_music_volume +
                                           effect_tnd * smb3_effects_volume);
}

void smb3_audio_reset_routing(void)
{
    smb3_effect_voices = 0;
    smb3_writing_effects = false;
    audio.level_dirty = 1;
}

int smb3_audio_save_routing(uint8_t *data, int size)
{
    if (size < 2) return -1;
    data[0] = smb3_effect_voices;
    data[1] = smb3_writing_effects;
    return 2;
}

int smb3_audio_validate_routing(const uint8_t *data, int size)
{
    return data ? size == 2 && data[0] < 16 && data[1] <= 1 : size == 0;
}

int smb3_audio_load_routing(const uint8_t *data, int size)
{
    if (!smb3_audio_validate_routing(data, size)) return 0;
    if (data) {
        smb3_effect_voices = data[0];
        smb3_writing_effects = data[1] != 0;
    } else {
        // Older saves have the sound driver's active pulse effects in RAM.
        const uint8_t *ram = cyc_cpu_ram();
        smb3_effect_voices = (ram[0x4e1] || ram[0x4e6] || ram[0x4e7] ? 1 : 0) |
                             (ram[0x4e2] || ram[0x4e6] == 4 ? 2 : 0);
        smb3_writing_effects = false;
    }
    audio.level_dirty = 1;
    return 1;
}
