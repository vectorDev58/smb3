#pragma once
// Simultaneous two-player co-op. The ROM has one player per level, so the partner's player
// variables live here and are swapped into RAM to run the ROM's own Player_Update with
// controller 2, right after the lead's. Each object meets whichever player is nearer, so
// stomps, kicks, power-ups and damage use the original object code. The player in RAM leads:
// the camera follows it, and a partner who takes a pipe or door, grabs the goal or outlives
// the lead becomes the lead. As in Super Mario Bros. Wonder, a defeated player is a ghost the
// lead can touch for a few seconds, and then floats back in a bubble, as does one left behind.

#include <array>
#include <cstddef>
#include <cstdint>

namespace smb3 {
// Per-player RAM from Southbird's disassembly. Pad_Holding and Pad_Input come first.
// Player_Bounce, Player_BounceDir and Player_BounceObj ($57C-$57E) stay shared: they hand a bumped
// block to the object that bounces it and releases its item, whoever hit it. So does Player_PartDetEn ($58B):
// the spike-ceiling room sets it for its floor, which both players and the objects stand on.
inline constexpr uint16_t CoopRam[] = {
    0x17, 0x18, 0x75, 0x87, 0x90, 0xa2, 0xab, 0xb4, 0xbd, 0xcf, 0xd8, 0xe6, 0xe7, 0xe8, 0xec, 0xed, 0xee, 0xef,
    0xf0, 0xf1, 0x3dd, 0x41f, 0x420, 0x511, 0x512, 0x513, 0x515, 0x517, 0x544, 0x545, 0x546, 0x54f, 0x550,
    0x551, 0x552, 0x553, 0x554, 0x555, 0x556, 0x557, 0x558, 0x559, 0x569, 0x56b, 0x56c, 0x56d, 0x56e, 0x56f,
    0x570, 0x573, 0x574, 0x575, 0x576, 0x577, 0x578, 0x579, 0x57a, 0x57b, 0x583, 0x585,
    0x587, 0x588, 0x589, 0x58a, 0x58c, 0x58d, 0x6a4, 0x6a5, 0x6b6, 0x74d, 0x75f};
constexpr size_t CoopRamSize = sizeof CoopRam / sizeof CoopRam[0];

enum CoopIndex { PadHolding = 0, PadInput = 1, XHi = 2, YHi = 3, X = 4, Y = 5, SpriteY = 7, XVel = 8, YVel = 9,
                 Suit = 15, Flip = 17, Dying = 19, AboveTop = 28, FlashInv = 34 };
static_assert(CoopRam[XHi] == 0x75 && CoopRam[Y] == 0xa2 && CoopRam[SpriteY] == 0xb4 && CoopRam[Suit] == 0xed &&
              CoopRam[Flip] == 0xef && CoopRam[Dying] == 0xf1 && CoopRam[AboveTop] == 0x544 &&
              CoopRam[FlashInv] == 0x552, "CoopIndex must match CoopRam");
enum class CoopPass : uint8_t { Idle, Lead, Partner };

struct CoopState { // Saved in save states as raw bytes: keep it trivially copyable.
    uint8_t enabled = 0, present = 0, partner_is_p1 = 0, bubble = 0, buttons = 0, previous = 0;
    uint8_t lead_died = 0, partner_died = 0, swapped = 0, pressed = 0;
    uint16_t ghost = 0; // Frames left as a ghost
    int away_x = 0, away_y = 0; // World centre of the ghost or bubble
    CoopPass pass = CoopPass::Idle;
    std::array<uint8_t, CoopRamSize> partner{};
    std::array<uint8_t, 24> sprites{}, saved_sprites{};
    std::array<uint8_t, 6> banks{}, saved_banks{};
    uint8_t saved_event = 0, transitions = 0;
    std::array<uint8_t, 3> saved_palette{};
    int scroll_x = 0, scroll_y = 0;
    uint8_t pan = 0; // The camera is on its way to a new lead.
    uint8_t starting_copy = 0xff; // Object slot whose turn starts a second power-up
    std::array<uint8_t, 8> owner{}; // Per object slot: player 1 or 2, who alone can take that power-up
};

extern CoopState coop;
extern const uint8_t *coop_palettes; // PowerUp_Palettes in the ROM: 8 rows of 4 colors.

// tools/verify_widescreen.py reads these from save states.
static_assert(offsetof(CoopState, enabled) == 0 && offsetof(CoopState, present) == 1 && offsetof(CoopState, partner_is_p1) == 2 &&
              offsetof(CoopState, bubble) == 3 && offsetof(CoopState, buttons) == 4 &&
              offsetof(CoopState, ghost) == 10 && offsetof(CoopState, partner) == 21 && CoopRam[X] == 0x90,
              "Update coop_state()");

inline int coop_x(const uint8_t *player) { return player[XHi] * 256 + player[X]; }
inline bool coop_in_level(const uint8_t *ram) {
    return coop.enabled && ram[0x70a] > 0 && ram[0x70a] < 15 && ram[0x101] != 0x20;
}
inline bool coop_partner_active() { return coop.present && !coop.ghost && !coop.bubble; }

int coop_player_update(const uint8_t *ram, uint16_t site);
int coop_player_done(const uint8_t *ram);
int coop_throw(const uint8_t *ram);
int coop_scrolling(const uint8_t *ram);
int coop_die(const uint8_t *ram);
bool coop_spare_partner();
int coop_platform(const uint8_t *ram, uint16_t site);
int coop_map_item(const uint8_t *ram);
int coop_skip_mushroom(const uint8_t *ram, bool block);
void coop_object_begin(const uint8_t *ram);
void coop_special_begin(const uint8_t *ram);
void coop_object_end(const uint8_t *ram);
void coop_frame_end(const uint8_t *ram);
int coop_save(uint8_t *buffer, int capacity);
int coop_load(const uint8_t *buffer, int length);

} // namespace smb3
