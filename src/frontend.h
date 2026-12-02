#pragma once

#include "frontend_flow.h"

#ifdef CYC_WITH_RECOMP_UI
#include "practice.h"
#endif

namespace smb3::host {

extern FrontendFlow frontend;

#ifdef CYC_WITH_RECOMP_UI
void frontend_screen(Screen screen);
void frontend_characters(Screen back, bool start_campaign, bool new_game = false);
bool ui_open(void *);
void ui_render(void *);

extern const char *practice_error;
extern PracticeLevels practice_levels;
extern int campaign_save_world;
extern uint16_t paused_wait;
extern std::array<uint8_t, 2> paused_buttons;

void hold_pause();
void release_pause();
bool practice_in_level();
bool practice_on_map();
bool practice_has_checkpoint();
bool practice_has_boot_state();
void practice_apply_power(int power);
void practice_give_lives();
void practice_warp(const PracticeLevel &level, int power);
void practice_restore_campaign();
bool load_campaign_save();
bool restart_campaign();
#endif

} // namespace smb3::host
