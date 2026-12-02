#include "settings.h"
#include "cyc_video.h"
#include "ui_language.h"

#include <cstdlib>
#include <cstring>

namespace smb3 {

Settings settings;

int view_mode(void *) { return settings.view; }

bool set_view(void *, int value) {
    if (value < 0 || value > 2) return false;
    settings.view = value;
    cyc_video_set_mode(value == 0 ? NES_VIDEO_STOCK : value == 1 ? NES_VIDEO_16_9 : NES_VIDEO_FIT);
    return true;
}

bool parse_bounded_integer(const char *text, int minimum, int maximum, int &output) {
    if (!text || !*text) return false;
    char *end = nullptr;
    const long value = std::strtol(text, &end, 10);
    if (*end || value < minimum || value > maximum) return false;
    output = static_cast<int>(value);
    return true;
}

void load_setting(void *, const char *key, const char *value) {
    if (!std::strcmp(key, "Character")) parse_bounded_integer(value, 0, 3, settings.character);
    if (!std::strcmp(key, "Partner")) parse_bounded_integer(value, 0, 3, settings.partner);
    if (!std::strcmp(key, "Remastered")) parse_bounded_integer(value, 0, 1, settings.enhanced);
    if (!std::strcmp(key, "Shadows")) parse_bounded_integer(value, 0, 1, settings.shadows);
    if (!std::strcmp(key, "BackgroundParticles")) parse_bounded_integer(value, 0, 1, settings.particles);
    if (!std::strcmp(key, "Parallax")) parse_bounded_integer(value, 0, 1, settings.parallax);
    if (!std::strcmp(key, "ModernHud")) parse_bounded_integer(value, 0, 1, settings.modern_hud);
    if (!std::strcmp(key, "RainbowStar")) parse_bounded_integer(value, 0, 1, settings.rainbow_star);
    if (!std::strcmp(key, "MusicVolume")) parse_bounded_integer(value, 0, 100, settings.music_volume);
    if (!std::strcmp(key, "EffectsVolume")) parse_bounded_integer(value, 0, 100, settings.effects_volume);
    if (!std::strcmp(key, "PresentationAspect")) parse_bounded_integer(value, 0, 2, settings.view);
    if (!std::strcmp(key, "Language")) {
        if (!std::strcmp(value, "es")) settings.spanish_ui = true;
        if (!std::strcmp(value, "en")) settings.spanish_ui = false;
    }
}

void save_settings(void *, FILE *file) {
    std::fprintf(file, "Character = %d\nPartner = %d\nRemastered = %d\nShadows = %d\nBackgroundParticles = %d\n"
                 "Parallax = %d\nModernHud = %d\nRainbowStar = %d\nPresentationAspect = %d\n"
                 "MusicVolume = %d\nEffectsVolume = %d\nLanguage = %s\n",
                 settings.character, settings.partner, settings.enhanced, settings.shadows, settings.particles,
                 settings.parallax, settings.modern_hud, settings.rainbow_star, settings.view,
                 settings.music_volume, settings.effects_volume, smb3_text("en", "es"));
}

} // namespace smb3

extern "C" bool smb3_ui_spanish(void) { return smb3::settings.spanish_ui; }
