"""Add SMB3's sound controls to a build-only copy of NESRecomp's APU."""
from pathlib import Path
import sys


def replace_exact(source, old, new, count=1):
    if source.count(old) != count:
        raise ValueError(f"NESRecomp's APU has changed. Check the SMB3 audio integration near {old!r}.")
    return source.replace(old, new)


def body_at(source, signature):
    start = source.index(signature + "\n{\n") + len(signature) + 3
    return source[start:source.index("\n}", start)]


def for_tone_bank(body):
    return body.replace("apu.", "state->").replace("sweep_target(", "sweep_target_at(state, ")


def adapt_apu(source):
    # Share the pinned APU's tone math between the hardware voices and the music bank.
    sweep = body_at(source, "static int sweep_target(int ch)")
    source = replace_exact(source, "static int sweep_target(int ch)\n{\n" + sweep + "\n}",
                           "static int sweep_target_at(const HwApu *state, int ch)\n{\n"
                           + for_tone_bank(sweep) + "\n}\n\n"
                           "static int sweep_target(int ch) { return sweep_target_at(&apu, ch); }")
    for name in ("audio_quarter_frame", "audio_half_frame", "clock_length_counters"):
        signature = f"static void {name}(void)"
        body = body_at(source, signature)
        source = replace_exact(source, signature + "\n{\n" + body + "\n}",
                               f"static void {name}(HwApu *state)\n{{\n" + for_tone_bank(body) + "\n}")
    levels = body_at(source, "void apu_channel_levels(uint8_t out[5])")
    source = replace_exact(source, "void apu_channel_levels(uint8_t out[5])\n{\n" + levels + "\n}",
                           "static void audio_channel_levels_at(const HwApu *state, uint8_t out[5])\n{\n"
                           + for_tone_bank(levels.removeprefix("    APU_SYNC();\n")) + "\n}\n\n"
                           "void apu_channel_levels(uint8_t out[5])\n"
                           "{\n    APU_SYNC();\n    audio_channel_levels_at(&apu, out);\n}")

    length = body_at(source, "static void length_write(int ch, uint8_t value)")
    source = replace_exact(source, "static void length_write(int ch, uint8_t value)\n{\n" + length + "\n}\n\n", "")
    tones = source[source.index("    case 0x4002:"):source.index("    case 0x4010:")]
    enabled = ("        for (int ch = 0; ch < 4; ch++) {\n"
               "            apu.len[ch].enabled = (value >> ch) & 1;\n"
               "            if (!apu.len[ch].enabled) apu.len[ch].count = 0;\n"
               "        }")
    shift_start = source.index("            if (!apu.dmc_out_silent) {")
    dma_request = source.index("                /* When the next DMA is scheduled", shift_start)
    shift = source[shift_start:dma_request]
    source = replace_exact(source, shift, "            if (dmc_shift_output(&apu)) {\n")
    helpers = (
        "static void tone_length_write(HwApu *state, int ch, uint8_t value)\n{\n"
        + for_tone_bank(length) + "\n}\n\n"
        "static void tone_write(HwApu *state, uint16_t addr, uint8_t value)\n{\n"
        "    state->reg[addr & 15] = value;\n    switch (addr) {\n"
        + for_tone_bank(tones).replace("length_write(", "tone_length_write(state, ")
        + "    default: break;\n    }\n}\n\n"
        "static void tone_enable(HwApu *state, uint8_t value)\n{\n"
        + "\n".join(line[4:] for line in for_tone_bank(enabled).splitlines()) + "\n}\n\n"
        "static bool dmc_shift_output(HwApu *state)\n{\n"
        + "\n".join(line[8:] for line in for_tone_bank(shift).splitlines())
        + "\n        return true;\n    }\n    return false;\n}\n\n"
    )
    source = replace_exact(source, "    if (addr <= 0x400F) apu.reg[addr & 15] = value;\n    switch (addr) {\n" + tones,
                           "    smb3_audio_write(addr, value);\n"
                           "    if (addr <= 0x400F) { tone_write(&apu, addr, value); return; }\n"
                           "    switch (addr) {\n")
    source = replace_exact(source, enabled, "        tone_enable(&apu, value);")

    timer_start = "static void audio_cycle(void)\n{\n"
    timers = source.split(timer_start, 1)[1].split("\n#if NESRECOMP_APU_LEVEL_REFERENCE", 1)[0]
    source = replace_exact(source, timer_start + timers,
                           helpers + '#include "audio_mixer.h"\n\n'
                           "static void clock_tones(HwApu *state)\n{\n" + for_tone_bank(timers).rstrip()
                           + "\n}\n\n" + timer_start + "    clock_tones(&apu);\n"
                           "    if (smb3_music_ready) {\n"
                           "        smb3_music_apu.put = apu.put;\n"
                           "        clock_tones(&smb3_music_apu);\n"
                           "    }\n")
    halt = ("    apu.len[CH_PULSE1].halt = (apu.reg[0] & 0x20) != 0;\n"
            "    apu.len[CH_PULSE2].halt = (apu.reg[4] & 0x20) != 0;\n"
            "    apu.len[CH_TRIANGLE].halt = (apu.reg[8] & 0x80) != 0;\n"
            "    apu.len[CH_NOISE].halt = (apu.reg[12] & 0x20) != 0;")
    replacements = (
        ("static void apu_cycle_run(void)\n{",
         "static void apu_cycle_run(void)\n{\n"
         "    if (smb3_music_ready && !apu.put) smb3_clock_music_dmc();", 1),
        ("if (audio.on) audio_quarter_frame();",
         "if (audio.on) {\n"
         "            audio_quarter_frame(&apu);\n"
         "            if (smb3_music_ready) audio_quarter_frame(&smb3_music_apu);\n"
         "        }", 1),
        ("if (apu.half && audio.on) audio_half_frame();",
         "if (apu.half && audio.on) {\n"
         "        audio_half_frame(&apu);\n"
         "        if (smb3_music_ready) audio_half_frame(&smb3_music_apu);\n"
         "    }", 1),
        ("        clock_length_counters();\n    apu.half = 0;\n\n" + halt,
         "        clock_length_counters(&apu);\n"
         "    if (smb3_music_ready) {\n"
         "        smb3_music_apu.half = apu.half;\n"
         "        if (apu.half | smb3_music_apu.len[0].reload | smb3_music_apu.len[1].reload |\n"
         "            smb3_music_apu.len[2].reload | smb3_music_apu.len[3].reload)\n"
         "            clock_length_counters(&smb3_music_apu);\n"
         + "\n".join("    " + line.replace("apu.", "smb3_music_apu.") for line in halt.splitlines())
         + "\n    }\n    apu.half = 0;\n\n" + halt, 1),
        ("static unsigned constant_output_limit(unsigned limit)\n{",
         "static unsigned constant_output_limit(unsigned limit)\n{\n"
         "    if (smb3_music_ready) return 0; // The second bank has its own timer deadlines.", 1),
    )
    replacements = (
        *replacements,
        ("audio.pulse_mix[out[0] + out[1]] + audio.tnd_mix[3 * out[2] + 2 * out[3] + out[4]]",
         "smb3_audio_level(out)", 2),
        ("audio.pulse_mix[expected[0] + expected[1]] +\n"
         "        audio.tnd_mix[3 * expected[2] + 2 * expected[3] + expected[4]]",
         "smb3_audio_level(expected)", 1),
    )
    for old, new, count in replacements:
        source = replace_exact(source, old, new, count)
    return source


if __name__ == "__main__":
    original, adapted = map(Path, sys.argv[1:])
    adapted.write_text(adapt_apu(original.read_text(encoding="utf-8")), encoding="utf-8")
