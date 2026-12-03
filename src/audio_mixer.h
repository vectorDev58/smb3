#pragma once
// Included in the generated APU source to share the tone generators and mixer.
#include "audio.h"

static unsigned smb3_music_volume = 100, smb3_effects_volume = 100;
static uint8_t smb3_effect_voices;
static bool smb3_writing_effects, smb3_sound_tick;
static HwApu smb3_music_apu;
static bool smb3_music_ready;

// A scratch call to the ROM music driver produces at most one tick of register writes.
static struct {
    uint16_t address;
    uint8_t value;
} smb3_music_writes[128];
static size_t smb3_music_write_count;
static bool smb3_capture_music, smb3_music_overflow;

void smb3_audio_set_volumes(unsigned music, unsigned effects)
{
    if (smb3_music_volume == music && smb3_effects_volume == effects) return;
    APU_SYNC();
    smb3_music_volume = music;
    smb3_effects_volume = effects;
    audio.level_dirty = 1;
}

void smb3_audio_effect_writes(bool enabled)
{
    if (enabled) smb3_sound_tick = true;
    smb3_writing_effects = enabled;
}

void smb3_audio_end_sound_tick(void)
{
    smb3_sound_tick = false;
    smb3_writing_effects = false;
}

static void smb3_music_write(uint16_t address, uint8_t value)
{
    HwApu *music = &smb3_music_apu;
    switch (address) {
    case 0x4010:
        music->dmc_loop = (value & 0x40) != 0;
        music->dmc_rate = (hw_pal() ? dmc_rate_table_pal : dmc_rate_table)[value & 15];
        break;
    case 0x4011:
        music->dmc_level = value & 0x7f;
        break;
    case 0x4012:
        music->dmc_sample_addr = (uint16_t)(0xc000 | (value << 6));
        break;
    case 0x4013:
        music->dmc_sample_len = (uint16_t)((value << 4) | 1);
        break;
    case 0x4015:
        tone_enable(music, value);
        music->dmc_enable = (value & 0x10) != 0;
        // The music routine restarts a sample by writing off then on in the same tick.
        if (!music->dmc_enable) music->dmc_bytes = 0;
        else if (!music->dmc_bytes) {
            music->dmc_addr = music->dmc_sample_addr;
            music->dmc_bytes = music->dmc_sample_len;
        }
        break;
    default:
        tone_write(music, address, value);
        break;
    }
}

static void smb3_clock_music_dmc(void)
{
    HwApu *music = &smb3_music_apu;
    // Fetch on a get cycle from the MMC3 PRG mapping. Only the live APU may stall the CPU.
    if (music->dmc_enable && music->dmc_bytes && !music->dmc_have_buffer) {
        music->dmc_buffer = hw_cart_prg_read(music->dmc_addr);
        music->dmc_have_buffer = 1;
        if (++music->dmc_addr == 0) music->dmc_addr = 0x8000;
        if (!--music->dmc_bytes && music->dmc_loop) {
            music->dmc_addr = music->dmc_sample_addr;
            music->dmc_bytes = music->dmc_sample_len;
        }
    }
    music->dmc_timer -= 2;
    if (music->dmc_timer == 0) {
        music->dmc_timer = music->dmc_rate;
        const uint8_t level = music->dmc_level;
        dmc_shift_output(music);
        if (music->dmc_level != level) audio.level_dirty = 1;
    }
}

static void smb3_audio_write(uint16_t address, uint8_t value)
{
    const bool tone = address >= 0x4000 && address <= 0x400f;
    const bool dmc = address >= 0x4010 && address <= 0x4013;
    if (!tone && !dmc && address != 0x4015) return;
    if (hw_isolated) {
        if (!smb3_capture_music) return;
        if (smb3_music_write_count == sizeof smb3_music_writes / sizeof smb3_music_writes[0]) {
            smb3_music_overflow = true;
            return;
        }
        smb3_music_writes[smb3_music_write_count].address = address;
        smb3_music_writes[smb3_music_write_count++].value = value;
        return;
    }
    if (!smb3_sound_tick) {
        if (!smb3_music_ready || tone) smb3_music_write(address, value); // Startup register writes.
        else if (address == 0x4015) tone_enable(&smb3_music_apu, value);
    }
    if (!tone) return;
    // Keep the live channel's owner until another track writes it.
    uint8_t voice = (uint8_t)(1u << ((address - 0x4000u) / 4u));
    if (smb3_writing_effects) smb3_effect_voices |= voice;
    else smb3_effect_voices &= (uint8_t)~voice;
}

void smb3_audio_begin_music_tick(void)
{
    smb3_music_write_count = 0;
    smb3_music_overflow = false;
    smb3_capture_music = true;
}

bool smb3_audio_finish_music_tick(bool commit)
{
    smb3_capture_music = false;
    if (!commit || smb3_music_overflow) return false;
    APU_SYNC();
    for (size_t i = 0; i < smb3_music_write_count; ++i)
        smb3_music_write(smb3_music_writes[i].address, smb3_music_writes[i].value);
    smb3_music_ready = true;
    audio.level_dirty = 1;
    return true;
}

