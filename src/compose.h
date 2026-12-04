#pragma once

#include "pixels.h"
#include <array>
#include <vector>

namespace smb3::host {

extern std::vector<uint8_t> rom;
#ifdef CYC_WITH_RECOMP_UI
extern Image paused_picture, title_picture;
extern int title_native_origin;
#endif

void prepare_player_portrait();
void invalidate_frame_snapshot();
void reset_screen_effects();
void show_join_hint();
void frame_begin(void *);
void update_screen_effects();
int compose(uint32_t *out, int width, int height, int native_x0, const uint32_t *native, void *context);
bool in_title(const uint8_t *ram);
bool game_over_menu(const uint8_t *ram);
int player2_character();
std::array<uint32_t, 32 * 32> character_portrait(int index, bool peace);

} // namespace smb3::host
