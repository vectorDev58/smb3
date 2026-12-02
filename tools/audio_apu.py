"""Add SMB3's sound controls to a build-only copy of NESRecomp's APU."""
from pathlib import Path
import sys


def adapt_apu(source):
    replacements = (
        ("static void audio_cycle(void)",
         '#include "audio_mixer.h"\n\nstatic void audio_cycle(void)', 1),
        ("audio.pulse_mix[out[0] + out[1]] + audio.tnd_mix[3 * out[2] + 2 * out[3] + out[4]]",
         "smb3_audio_level(out)", 2),
        ("audio.pulse_mix[expected[0] + expected[1]] +\n"
         "        audio.tnd_mix[3 * expected[2] + 2 * expected[3] + expected[4]]",
         "smb3_audio_level(expected)", 1),
        ("    if (addr <= 0x400F) apu.reg[addr & 15] = value;",
         "    smb3_audio_write(addr);\n    if (addr <= 0x400F) apu.reg[addr & 15] = value;", 1),
    )
    for old, new, count in replacements:
        if source.count(old) != count:
            raise ValueError(f"NESRecomp's APU has changed. Check the SMB3 audio integration near {old!r}.")
        source = source.replace(old, new)
    return source


if __name__ == "__main__":
    original, adapted = map(Path, sys.argv[1:])
    adapted.write_text(adapt_apu(original.read_text(encoding="utf-8")), encoding="utf-8")
