#include "pixels.h"
#include "characters.h"
#include "art.h"
#include "audio.h"
#include "frontend.h"
#include "compose.h"
#include "ui_language.h"
#include "settings.h"
#include "sound_driver.h"
#include "ui_host.h"
#include "cyc_core.h"
#include "cyc_host_extras.h"
#include "cyc_mod.h"
#include "cyc_render.h"
#include "cyc_run.h"
#include "cyc_video.h"
#include "actors.h"
#include "coop.h"
#include "mod_savestate.h"
#include "mod_function_hooks.h"
#include <cstdio>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>

#ifdef CYC_WITH_SDL
#include <SDL.h>
#endif
#ifdef CYC_WITH_RECOMP_UI
#include "campaign.h"
#include "imgui.h"
#include "recomp_runtime_ui.h"
#include "cyc_state.h"
#include "cyc_ui.h"
#include "cyc_state_ui.h"
#include "practice.h"
#include "window.h"
#include <memory>
extern "C" RecompRuntimeUi *cyc_ui_runtime(void);
#endif

namespace smb3::host {
using smb3::Image;
using smb3::Characters;
using smb3::art_available;
using smb3::available_characters;
using smb3::executable_directory;
using smb3::export_assets;
using smb3::load_local_art;
using smb3::read_file;
using smb3::settings;
#ifdef CYC_WITH_RECOMP_UI
void read_campaign_save_info();
void release_pause();
#endif
std::string requested_level; // --level: automated tests start in this practice level.
#ifdef CYC_WITH_RECOMP_UI
constexpr uint16_t VBlankTick = 0x10;
constexpr uint16_t CommonWait = 0x96fb, TitleWait = 0xa81c;
uint16_t paused_wait = 0;
Image paused_picture, title_picture;
int title_native_origin = 0;
std::array<uint8_t, 2> paused_buttons{};
#endif
std::filesystem::path game_directory; // Beside the executable.
std::vector<uint8_t> rom;
#ifdef CYC_WITH_RECOMP_UI
constexpr int PracticeWing = 7, PracticeStar = 8;
struct PracticeState {
    std::unique_ptr<uint8_t, decltype(&std::free)> data{nullptr, std::free};
    size_t size = 0;

    bool capture() {
        uint8_t *blob = nullptr;
        char error[256]{};
        if (!cyc_state_save(&blob, &size, error, sizeof error)) {
            std::fprintf(stderr, "Practice: %s\n", error);
            return false;
        }
        data.reset(blob);
        return true;
    }

