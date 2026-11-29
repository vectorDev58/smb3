#!/usr/bin/env sh
# Records how smoothly the game runs and packs it with system details for a GitHub issue.
# No ROM, save or file path goes into the archive.
set -u
cd -- "$(dirname -- "$0")"
game=./smb3
[ -x "$game" ] || game=./build/smb3
out=$(mktemp -d)
echo "Play for a minute or two, including the part that feels slow, then close the game."
CYC_PACING_LOG="$out/pacing.txt" "$game" "$@"
{
    uname -srm
    grep -m1 PRETTY_NAME /etc/os-release
    grep -m1 'model name' /proc/cpuinfo
    echo "session: ${XDG_SESSION_TYPE:-unknown} ${XDG_CURRENT_DESKTOP:-unknown}"
    lspci 2>/dev/null | grep -Ei 'vga|3d|display'
    powerprofilesctl get 2>/dev/null
    for f in /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor \
             /sys/devices/system/cpu/cpu0/cpufreq/energy_performance_preference \
             /sys/class/power_supply/*/online /sys/class/power_supply/*/status /sys/class/power_supply/*/capacity; do
        [ -r "$f" ] && echo "$f: $(cat "$f")"
    done
    grep -E '^(VSync|WindowScale|Fullscreen|IntegerScale|ViewMode|PresentationAspect|Remastered|Synthesis) ' config.ini
} > "$out/system.txt" 2>&1
tar -czf smb3-diagnostics.tar.gz -C "$out" .
rm -rf -- "$out"
echo "Attach smb3-diagnostics.tar.gz from this folder to your issue on GitHub."