void smb3_audio_silence_music(void)
{
    APU_SYNC();
    // The pause and entrance sounds stop the current notes. The next song
    // can use the same enabled voices even if it doesn't write $4015 again.
    for (unsigned voice = 0; voice < 4; ++voice) {
        smb3_music_apu.len[voice].count = 0;
        smb3_music_apu.len[voice].reload = 0;
    }
    smb3_music_apu.dmc_enable = smb3_music_apu.dmc_have_buffer = 0;
    smb3_music_apu.dmc_bytes = 0;
    smb3_music_apu.dmc_out_silent = 1;
    audio.level_dirty = 1;
}

static float smb3_mix_tones(const uint8_t levels[5])
{
    const unsigned pulse = levels[0] + levels[1];
    const unsigned tnd = 3 * levels[2] + 2 * levels[3] + levels[4];
    return audio.pulse_mix[pulse] + audio.tnd_mix[tnd];
}

static double smb3_audio_level(const uint8_t live[5])
{
    uint8_t music[5] = {0}, effects[5] = {0};
    if (smb3_music_ready) audio_channel_levels_at(&smb3_music_apu, music);
    else if (smb3_music_volume == 100 && smb3_effects_volume == 100) return smb3_mix_tones(live);
    for (unsigned i = 0; i < 4; ++i) {
        if (smb3_effect_voices & (1u << i)) effects[i] = live[i];
        else if (!smb3_music_ready) music[i] = live[i];
    }
    if (!smb3_music_ready) music[4] = live[4];
    return smb3_mix_tones(music) * (smb3_music_volume / 100.0) +
           smb3_mix_tones(effects) * (smb3_effects_volume / 100.0);
}

void smb3_audio_reset_routing(void)
{
    smb3_effect_voices = 0;
    smb3_audio_end_sound_tick();
    smb3_music_apu = apu;
    smb3_music_ready = smb3_capture_music = false;
    audio.level_dirty = 1;
}

int smb3_audio_save_routing(uint8_t *data, int size)
{
    if (size < 4 + (int)sizeof smb3_music_apu) return -1;
    data[0] = smb3_effect_voices;
    data[1] = smb3_writing_effects;
    data[2] = smb3_sound_tick;
    data[3] = smb3_music_ready;
    memcpy(data + 4, &smb3_music_apu, sizeof smb3_music_apu);
    return 4 + (int)sizeof smb3_music_apu;
}

int smb3_audio_validate_routing(const uint8_t *data, int size)
{
    if (!data) return size == 0;
    if (size != 2 && size != 4 + (int)sizeof smb3_music_apu) return 0;
    if (data[0] >= 16 || data[1] > 1) return 0;
    if (size == 2) return 1;
    if (data[2] > 1 || data[3] > 1) return 0;
    HwApu music;
    memcpy(&music, data + 4, sizeof music);
    // Reject states that could exceed the duty shifts or DAC table indices.
    return music.pulse[0].step < 8 && music.pulse[1].step < 8 &&
           music.pulse[0].env.decay <= 15 && music.pulse[1].env.decay <= 15 && music.noise_env.decay <= 15 &&
           music.tri_step < 32 && music.tri_out <= 15 && music.noise_period > 0 &&
           music.dmc_level <= 127 && music.dmc_bits >= 1 && music.dmc_bits <= 8 &&
           music.dmc_addr >= 0x8000 && music.dmc_sample_addr >= 0xc000 && !(music.dmc_sample_addr & 63) &&
           music.dmc_rate >= 2 && music.dmc_rate <= 428 && !(music.dmc_rate & 1) && !(music.dmc_timer & 1) &&
           music.dmc_bytes <= 0xff1 && music.dmc_sample_len <= 0xff1 && (music.dmc_sample_len & 15) == 1;
}

int smb3_audio_load_routing(const uint8_t *data, int size)
{
    if (!smb3_audio_validate_routing(data, size)) return 0;
    smb3_audio_reset_routing();
    if (data) {
        smb3_effect_voices = data[0];
        smb3_audio_effect_writes(data[1] != 0);
        if (size > 2) {
            smb3_sound_tick = data[2] != 0;
            smb3_music_ready = data[3] != 0;
            memcpy(&smb3_music_apu, data + 4, sizeof smb3_music_apu);
        }
    } else {
        // Older saves have the sound driver's active pulse effects in RAM.
        const uint8_t *ram = cyc_cpu_ram();
        smb3_effect_voices = (ram[0x4e1] || ram[0x4e6] || ram[0x4e7] ? 1 : 0) |
                             (ram[0x4e2] || ram[0x4e6] == 4 ? 2 : 0);
    }
    if (size <= 2)
        for (unsigned voice = 0; voice < 4; ++voice)
            if (smb3_effect_voices & (1u << voice))
                smb3_music_apu.len[voice].count = smb3_music_apu.len[voice].reload = 0;
    return 1;
}
