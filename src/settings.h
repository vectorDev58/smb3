#pragma once

#include <cstdio>

namespace smb3 {

enum HudStyle { HudClassic, HudPanels, HudFloating };

struct Settings {
    int character = 0;
    int partner = 1;
    int enhanced = 1;
    int shadows = 1;
    int view = 2;
    int particles = 1;
    int parallax = 1;
    int hud = HudFloating;
    int rainbow_star = 0;
    int music_volume = 100;
    int effects_volume = 100;
    bool spanish_ui = false;
};

extern Settings settings;

int view_mode(void *);
bool set_view(void *, int value);
bool parse_bounded_integer(const char *text, int minimum, int maximum, int &output);
void load_setting(void *, const char *key, const char *value);
void save_settings(void *, FILE *file);

} // namespace smb3