    bool restore() const {
        char error[256]{};
        if (data && smb3_ui_restore(data.get(), size, error, sizeof error)) return true;
        std::fprintf(stderr, "Practice: %s\n", *error ? error : "state unavailable");
        return false;
    }
};
smb3::PracticeLevels practice_levels;
PracticeState practice_boot, practice_campaign;
smb3::FrontendFlow campaign_frontend;
const smb3::PracticeLevel *practice_target = nullptr;
std::optional<smb3::CampaignProgress> pending_campaign;
int practice_warp_power = 0, practice_warp_suit = 0, practice_warp_lives = -1;
const char *practice_error = "";

int practice_start_world(uint16_t) {
    if (practice_target) cyc_mod_poke(0x727, practice_target->world); // World_Num
    if (pending_campaign) cyc_mod_poke(0x727, pending_campaign->world);
    return 0;
}

int campaign_restore_map(uint16_t) {
    // Map_Init has run and the game has cleared the completion bits. The ROM draws the map next.
    if (pending_campaign) {
        smb3::restore_campaign_progress(*pending_campaign);
        pending_campaign.reset();
    }
    return 0;
}

int practice_enter_level(uint16_t) {
    const auto *ram = cyc_cpu_ram();
    if (!practice_target || ram[0x729] != 0x0d || ram[0x727] != practice_target->world) return 0;
    const auto &level = *practice_target;
    const int player = ram[0x726] & 1;
    const int page = level.screen_column >> 4;
    cyc_mod_poke(0x75 + player, level.y);                        // World_Map_Y
    cyc_mod_poke(0x77 + player, page);                           // World_Map_XHi
    cyc_mod_poke(0x79 + player, (level.screen_column & 15) * 16); // World_Map_X
    cyc_mod_poke(0x12, page);                                   // Horz_Scroll_Hi for map return
    cyc_mod_poke(0xfd, 0);                                      // Horz_Scroll
    cyc_mod_poke(0x598, level.world == 7 && page == 2);           // World_8_Dark
    cyc_mod_poke(0x1e, level.entry);                            // Map_EnterViaID
    cyc_mod_poke(0x746 + player, practice_warp_suit);            // World_Map_Power
    cyc_mod_poke(0x3f3, practice_warp_power == PracticeWing ? 8 : practice_warp_suit);
    cyc_mod_poke(0x3f2, practice_warp_power == PracticeStar);    // Map_Starman
    if (practice_warp_lives >= 0) cyc_mod_poke(0x736 + player, practice_warp_lives);
    // Run the normal map exit after its operation dispatch has already finished for this frame.
    cyc_mod_poke(0x729, 0x10);
    practice_target = nullptr;
    return 0;
}
#endif

using smb3::audio_effects_begin;
using smb3::audio_music_begin;
using smb3::audio_update_end;

int actor_visibility(uint16_t) { return smb3::wide_visibility(cyc_cpu_ram(), true); }
int actor_spawning(uint16_t) {
    smb3::spawn_visible_actors(cyc_cpu_ram(), true);
    return 0;
}
int projectile_origin(uint16_t) { return smb3::projectile_origin(cyc_cpu_ram(), true); }
int update_projectile(uint16_t site) {
    smb3::coop_special_begin(cyc_cpu_ram()); // Undone after the object's turn by smb3.coop-special-done.
    return smb3::update_projectile(cyc_cpu_ram(), site, true);
}
int projectile_hit(uint16_t) { return smb3::projectile_hit(cyc_cpu_ram()); }
int update_player_projectile(uint16_t site) { return smb3::update_projectile(cyc_cpu_ram(), site, true, true); }
int player_projectile_hit(uint16_t) { return smb3::player_projectile_hit(cyc_cpu_ram()); }
int update_cannon(uint16_t site) { return smb3::update_cannon(cyc_cpu_ram(), site, true); }
int cannon_smoke_spawn(uint16_t) { return smb3::cannon_smoke_spawn(cyc_cpu_ram()); }
int cannon_smoke_drawn(uint16_t) { return smb3::cannon_smoke_drawn(cyc_cpu_ram()); }
int actor_draw_start(uint16_t) {
    smb3::coop_object_begin(cyc_cpu_ram());
    return smb3::actor_drawing(cyc_cpu_ram(), true, true);
}
int actor_draw_end(uint16_t) {
    const int handled = smb3::actor_drawing(cyc_cpu_ram(), true, false);
    smb3::coop_object_end(cyc_cpu_ram());
    smb3::capture_actor_above(cyc_cpu_ram());
    return handled;
}
int coop_player_hook(uint16_t site) { return smb3::coop_player_update(cyc_cpu_ram(), site); }
int coop_player_done_hook(uint16_t) { return smb3::coop_player_done(cyc_cpu_ram()); }
int coop_scrolling_hook(uint16_t) { return smb3::coop_scrolling(cyc_cpu_ram()); }
int coop_die_hook(uint16_t) { return smb3::coop_die(cyc_cpu_ram()); }
int coop_throw_hook(uint16_t) { return smb3::coop_throw(cyc_cpu_ram()); }
int coop_special_done_hook(uint16_t) { smb3::coop_object_end(cyc_cpu_ram()); return 0; }
int coop_block_power_up_hook(uint16_t) { return smb3::coop_skip_mushroom(cyc_cpu_ram(), true); }
int coop_take_power_up_hook(uint16_t) { return smb3::coop_skip_mushroom(cyc_cpu_ram(), false); }
int coop_platform_hook(uint16_t site) { return smb3::coop_platform(cyc_cpu_ram(), site); }
int coop_map_item_hook(uint16_t) { return smb3::coop_map_item(cyc_cpu_ram()); }
int actor_keep_visible(uint16_t) { return smb3::keep_visible_actor(cyc_cpu_ram(), true); }
int remember_collision_box(uint16_t) { return smb3::remember_collision_box(cyc_cpu_ram(), true); }
int intersect_world_boxes(uint16_t site) { return smb3::intersect_world_boxes(cyc_cpu_ram(), site, true); }
int shell_block_boundary(uint16_t) { return smb3::shell_block_boundary(cyc_cpu_ram(), true); }
int fire_snake_tail_boundary(uint16_t) { return smb3::fire_snake_tail_boundary(cyc_cpu_ram(), true); }
int ball_platform_visibility(uint16_t site) { return smb3::ball_platform_visibility(cyc_cpu_ram(), site, true); }
int ball_platform_contact(uint16_t) { return smb3::ball_platform_contact(cyc_cpu_ram(), true); }
int player_crush_boundary(uint16_t) {
    return smb3::coop_spare_partner() ? 0 : smb3::player_crush_boundary(cyc_cpu_ram(), true);
}
int player_window_boundary(uint16_t) { return smb3::player_window_boundary(cyc_cpu_ram(), true); }
int autoscroll_player(uint16_t) { return smb3::autoscroll_player(cyc_cpu_ram(), true); }

struct FunctionHook {
    const char *id;
    uint16_t address;
    NESModFunctionEntryCallback callback;
};

constexpr FunctionHook FunctionHooks[] = {
#include "hook_callbacks.inc"
};

const bool HooksRegistered = [] {
    for (const auto &hook : FunctionHooks)
        if (!nes_mod_register_function_entry_plugin(hook.id, hook.address, hook.callback)) return false;
    return nes_mod_register_savestate_hook("smb3.coop", smb3::coop_save, smb3::coop_load) &&
        nes_mod_register_savestate_hook("smb3.audio-routing", smb3_audio_save_routing, smb3_audio_load_routing) &&
        nes_mod_register_savestate_validator("smb3.audio-routing", smb3_audio_validate_routing) &&
        smb3::register_music_state();
}();

void state_loaded(void *) {
#ifdef CYC_WITH_RECOMP_UI
    release_pause();
    paused_buttons = {};
#endif
    frontend.loaded();
#ifdef CYC_WITH_RECOMP_UI
    practice_target = nullptr;
    pending_campaign.reset();
#endif
    invalidate_frame_snapshot();
    smb3::extra_sprites = {};
    smb3::displayed_extra_sprites = {};
    smb3::top_sprites.clear();
    smb3::displayed_top_sprites.clear();
    smb3::drawing_actor = -1;
    reset_screen_effects();
    smb3::coop.pass = smb3::CoopPass::Idle; // States are taken between frames.
    smb3::coop.swapped = 0;
}

bool option(void *, const char *name, const char *value) {
    if (!std::strcmp(name, "--music-volume")) return smb3::parse_bounded_integer(value, 0, 100, settings.music_volume);
    if (!std::strcmp(name, "--effects-volume")) return smb3::parse_bounded_integer(value, 0, 100, settings.effects_volume);
    if (!std::strcmp(name, "--export-assets")) std::exit(export_assets(value) ? 0 : 1);
    if (!std::strcmp(name, "--install-assets"))
        std::exit(smb3_install_assets(value) ? 0 : 1);
    if (!std::strcmp(name, "--skip-selection")) { frontend.loaded(); return true; }
    if (!std::strcmp(name, "--coop")) { smb3::coop.enabled = 1; return true; }
    if (!std::strcmp(name, "--level")) { requested_level = value; return true; }
    if (!std::strcmp(name, "--character") || !std::strcmp(name, "--partner")) {
        for (int i = 0; i < 4; ++i) {
            std::string candidate = Characters[i];
            for (char &letter : candidate) letter = static_cast<char>(std::tolower(static_cast<unsigned char>(letter)));
            if (candidate != value) continue;
            load_local_art();
            if (i >= available_characters()) {
                std::fprintf(stderr, "%s needs the resource packs described in README.md.\n", Characters[i]);
                return false;
            }
            (std::strcmp(name, "--partner") ? settings.character : settings.partner) = i;
            return true;
        }
    }
    if (!std::strcmp(name, "--graphics")) {
        if (!std::strcmp(value, "classic")) { settings.enhanced = 0; return true; }
        if (!std::strcmp(value, "remastered")) { settings.enhanced = 1; return true; }
    }
    if (!std::strcmp(name, "--hud")) {
        static constexpr const char *styles[] = {"classic", "panels", "floating"};
        for (int style = 0; style < 3; ++style)
            if (!std::strcmp(value, styles[style])) { settings.hud = style; return true; }
    }
    if (!std::strcmp(name, "--aspect")) {
        if (!std::strcmp(value, "native")) return smb3::set_view(nullptr, 0);
        if (!std::strcmp(value, "16:9")) return smb3::set_view(nullptr, 1);
        if (!std::strcmp(value, "fit")) return smb3::set_view(nullptr, 2);
    }
    return false;
}

// banks: PatTable_BankSel's six registers, by default those of the frame shown.
#ifdef CYC_WITH_RECOMP_UI
Image current_picture() {
    int width, height;
    const auto *pixels = cyc_render_present(&width, &height);
    return {width, height, std::vector<uint32_t>(pixels, pixels + width * height)};
}

uint8_t pause_vblank_read(uint16_t pc, uint16_t address, uint8_t value) {
    return pc == paused_wait && address == VBlankTick ? 0 : value;
}

void hold_pause() {
    paused_picture = current_picture();
    CycCpuState cpu{};
    cyc_cpu_state(&cpu);
    // Hold the main thread at its ordinary VBlank wait. NMI still calls the ROM sound driver.
    for (uint16_t wait : {CommonWait, TitleWait}) {
        if ((cpu.pc == wait || cpu.pc == wait + 2) && cyc_mod_peek(wait) == 0xa5 &&
            cyc_mod_peek(wait + 1) == VBlankTick && cyc_mod_peek(wait + 2) == 0x10 &&
            cyc_mod_peek(wait + 3) == 0xfc) {
            paused_wait = wait;
            cyc_mod_set_ram_read_hook(pause_vblank_read);
            break;
        }
    }
    cyc_render_frame_done();
}

void release_pause() {
    if (paused_wait) cyc_mod_set_ram_read_hook(nullptr);
    paused_wait = 0;
    paused_picture = {};
    cyc_render_frame_done();
}

void filter_pause_audio(void *, int16_t *samples, size_t count) {
    static float filtered = 0, wet = 0;
    const float target = paused_wait ? 1.f : 0.f;
    for (size_t i = 0; i < count; ++i) {
        filtered += .10f * (samples[i] - filtered);
        wet += .003f * (target - wet);
        samples[i] = static_cast<int16_t>(samples[i] * (1.f - wet) + filtered * .65f * wet);
    }
}
#endif

void power_on(void *) {
    smb3_audio_reset_routing();
    smb3::reset_music_driver();
    invalidate_frame_snapshot();
#ifdef CYC_WITH_RECOMP_UI
    release_pause();
    title_picture = {};
    paused_buttons = {};
#endif
#ifdef SMB3_RUNTIME_ROM
    cyc_run_native = false;
#endif
    smb3::set_view(nullptr, settings.view);
    for (const auto &hook : FunctionHooks) nes_mod_set_function_hook_enabled(hook.id, 1);
    smb3::extra_sprites = {};
    smb3::displayed_extra_sprites = {};
    smb3::top_sprites.clear();
    smb3::displayed_top_sprites.clear();
    smb3::drawing_actor = -1;
    cyc_render_set_compositor(compose, nullptr);
    cyc_render_set_stock_compositing(true);
    cyc_render_capture_background(true);
    rom.resize(cyc_mod_copy_cart_payload(nullptr, 0));
    if (!rom.empty()) cyc_mod_copy_cart_payload(rom.data(), rom.size());
    smb3::coop_palettes = rom.size() == 393216 ? rom.data() + 0x10529 : nullptr; // PowerUp_Palettes
    smb3::coop.pass = smb3::CoopPass::Idle;
    smb3::coop.swapped = 0;
#ifdef CYC_WITH_RECOMP_UI
    pending_campaign.reset();
    practice_target = nullptr;
    practice_levels = smb3::practice_levels(rom);
    for (const auto &levels : practice_levels)
        for (const auto &level : levels)
            if (requested_level == (level.number ? level.label(false) : std::to_string(level.world + 1) + "-" + level.label(false)))
                practice_target = &level;
    if (!requested_level.empty() && !practice_target)
        std::fprintf(stderr, "SMB3 Remastered: there is no level %s\n", requested_level.c_str());
    practice_campaign.data.reset();
    practice_boot.data.reset();
    practice_boot.capture();
#endif
    prepare_player_portrait();
    game_directory = executable_directory();
    load_local_art();
#ifdef CYC_WITH_RECOMP_UI
    read_campaign_save_info();
#endif
    if (settings.character >= available_characters()) settings.character = 0;
    const bool local_art = art_available();
    std::fprintf(stderr, "SMB3 Remastered: %s; character %s; local art %s\n",
                 settings.enhanced ? "on" : "classic", Characters[settings.character],
                 local_art ? "available" : "not installed (ROM)");
}

#ifdef CYC_WITH_RECOMP_UI
bool practice_in_level() {
    const auto *ram = cyc_cpu_ram();
    return frontend.started && ram[0x101] != 0x20 && ram[0x70a] > 0 && ram[0x70a] < 15 &&
        ram[0xeb] && !ram[0xf1] && !ram[0x14] && !ram[0x559] && !ram[0x571];
}

bool practice_on_map() {
    const auto *ram = cyc_cpu_ram();
    return frontend.started && ram[0x101] != 0x20 && !ram[0x70a] && ram[0x729] == 0x0d;
}

bool practice_checkpoint() {
    if (practice_campaign.data) return true;
    if (!practice_campaign.capture()) {
        practice_error = smb3_text("Could not save the campaign checkpoint.", "No se pudo guardar el punto de regreso.");
        return false;
    }
    campaign_frontend = frontend;
    campaign_frontend.screen = frontend.settings_return == smb3::Screen::Pause
        ? smb3::Screen::Playing : frontend.settings_return;
    return true;
}

void practice_resume() {
    release_pause();
    recomp_runtime_ui_close(cyc_ui_runtime());
    frontend_screen(smb3::Screen::Playing);
}

void practice_apply_power(int power) {
    if (!practice_checkpoint()) return;
    if (power == PracticeStar) {
        cyc_mod_poke(0x553, 0xe0); // Player_StarInv
        cyc_mod_poke(0x4f5, 0x0a); // Sound_QMusic2: invincibility
    } else {
        const bool wing = power == PracticeWing;
        const int suit = wing ? 3 : power;
        cyc_mod_poke(0x578, suit + 1); // Player_QueueSuit
        if (suit != 5) cyc_mod_poke(0x57a, 0); // Player_Statue
        if (wing || cyc_cpu_ram()[0x56e] == 0xff) {
            cyc_mod_poke(0x3dd, wing ? 0x7f : 0); // Player_Power
            cyc_mod_poke(0x56e, wing ? 0xff : 0); // Player_FlyTime
        }
    }
    practice_resume();
}

void practice_give_lives() {
    if (!practice_checkpoint()) return;
    cyc_mod_poke(0x736 + (cyc_cpu_ram()[0x726] & 1), 99);
    practice_resume();
}

void practice_warp(const smb3::PracticeLevel &level, int power) {
    const bool first_test = !practice_campaign.data;
    if (!practice_checkpoint()) return;
    const auto *ram = cyc_cpu_ram();
    const int player = ram[0x726] & 1;
    const bool in_level = practice_in_level(), on_map = practice_on_map();
    const int suit = in_level ? ram[0xed] : on_map ? ram[0x746 + player] : 0;
    const int lives = in_level || on_map ? ram[0x736 + player] : -1;
    if (!practice_boot.restore()) {
        if (first_test) practice_campaign.data.reset();
        practice_error = smb3_text("Could not start the practice level.", "No se pudo iniciar el nivel de prueba.");
        return;
    }
    cyc_state_ui_reset();
    practice_target = &level;
    practice_warp_power = power;
    practice_warp_suit = power == PracticeWing ? 3 : power == PracticeStar ? std::min(suit, 6) : power;
    practice_warp_lives = lives >= 0 && lives <= 99 ? lives : -1;
    frontend.started = false;
    frontend.players = 1;
    frontend.play();
    practice_resume();
}

void practice_restore_campaign() {
    if (!practice_campaign.restore()) {
        practice_error = smb3_text("Could not restore the campaign checkpoint.", "No se pudo recuperar el punto de regreso.");
        return;
    }
    practice_campaign.data.reset();
    cyc_state_ui_reset();
    recomp_runtime_ui_close(cyc_ui_runtime());
    frontend = campaign_frontend;
    frontend_screen(campaign_frontend.screen);
}

const char *const Styles[] = {"Classic NES", "Remastered"};
const char *const HudStyles[] = {"Classic", "Remastered", "Floating"};
const char *const StarStyles[] = {"Classic", "Rainbow"};
const char *const Languages[] = {"English", "Español"};
const RecompRuntimeUiItem MenuItems[] = {
    {"smb3.music_volume", "Audio", "Music volume", "Set the volume of the music.",
     RECOMP_RUNTIME_UI_INT, 0, 100, 5, nullptr, 0, nullptr},
    {"smb3.effects_volume", "Audio", "Sound effects volume", "Set the volume of the sound effects.",
     RECOMP_RUNTIME_UI_INT, 0, 100, 5, nullptr, 0, nullptr},
    {"smb3.language", "System", "Language", "Choose the language of the menus.",
     RECOMP_RUNTIME_UI_CHOICE, 0, 1, 1, Languages, 2, nullptr},
    {"smb3.home", "Remastered", "Main menu", "Return to the title screen without ending the session.",
     RECOMP_RUNTIME_UI_ACTION, 0, 0, 0, nullptr, 0, nullptr},
    {"smb3.character", "Remastered", "Characters", "Open character selection.",
     RECOMP_RUNTIME_UI_ACTION, 0, 0, 0, nullptr, 0, nullptr},
    {"smb3.graphics", "Remastered", "Visual style", "Classic NES art keeps the widescreen view and every option below.",
     RECOMP_RUNTIME_UI_CHOICE, 0, 1, 1, Styles, 2, nullptr},
    {"smb3.shadows", "Remastered", "Shadows", "Show scenery and character shadows.",
     RECOMP_RUNTIME_UI_BOOL, 0, 1, 1, nullptr, 0, nullptr},
    {"smb3.particles", "Remastered", "Background particles", "Snow, embers, bubbles and wind over the scenery.",
     RECOMP_RUNTIME_UI_BOOL, 0, 1, 1, nullptr, 0, nullptr},
    {"smb3.parallax", "Remastered", "Parallax", "Far scenery scrolls slower than the ground.",
     RECOMP_RUNTIME_UI_BOOL, 0, 1, 1, nullptr, 0, nullptr},
    {"smb3.hud", "Remastered", "HUD", "The NES status bar, split panels at the screen edges, or panels over the whole picture.",
     RECOMP_RUNTIME_UI_CHOICE, 0, 2, 1, HudStyles, 3, nullptr},
    {"smb3.star", "Remastered", "Star effect", "Colors of the player during star power.",
     RECOMP_RUNTIME_UI_CHOICE, 0, 1, 1, StarStyles, 2, nullptr},
    {"smb3.practice", "Practice", "Tools", "Test powers, lives, and levels.",
     RECOMP_RUNTIME_UI_ACTION, 0, 0, 0, nullptr, 0, nullptr},
};
int menu_get(void *, const RecompRuntimeUiItem *item, int *value) {
    if (!std::strcmp(item->key, "smb3.language")) *value = settings.spanish_ui;
    else if (!std::strcmp(item->key, "smb3.graphics")) *value = settings.enhanced;
    else if (!std::strcmp(item->key, "smb3.shadows")) *value = settings.shadows;
    else if (!std::strcmp(item->key, "smb3.particles")) *value = settings.particles;
    else if (!std::strcmp(item->key, "smb3.parallax")) *value = settings.parallax;
    else if (!std::strcmp(item->key, "smb3.hud")) *value = settings.hud;
    else if (!std::strcmp(item->key, "smb3.star")) *value = settings.rainbow_star;
    else if (!std::strcmp(item->key, "smb3.music_volume")) *value = settings.music_volume;
    else if (!std::strcmp(item->key, "smb3.effects_volume")) *value = settings.effects_volume;
    else return 0;
    return 1;
}
int menu_set(void *, const RecompRuntimeUiItem *item, int value) {
    if (value < item->minimum || value > item->maximum) return 0;
    if (!std::strcmp(item->key, "smb3.music_volume")) {
        settings.music_volume = value;
        return 1;
    }
    if (!std::strcmp(item->key, "smb3.effects_volume")) {
        settings.effects_volume = value;
        return 1;
    }
    if (!std::strcmp(item->key, "smb3.language")) {
        settings.spanish_ui = value == 1;
        return 1;
    }
    if (!std::strcmp(item->key, "smb3.graphics")) settings.enhanced = value;
    else if (!std::strcmp(item->key, "smb3.shadows")) settings.shadows = value;
    else if (!std::strcmp(item->key, "smb3.particles")) settings.particles = value;
    else if (!std::strcmp(item->key, "smb3.parallax")) settings.parallax = value;
    else if (!std::strcmp(item->key, "smb3.hud")) settings.hud = value;
    else if (!std::strcmp(item->key, "smb3.star")) settings.rainbow_star = value;
    else return 0;
    cyc_render_frame_done();
    return 1;
}
int menu_action(void *, const RecompRuntimeUiItem *item) {
    if (!std::strcmp(item->key, "smb3.character")) {
        frontend_characters(smb3::Screen::Settings, false);
        return 1;
    }
    if (!std::strcmp(item->key, "smb3.practice")) {
        frontend_screen(smb3::Screen::Practice);
        return 1;
    }
    if (std::strcmp(item->key, "smb3.home")) return 0;
    release_pause();
    frontend_screen(smb3::Screen::Main);
    return 1;
}
const RecompRuntimeUiCallbacks MenuCallbacks = [] {
    RecompRuntimeUiCallbacks callbacks{};
    callbacks.get_value = menu_get;
    callbacks.set_value = menu_set;
    callbacks.run_action = menu_action;
    return callbacks;
}();

// SMB3 has no save. Like SMB1 Remastered's campaign file, arriving on the world map writes a
// resume point beside the executable; the title then offers Continue and New game.
int campaign_save_world = -1; // 0-based world of the saved campaign, or -1 when there is none.
int campaign_save_players = 1, map_frames = 0;

std::filesystem::path campaign_save_path() { return game_directory / "saves" / "campaign.cycstate"; }
std::filesystem::path campaign_progress_path() { return campaign_save_path().replace_extension(".progress"); }

void read_campaign_save_info() {
    campaign_save_world = -1;
    if (const auto progress = smb3::read_campaign_progress(campaign_progress_path())) {
        campaign_save_world = progress->world;
        campaign_save_players = progress->players;
        return;
    }
    std::ifstream info(campaign_save_path().replace_extension(".ini"));
    std::string line;
    int world = -1, players = 1;
    while (std::getline(info, line)) {
        if (!line.compare(0, 6, "World=")) smb3::parse_bounded_integer(line.c_str() + 6, 0, 7, world);
        if (!line.compare(0, 8, "Players=")) smb3::parse_bounded_integer(line.c_str() + 8, 1, 3, players); // 3: co-op
    }
    std::error_code error;
    if (world >= 0 && std::filesystem::is_regular_file(campaign_save_path(), error)) {
        campaign_save_world = world;
        campaign_save_players = players;
    }
}

void autosave_campaign() {
    const bool on_map = frontend.started && practice_on_map() && !practice_campaign.data && !practice_target;
    if (!on_map || !cyc_host_saves_enabled() || game_directory.empty()) { map_frames = 0; return; }
    if (++map_frames != 45) return; // Once per visit, after the map has settled.
    const int world = cyc_cpu_ram()[0x727]; // Keep the last checkpoint while visiting the Warp Zone.
    if (world > 7) return;
    const int players = smb3::coop.enabled ? 3 : frontend.players;
    PracticeState state;
    state.capture();
    const auto progress = smb3::capture_campaign_progress(players, state.data.get(), state.size);
    if (!smb3::write_campaign_file(campaign_progress_path(), &progress, sizeof progress)) {
        std::fprintf(stderr, "SMB3 Remastered: could not write campaign progress\n");
        return;
    }
    campaign_save_world = world;
    campaign_save_players = players;
    if (!state.data) return;
    const std::string info = "World=" + std::to_string(world) + "\nPlayers=" + std::to_string(players) + "\n";
    if (!smb3::write_campaign_file(campaign_save_path(), state.data.get(), state.size) ||
        !smb3::write_campaign_file(campaign_save_path().replace_extension(".ini"), info.data(), info.size()))
        std::fprintf(stderr, "SMB3 Remastered: could not write the exact campaign checkpoint\n");
}

bool load_campaign_save() {
    const auto progress = smb3::read_campaign_progress(campaign_progress_path());
    const auto data = read_file(campaign_save_path(), 64 * 1024 * 1024);
    char error[256]{};
    const bool matching = !data.empty() &&
        (!progress || smb3::campaign_checkpoint_matches(*progress, data.data(), data.size()));
    const bool exact = matching && smb3_ui_restore_campaign(data.data(), data.size(), error, sizeof error);
    if (!exact && (!progress || !practice_boot.restore())) {
        std::fprintf(stderr, "SMB3 Remastered: %s\n", *error ? error : "campaign save unavailable");
        return false;
    }
    practice_campaign.data.reset();
    cyc_state_ui_reset();
    const int players = progress ? progress->players : campaign_save_players;
    frontend.players = players == 3 ? 1 : players;
    if (exact) smb3::coop.enabled = 0; // Player 2 joins again with Select (smb3_coop_join).
    else {
        smb3::coop = {};
        pending_campaign = progress;
        frontend.started = false;
        frontend.play();
        std::fprintf(stderr, "SMB3 Remastered: restored portable campaign progress\n");
    }
    return true;
}

bool restart_campaign() {
    practice_campaign.data.reset();
    if (!practice_boot.restore()) return false;
    cyc_state_ui_reset();
    frontend.started = false;
    return true;
}

bool practice_has_checkpoint() { return bool(practice_campaign.data); }
bool practice_has_boot_state() { return bool(practice_boot.data); }

#endif

void frontend_input(void *, uint8_t buttons[2]) {
    if (smb3::coop.enabled) {
        // In a level the ROM reads controller 1 for the player in RAM; the other controller drives the
        // partner. The map and other screens have no partner: player 1 keeps controller 1 there, even
        // when player 2 left the level as the lead.
        if (smb3::coop.partner_is_p1 && smb3::coop_in_level(cyc_cpu_ram())) std::swap(buttons[0], buttons[1]);
        smb3::coop.buttons = !frontend.active || frontend.screen == smb3::Screen::Playing ? buttons[1] : 0;
        buttons[1] = 0;
    }
    // A confirms CONTINUE or END too, as it does in the remaster's menus.
    if (game_over_menu(cyc_cpu_ram()) && (buttons[0] & 0x80)) buttons[0] |= 0x10;
    if (!frontend.active) return;
    if (frontend.screen == smb3::Screen::Intro) {
        const auto *ram = cyc_cpu_ram();
        buttons[0] = frontend.intro_buttons(ram[0x101], ram[0xde]);
        buttons[1] = 0;
    } else if (frontend.screen != smb3::Screen::Playing) {
#ifdef CYC_WITH_RECOMP_UI
        if (paused_wait) paused_buttons = {buttons[0], buttons[1]};
#endif
        buttons[0] = buttons[1] = 0;
    } else if (frontend.start_tick >= 0) {
        const auto *ram = cyc_cpu_ram();
        buttons[0] = frontend.startup_buttons(ram[0x101], ram[0xde], ram[0x72b]);
        buttons[1] = 0;
    }
#ifdef CYC_WITH_RECOMP_UI
    else if (practice_target) buttons[0] = buttons[1] = 0;
    else for (size_t player = 0; player < paused_buttons.size(); ++player) {
        paused_buttons[player] &= buttons[player];
        buttons[player] &= ~paused_buttons[player];
    }
#endif
}
void frontend_frame_end(void *) {
    update_screen_effects();
    smb3::coop_frame_end(cyc_cpu_ram());
#ifdef CYC_WITH_RECOMP_UI
    // The wait can last longer than the ROM's eight-bit tick. Keep it negative until resume.
    if (paused_wait && cyc_cpu_ram()[VBlankTick] == 0x80) cyc_mod_poke(VBlankTick, 0xff);
    autosave_campaign(); // At a frame boundary, where a save state is complete.
#endif
    if (frontend.active && frontend.screen == smb3::Screen::Intro) {
        ++frontend.intro_tick;
        const auto *ram = cyc_cpu_ram();
        if (frontend.intro_tick < 60 || !in_title(ram)) return;
        // The last scenery event queues the native menu after the actors finish.
        const bool menu_queued = ram[0xde] == 1 && ram[0xee] == 9;
        if (!menu_queued && ram[0xde] != 3) return;
        if (!(cyc_render_line_mask(80) & 0x18)) return;
#ifdef CYC_WITH_RECOMP_UI
        title_picture = current_picture();
        title_native_origin = cyc_render_native_origin(title_picture.width);
        frontend_screen(smb3::Screen::Main);
        cyc_ui_set_toast(nullptr, nullptr);
#else
        frontend.screen = smb3::Screen::Main;
#endif
    }
}

const CycHostOption Options[] = {
    {"--music-volume", true, "Music volume, 0 to 100"},
    {"--effects-volume", true, "Sound effects volume, 0 to 100"},
    {"--character", true, "mario | luigi | toad | toadette (look)"},
    {"--graphics", true, "classic | remastered"},
    {"--aspect", true, "native | 16:9 | fit"},
    {"--hud", true, "classic | panels | floating"},
    {"--skip-selection", false, "Skip character selection (automated tests)"},
    {"--coop", false, "Two players at once: controller 2 controls the partner"},
    {"--partner", true, "mario | luigi | toad | toadette (player 2 in co-op)"},
    {"--level", true, "Start in a practice level, e.g. 1-4 or \"1-Airship\" (tests)"},
    {"--export-assets", true, "Write the converted art from resource_packs/ to DIR (tools/smb3.py assets)"},
    {"--install-assets", true, "Install ZIP (smb3-pc-assets.zip) as assets/ beside the executable"},
};

void begin_frame(void *context) {
    smb3_audio_set_volumes(settings.music_volume, settings.effects_volume);
    // The floating HUD lifts horizontal levels' playfield 48 rows: things above it are drawn there.
    const uint8_t *ram = cyc_cpu_ram();
    smb3::sprite_lift = settings.hud == smb3::HudFloating && ram[0x70a] > 0 && ram[0x70a] < 15 && !ram[0x3ef] ? 48 : 0;
    frame_begin(context);
}

CycHostExtras make_extras() {
    if (!HooksRegistered) { std::fprintf(stderr, "Could not register the SMB3 hooks.\n"); std::abort(); }
    CycHostExtras extras{};
    extras.view_modes = 7;
    extras.initial_fit_width = 426;
    extras.get_view_mode = smb3::view_mode;
    extras.set_view_mode = smb3::set_view;
    extras.load_setting = smb3::load_setting;
    extras.save_settings = smb3::save_settings;
    extras.power_on = power_on;
    extras.frame_begin = begin_frame;
    extras.frame_end = frontend_frame_end;
    extras.input = frontend_input;
    extras.state_loaded = state_loaded;
    extras.options = Options;
    extras.option_count = sizeof Options / sizeof Options[0];
    extras.option = option;
#ifdef CYC_WITH_RECOMP_UI
    extras.audio_mix = filter_pause_audio;
    extras.menu_items = MenuItems;
    extras.menu_item_count = sizeof MenuItems / sizeof MenuItems[0];
    extras.menu_callbacks = &MenuCallbacks;
    extras.ui_is_open = ui_open;
    extras.ui_render = ui_render;
#endif
    return extras;
}
}

extern "C" const CycHostExtras *cyc_host_extras(void) {
    static const CycHostExtras extras = smb3::host::make_extras();
    return &extras;
}

extern "C" bool smb3_coop_enabled(void) { return smb3::coop.enabled; }

#ifdef CYC_WITH_RECOMP_UI
// Player 2 pressed Select (src/ui_host.c): in a one-player game they join beside player 1, who keeps the
// lead, as in Super Mario Bros. Wonder. SMB3's own two-player game takes turns, so it stays as it is.
extern "C" void smb3_coop_join(void) {
    using smb3::host::frontend;
    if (frontend.players != 1 || (frontend.active && frontend.screen != smb3::Screen::Playing)) return;
    smb3::coop.enabled = 1;
    smb3::coop.partner_is_p1 = 0;
}

extern "C" void smb3_coop_join_hint(void) {
    using smb3::host::frontend;
    if (frontend.players == 1 && frontend.started && (!frontend.active || frontend.screen == smb3::Screen::Playing))
        smb3::host::show_join_hint();
}
#endif
