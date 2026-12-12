#pragma once
#include "pixels.h"
#include "cyc_core.h"
#include "cyc_mod.h"
#include "cyc_video.h"

namespace smb3 {
constexpr int NoWorldY = -65536;
struct ExtraSprite { int world_x = 0; uint8_t x = 0, y = 0xff, tile = 0; int world_y = NoWorldY; };
inline std::array<ExtraSprite, 64> extra_sprites{}, displayed_extra_sprites{};
// The floating HUD's picture goes on above the playfield for sprite_lift rows (src/compose.cpp sets it).
// The ROM hides an actor or enemy projectile up there. A rerun of its routine with the camera that much
// higher draws it, and its sprites in those rows are kept at world positions. The rerun is isolated: the
// machine forgets it, and our hooks do not run in it.
struct TopSprite { int world_x = 0, world_y = 0; uint8_t tile = 0, attributes = 0; };
inline int sprite_lift = 0;
inline std::vector<TopSprite> top_sprites, displayed_top_sprites;
inline std::array<uint8_t, 256> actor_sprites_before{};
inline std::array<uint8_t, 8> actor_specials_before{};
inline int drawing_actor = -1;
inline bool drawing_active = false;
inline int projectile_world = 0;
inline bool updating_projectile = false;
inline bool updating_player_projectile = false;
inline int collision_world = 0, collision_screen = 0;
constexpr uint16_t SpecialId = 0x7fc6;
constexpr int CannonSmokePageBias = 4, FirstCannonSmokeMode = CannonSmokePageBias - 1;
constexpr uint16_t BrickBustMode = 0x7f9a;
constexpr uint16_t SmokeWorldXLow = 0x7fa3, SmokeWorldYHigh = 0x7fa6, SmokeWorldYLow = 0x7fa9;
// Cart RAM persists in states. Preserve the low chest-history bits that the ROM reads.
inline unsigned projectile_bits(int start, int count, int replacement = -1) {
    unsigned value = 0;
    for (int i = 0; i < count; ++i) {
        const int bit = start + i;
        const uint16_t address = bit < 64 ? 0x7f25 + bit / 8 : 0x7f2e + (bit - 64) / 4;
        const unsigned mask = 1u << (bit < 64 ? bit % 8 : 4 + (bit - 64) % 4);
        const uint8_t current = cyc_mod_peek(address);
        if (current & mask) value |= 1u << i;
        if (replacement >= 0) {
            const uint8_t next = (replacement & (1u << i)) ? current | mask : current & ~mask;
            if (next != current) cyc_mod_poke(address, next);
        }
    }
    return value;
}
inline int projectile_high(int slot, int value = -1) {
    return projectile_bits(slot < 8 ? slot * 13 : 104 + (slot - 8) * 6, slot < 8 ? 5 : 4, value);
}
inline int projectile_tag(int slot, int value = -1) {
    return projectile_bits(slot < 8 ? slot * 13 + 5 : 108 + (slot - 8) * 6, slot < 8 ? 8 : 2, value);
}
inline bool wide_level(const uint8_t *ram, bool enabled) {
    return enabled && cyc_video_width() > 256 && ram[0x70a] > 0 && ram[0x70a] < 15 &&
           !ram[0x3ef];
}

inline int world_left(const uint8_t *ram) {
    const int camera = ram[0x12] * 256 + ram[0xfd];
    size_t size = 0;
    const uint8_t *cart = cyc_cart_ram(&size);
    return camera - level_origin(camera, cyc_video_width(), std::min<int>(ram[0x22] + 1, 15) * 256,
                                 goal_position(cart, size));
}

inline int keep_visible_actor(const uint8_t *ram, bool enabled) {
    if (!wide_level(ram, enabled)) return 0;
    CycModRegs registers{};
    cyc_mod_regs(&registers);
    const int slot = registers.x;
    if (slot >= 8 || ram[0x88 + slot] >= 2) return 0;
    const int x = ram[0x76 + slot] * 256 + ram[0x91 + slot];
    // Vertical clipping must not send a visible actor through the NES horizontal despawner.
    return x >= world_left(ram) - 48 && x < world_left(ram) + cyc_video_width() + 48;
}

inline int remember_collision_box(const uint8_t *ram, bool enabled) {
    if (!wide_level(ram, enabled) || cyc_mod_isolated()) return 0;
    CycModRegs registers{};
    cyc_mod_regs(&registers);
    if (registers.x < 8) {
        collision_world = ram[0x76 + registers.x] * 256 + ram[0x91 + registers.x];
        collision_screen = ram[0xac + registers.x];
    }
    return 0;
}

inline int intersect_world_boxes(const uint8_t *ram, uint16_t site, bool enabled) {
    if (!wide_level(ram, enabled) || cyc_mod_isolated()) return 0;
    CycModRegs registers{};
    cyc_mod_regs(&registers);
    if (registers.x >= 8) return 0;
    const int caller = cyc_mod_peek(0x100 | uint8_t(registers.s + 1)) |
                       (cyc_mod_peek(0x100 | uint8_t(registers.s + 2)) << 8);
    int world = collision_world, screen = collision_screen;
    if (caller == 0xd881 || (caller == 0xdb58 && ram[3] == 10)) {
        world = ram[0x75] * 256 + ram[0x90];
        screen = ram[0xab];
    } else if (caller != 0xcc52 && caller != 0xdc2a && caller != 0xb7c6 &&
               caller != 0xb45f && caller != 0xaccd) return 0;
    const int slot = registers.x;
    const int other = ram[0x76 + slot] * 256 + ram[0x91 + slot];
    const int difference = world + unwrap(ram[2], screen) - screen -
        (other + unwrap(ram[0], ram[0xac + slot]) - ram[0xac + slot]);
    if (std::abs(difference) >= 128) {
        registers.p &= ~1;
        cyc_mod_set_regs(&registers);
        return 1;
    }
    // Run the original box math away from its eight-bit wrap; retain its vertical rules.
    const uint8_t first = ram[0], second = ram[2];
    cyc_mod_poke(0, 96);
    cyc_mod_poke(2, uint8_t(96 + difference));
    const bool done = cyc_mod_call_commit(site, &registers);
    cyc_mod_poke(0, first);
    cyc_mod_poke(2, second);
    return done;
}

inline int shell_block_boundary(const uint8_t *ram, bool enabled) {
    if (!wide_level(ram, enabled)) return 0;
    CycModRegs registers{};
    cyc_mod_regs(&registers);
    registers.a = 128; // Only the legacy screen-edge guard reads A; tile coordinates stay intact.
    cyc_mod_set_regs(&registers);
    return 0;
}

// The Fire Snake's tail hurts when its eight-bit screen X ($01) lands within 16 pixels of
// Player_SpriteX; a snake kept alive about 256 pixels away would wrap onto the player.
inline int fire_snake_tail_boundary(const uint8_t *ram, bool enabled) {
    const int slot = ram[0xcd];
    if (!wide_level(ram, enabled) || slot >= 8) return 0;
    const int camera = ram[0x12] * 256 + ram[0xfd];
    const int tail = unwrap(ram[1], ram[0x76 + slot] * 256 + ram[0x91 + slot] - camera);
    if (std::abs(tail + 4 - (ram[0x75] * 256 + ram[0x90] - camera)) < 128) return 0;
    CycModRegs registers{};
    cyc_mod_regs(&registers);
    registers.a = 255; // Outside the ROM's 16-pixel window: no hit.
    cyc_mod_set_regs(&registers);
    return 0;
}

// The rotating ball platforms ($90-$93, bank 5) hide each of their seven balls whose world X is off the
// NES camera's page ($B596). Run that test for every 256-pixel window of the wide view and keep a ball
// any window shows; the draw writes its eight-bit X, and actor_drawing places it in the world.
inline int ball_platform_visibility(const uint8_t *ram, uint16_t site, bool enabled) {
    if (!wide_level(ram, enabled) || cyc_mod_isolated()) return 0;
    CycModRegs registers{};
    cyc_mod_regs(&registers);
    const int camera = ram[0x12] * 256 + ram[0xfd];
    const int left = std::max(0, world_left(ram)), last = std::max(left, world_left(ram) + cyc_video_width() - 256);
    uint8_t hidden = 0xff;
    bool done = true;
    for (int window = left; done; window = std::min(window + 256, last)) {
        cyc_mod_poke(0x12, window >> 8);
        cyc_mod_poke(0xfd, window & 255);
        CycModRegs call = registers;
        done = cyc_mod_call_commit(site, &call);
        hidden &= cyc_mod_peek(0x0c);
        if (window == last) break;
    }
    cyc_mod_poke(0x12, camera >> 8);
    cyc_mod_poke(0xfd, camera & 255);
    // The real camera's run leaves the center's screen X ($0E) and the vertical test.
    if (!done || !cyc_mod_call_commit(site, &registers)) return 0;
    cyc_mod_poke(0x0c, cyc_mod_peek(0x0c) & hidden);
    return 1;
}

// Their contact test ($B2B0) subtracts a ball's sprite X from Player_X - Horz_Scroll + 8 in eight bits, so
// the player would stand on a ball the wide view shows 256 pixels away.
inline int ball_platform_contact(const uint8_t *ram, bool enabled) {
    if (!wide_level(ram, enabled)) return 0;
    CycModRegs registers{};
    cyc_mod_regs(&registers);
    const int slot = registers.x;
    if (slot >= 8) return 0;
    const int camera = ram[0x12] * 256 + ram[0xfd];
    const int ball = unwrap(cyc_mod_peek(0x203 + registers.y), ram[0x76 + slot] * 256 + ram[0x91 + slot] - camera);
    if (std::abs(ram[0x75] * 256 + ram[0x90] - camera + 8 - ball) < 128) return 0;
    registers.a = 255; // Outside the ROM's 9-pixel window: no contact.
    cyc_mod_set_regs(&registers);
    return 0;
}

inline int player_crush_boundary(const uint8_t *ram, bool enabled) {
    if (!wide_level(ram, enabled)) return 0;
    CycModRegs registers{};
    cyc_mod_regs(&registers);
    const int x = ram[0x75] * 256 + ram[0x90];
    registers.a = x < std::max(0, world_left(ram)) - 8 ? 248 : 128;
    cyc_mod_set_regs(&registers);
    return 0;
}

inline int player_window_boundary(const uint8_t *ram, bool enabled) {
    if (!wide_level(ram, enabled) || ram[0x559]) return 0;
    CycModRegs registers{};
    cyc_mod_regs(&registers);
    const int previous = ram[0x75] * 256 + ram[0x90];
    const int left = std::max(0, world_left(ram)) + 16;
    const int right = std::min((ram[0x22] + 1) * 256, world_left(ram) + cyc_video_width()) - 24;
    const int x = std::clamp(previous, left, right);
    if (x != previous) {
        cyc_mod_poke(0x75, x >> 8);
        cyc_mod_poke(0x90, x & 255);
        const int velocity = int8_t(ram[0xbd]);
        cyc_mod_poke(0xbd, velocity < 0 ? velocity | 0xf0 : velocity & 15);
    }
    registers.a = 128;
    cyc_mod_set_regs(&registers);
    return 0;
}

inline int autoscroll_player(const uint8_t *ram, bool enabled) {
    if (!wide_level(ram, enabled)) return 0;
    const int velocity = int8_t(cyc_mod_peek(0x7a0e));
    const int carry = int8_t(cyc_mod_peek(0x7a12));
    int player_velocity = int8_t(ram[0xbd]);
    int x = ram[0x75] * 256 + ram[0x90];
    const bool left = x < std::max(0, world_left(ram)) + 16;
    const bool right = x >= std::min((ram[0x22] + 1) * 256, world_left(ram) + cyc_video_width()) - 32;
    if ((left && player_velocity < velocity) || (right && player_velocity >= velocity)) {
        player_velocity = velocity;
        cyc_mod_poke(0xbd, uint8_t(velocity));
        cyc_mod_poke(0x74d, 0);
    } else if (!left && !right && !cyc_mod_peek(0x7a14)) x += carry;
    cyc_mod_poke(0x7a07, velocity < 0);
    if (player_velocity && (player_velocity < 0) == (velocity < 0) && carry) {
        x += carry;
        cyc_mod_poke(0x74d, 0);
    }
    cyc_mod_poke(0x75, uint8_t(x >> 8));
    cyc_mod_poke(0x90, uint8_t(x));
    return 1;
}

// Reruns `routine` with `registers` and the camera sprite_lift rows higher (and `camera_x` across), keeping
// the sprites it draws above the playfield. near_x is the drawn thing's world X, to unwrap their X.
inline void capture_above(uint16_t routine, CycModRegs registers, const uint8_t *ram, int camera_x, int near_x) {
    if (!sprite_lift || cyc_mod_isolated()) return;
    const int higher = ram[0x542] * 256 + ram[0x543] - sprite_lift;
    std::array<uint8_t, 256> before{};
    std::copy_n(ram + 0x200, before.size(), before.begin());
    if (!cyc_mod_isolate_begin()) return;
    cyc_mod_poke(0x542, uint8_t(higher >> 8)); // Level_VertScrollH, Level_VertScroll
    cyc_mod_poke(0x543, uint8_t(higher));
    cyc_mod_poke(0x12, uint8_t(camera_x >> 8)); // Horz_Scroll_Hi, Horz_Scroll
    cyc_mod_poke(0xfd, uint8_t(camera_x));
    if (cyc_mod_call(routine, &registers))
        for (int sprite = 0; sprite < 64; ++sprite) {
            uint8_t now[4];
            for (int i = 0; i < 4; ++i) now[i] = cyc_mod_peek(uint16_t(0x200 + sprite * 4 + i));
            if (now[0] >= sprite_lift || std::equal(now, now + 4, before.data() + sprite * 4)) continue;
            top_sprites.push_back({camera_x + unwrap(now[3], near_x - camera_x), higher + now[0], now[1], now[2]});
        }
    cyc_mod_isolate_end();
}

// After an actor's update (Objects_YHi $88, Objects_Y $A3): above the top edge, within the lifted rows,
// it is drawn again there. Its update routine is $CA46, with X the actor.
inline void capture_actor_above(const uint8_t *ram) {
    const int actor = ram[0xcd];
    if (!sprite_lift || actor >= 8 || ram[0x661 + actor] < 2 || cyc_mod_isolated()) return;
    const int y = int8_t(ram[0x88 + actor]) * 256 + ram[0xa3 + actor];
    const int screen_y = y - (ram[0x542] * 256 + ram[0x543]);
    if (screen_y >= 0 || screen_y < -sprite_lift - 48) return;
    CycModRegs registers{};
    cyc_mod_regs(&registers);
    registers.x = uint8_t(actor);
    capture_above(0xca46, registers, ram, ram[0x12] * 256 + ram[0xfd], ram[0x76 + actor] * 256 + ram[0x91 + actor]);
}

inline int actor_drawing(const uint8_t *ram, bool enabled, bool begin) {
    if (!wide_level(ram, enabled) || cyc_mod_isolated()) return 0;
    const int actor = ram[0xcd];
    if (begin) {
        drawing_actor = actor < 8 ? actor : -1;
        drawing_active = drawing_actor >= 0 && ram[0x661 + actor] != 0;
        std::copy_n(ram + 0x200, actor_sprites_before.size(), actor_sprites_before.begin());
        for (int slot = 0; slot < 8; ++slot) actor_specials_before[slot] = cyc_mod_peek(SpecialId + slot);
    } else if (actor == drawing_actor && drawing_actor >= 0) {
        // Some actors fill a projectile slot with their own loop, not past projectile_origin's hook:
        // the Lava Lotus's fireballs (bank 3, $B0C6). They start at the actor's position.
        for (int slot = 0; slot < 8; ++slot) {
            const uint8_t id = cyc_mod_peek(SpecialId + slot);
            if (!id || id == actor_specials_before[slot]) continue;
            projectile_high(slot, 0x10 | ram[0x76 + actor]);
            projectile_tag(slot, ram[0x91 + actor]);
        }
        const int camera = ram[0x12] * 256 + ram[0xfd];
        const int world = ram[0x76 + actor] * 256 + ram[0x91 + actor];
        for (int sprite = 0; sprite < 64; ++sprite) {
            const uint8_t *current = ram + 0x200 + sprite * 4;
            if (current[0] >= 192 || std::equal(current, current + 4, actor_sprites_before.data() + sprite * 4)) continue;
            extra_sprites[sprite] = {camera + unwrap(current[3], world - camera), current[3], current[0], current[1]};
        }
        const int index = ram[0x659 + actor];
        if (drawing_active && !ram[0x661 + actor] && index < 48) {
            const uint8_t flags = cyc_mod_peek(0x7b10 + index);
            // Bit 6 is unused by the ROM; keep a fallen actor dormant until its origin leaves view.
            if (!(flags & 0x80)) cyc_mod_poke(0x7b10 + index, flags | 0xc0);
        }
        drawing_actor = -1;
    }
    return 0;
}

inline void spawn_visible_actors(const uint8_t *ram, bool enabled) {
    if (ram[0x5b] > 1) return;
    const bool wide = wide_level(ram, enabled);
    CycModRegs registers{};
    cyc_mod_regs(&registers);
    const int caller = cyc_mod_peek(0x100 | uint8_t(registers.s + 1)) |
                       (cyc_mod_peek(0x100 | uint8_t(registers.s + 2)) << 8);
    if (caller < 0xc000) return; // The initial room loader temporarily sweeps a fake camera.
    size_t size = 0;
    const uint8_t *cart = cyc_cart_ram(&size);
    if (!cart || size < 0x1bd1) return;
    const int left = std::max(0, world_left(ram) - 32);
    const int right = world_left(ram) + cyc_video_width() + 16;
    for (int index = 0; index < 48; ++index) {
        // $7B40 is the object-set header; triples start one byte later.
        const uint8_t *entry = cart + 0x1b41 + index * 3;
        if (entry[0] == 0xff) break;
        const int x = entry[1] * 16;
        if (cart[0x1b10 + index] & 0x40) {
            if (!wide || x < left || x >= right)
                cyc_mod_poke(0x7b10 + index, cart[0x1b10 + index] & 0x3f);
            else continue;
        }
        if (!wide) continue;
        // Scripted triggers and the goal card keep their original activation point.
        if ((entry[0] >= 0xb4 && (entry[0] < 0xbc || entry[0] > 0xd0)) ||
            entry[0] == 0x41 || (cart[0x1b10 + index] & 0x80)) continue;
        if (x < left || x >= right) continue;
        if (entry[0] >= 0xbc) {
            bool free = false;
            for (int slot = 0; slot < 8; ++slot) free |= cyc_mod_peek(0x7a15 + slot) == 0;
            if (!free) continue;
            cyc_mod_poke(0, x & 255);
            cyc_mod_poke(1, index);
            cyc_mod_poke(6, x >> 8);
            CycModRegs call = registers;
            call.a = entry[0] - 0xbc + 1;
            call.y = index * 3 + 2;
            if (!cyc_mod_call_commit(0xba46, &call)) return;
            continue;
        }
        int slot = 4;
        while (slot >= 0 && ram[0x661 + slot]) --slot;
        if (slot < 0) {
            // With every slot taken, an actor whose origin is on screen would pop in once one frees.
            // The NES only spawns at its screen edge, so it waits dormant until its origin leaves view.
            if (x + 16 > world_left(ram) && x < world_left(ram) + cyc_video_width())
                cyc_mod_poke(0x7b10 + index, cart[0x1b10 + index] | 0xc0);
            continue;
        }
        cyc_mod_poke(0x91 + slot, x & 255);
        cyc_mod_poke(0x76 + slot, x >> 8);
        cyc_mod_poke(0xa3 + slot, entry[2] << 4);
        cyc_mod_poke(0x88 + slot, entry[2] >> 4);
        cyc_mod_poke(0x671 + slot, entry[0]);
        cyc_mod_poke(0x659 + slot, index);
        cyc_mod_poke(0x7b10 + index, cart[0x1b10 + index] | 0x80);
        cyc_mod_poke(0x661 + slot, 1);
    }
}

inline int wide_visibility(const uint8_t *ram, bool enabled) {
    if (!wide_level(ram, enabled)) return 0;
    CycModRegs registers{};
    cyc_mod_regs(&registers);
    const int slot = registers.x, columns = registers.y;
    if (slot >= 8 || columns > 5 || ram[0x661 + slot] < 2) return 0;
    const int x = ram[0x76 + slot] * 256 + ram[0x91 + slot];
    const int left = world_left(ram) - 48, right = left + cyc_video_width() + 96;
    uint8_t hidden = 0;
    for (int column = 0; column <= columns; ++column)
        if (x + column * 8 < left || x + column * 8 >= right) hidden |= 0x80 >> column;
    cyc_mod_poke(0x651 + slot, hidden);
    cyc_mod_poke(0x0e, x & 255);
    cyc_mod_poke(0x0f, x >> 8);
    registers.a = (hidden & 0x80) ? hidden : 0;
    registers.y = 0xff;
    registers.p = (registers.p & ~0x83) | 0x80 | (x >= ram[0x12] * 256 + ram[0xfd]);
    cyc_mod_set_regs(&registers);
    return 1;
}

inline int projectile_origin(const uint8_t *ram, bool enabled) {
    if (!wide_level(ram, enabled) || cyc_mod_isolated()) return 0;
    CycModRegs registers{};
    cyc_mod_regs(&registers);
    const int parent = registers.x, slot = registers.y;
    if (parent < 8 && slot < 8 && !ram[0x651 + parent] && !ram[0x681 + parent]) {
        projectile_high(slot, 0x10 | ram[0x76 + parent]);
        projectile_tag(slot, ram[0x91 + parent]);
    }
    return 0;
}

inline int projectile_hit(const uint8_t *ram) {
    return updating_projectile && std::abs(projectile_world - (ram[0x75] * 256 + ram[0x90])) >= 64;
}

inline int player_projectile_hit(const uint8_t *ram) {
    if (!updating_player_projectile) return 0;
    CycModRegs registers{};
    cyc_mod_regs(&registers);
    return registers.y < 8 && std::abs(projectile_world -
        (ram[0x76 + registers.y] * 256 + ram[0x91 + registers.y])) >= 64;
}

// A projectile's world X from its screen X: its page kept in cart RAM, else the copy nearest `near`.
inline int projectile_world_x(int meta, int low, uint8_t id, int near) {
    const int high = projectile_high(meta), tag = projectile_tag(meta);
    return high & 0x10 ? unwrap(low, (high & 15) * 256 + tag) : tag == id && high < 16 ? high * 256 + low : unwrap(low, near);
}

inline int update_projectile(const uint8_t *ram, uint16_t site, bool enabled, bool player = false) {
    if (!wide_level(ram, enabled) || cyc_mod_isolated()) return 0;
    CycModRegs registers{};
    cyc_mod_regs(&registers);
    const int slot = registers.x;
    if (slot >= (player ? 2 : 8)) return 0;
    const uint16_t id_address = (player ? 0x7ce1 : SpecialId) + slot;
    const uint16_t x_address = (player ? 0x7ce5 : 0x5c9) + slot;
    const int meta = slot + (player ? 8 : 0);
    const uint8_t id = cyc_mod_peek(id_address);
    if (!id) { projectile_tag(meta, 0); projectile_high(meta, 0); return 0; }
    const int camera = ram[0x12] * 256 + ram[0xfd], low = cyc_mod_peek(x_address);
    const int world = projectile_world_x(meta, low, id, player ? ram[0x75] * 256 + ram[0x90] : camera + 128);
    if (world < world_left(ram) - 32 || world >= world_left(ram) + cyc_video_width() + 32) {
        cyc_mod_poke(id_address, 0);
        projectile_tag(meta, 0);
        return 1;
    }
    std::array<uint8_t, 256> before{};
    std::copy_n(ram + 0x200, before.size(), before.begin());
    const int local_camera = std::max(0, world - 128);
    std::array<uint8_t, 8> sprite_x{};
    if (player)
        for (int i = 0; i < 8; ++i) {
            sprite_x[i] = ram[0xac + i];
            cyc_mod_poke(0xac + i, uint8_t(ram[0x76 + i] * 256 + ram[0x91 + i] - local_camera));
        }
    cyc_mod_poke(0x12, local_camera >> 8);
    cyc_mod_poke(0xfd, local_camera & 255);
    projectile_world = world;
    updating_projectile = !player;
    updating_player_projectile = player;
    const CycModRegs entry = registers;
    const bool done = cyc_mod_call_commit_hooked(site, &registers);
    updating_projectile = updating_player_projectile = false;
    // An enemy projectile (SpecialObj_YLo $05BF) whose screen Y wrapped past the playfield may be above it.
    // Mario's own are dropped there by the ROM.
    if (done && !player && cyc_mod_peek(id_address) && uint8_t(cyc_mod_peek(0x5bf + slot) - ram[0x543]) >= 192)
        capture_above(site, entry, ram, local_camera, world);
    cyc_mod_poke(0x12, camera >> 8);
    cyc_mod_poke(0xfd, camera & 255);
    if (player)
        for (int i = 0; i < 8; ++i) cyc_mod_poke(0xac + i, sprite_x[i]);
    if (!done) return 0;
    const int next = unwrap(cyc_mod_peek(x_address), world);
    projectile_high(meta, uint8_t(next >> 8));
    projectile_tag(meta, cyc_mod_peek(id_address));
    for (int sprite = 0; sprite < 64; ++sprite) {
        const uint8_t *current = ram + 0x200 + sprite * 4;
        if (current[0] >= 192 || std::equal(current, current + 4, before.data() + sprite * 4)) continue;
        const int x = local_camera + unwrap(current[3], world - local_camera);
        const uint8_t screen_x = uint8_t(x - camera);
        extra_sprites[sprite] = {x, screen_x, current[0], current[1]};
        cyc_mod_poke(0x203 + sprite * 4, screen_x);
    }
    return 1;
}

inline int update_cannon(const uint8_t *ram, uint16_t site, bool enabled) {
    if (!wide_level(ram, enabled) || cyc_mod_isolated()) return 0;
    CycModRegs registers{};
    cyc_mod_regs(&registers);
    const int slot = registers.x;
    if (slot >= 8 || !cyc_mod_peek(0x7a15 + slot)) return 0;
    const int world = cyc_mod_peek(0x7a2d + slot) * 256 + cyc_mod_peek(0x7a35 + slot);
    if (world < world_left(ram) - 32 || world >= world_left(ram) + cyc_video_width() + 32) return 1;
    const int camera = ram[0x12] * 256 + ram[0xfd], player = ram[0x75] * 256 + ram[0x90];
    const int local_camera = std::max(0, world - 128);
    const int proxy_player = std::abs(player - world) < 120 ? player : world + (player < world ? -120 : 120);
    std::array<uint8_t, 8> previous{};
    for (int i = 0; i < 8; ++i) previous[i] = cyc_mod_peek(SpecialId + i);
    cyc_mod_poke(0x12, local_camera >> 8);
    cyc_mod_poke(0xfd, local_camera & 255);
    cyc_mod_poke(0x75, proxy_player >> 8);
    cyc_mod_poke(0x90, proxy_player & 255);
    const bool done = cyc_mod_call_commit_hooked(site, &registers);
    cyc_mod_poke(0x12, camera >> 8);
    cyc_mod_poke(0xfd, camera & 255);
    cyc_mod_poke(0x75, player >> 8);
    cyc_mod_poke(0x90, player & 255);
    if (!done) return 0;
    for (int i = 0; i < 8; ++i)
        if (!previous[i] && cyc_mod_peek(SpecialId + i)) {
            projectile_high(i, 0x10 | (world >> 8));
            projectile_tag(i, world & 255);
        }
    return 1;
}

inline int cannon_smoke_spawn(const uint8_t *ram) {
    if (!wide_level(ram, true)) return 0;
    CycModRegs registers{};
    cyc_mod_regs(&registers);
    const int slot = registers.x;
    if (slot >= 8) return 0;
    const int cannon_x = cyc_mod_peek(0x7a2d + slot) * 256 + cyc_mod_peek(0x7a35 + slot);
    const int cannon_y = cyc_mod_peek(0x7a1d + slot) * 256 + cyc_mod_peek(0x7a25 + slot);
    const int x = unwrap(cyc_mod_peek(0x7fa0) + ram[0xfd], cannon_x);
    const int y = unwrap(cyc_mod_peek(0x7f9d) + ram[0x543], cannon_y);
    // The ROM draws modes above 2 as poofs and copies the debris fields when moving slots.
    cyc_mod_poke(BrickBustMode, CannonSmokePageBias + (x - uint8_t(x)) / 256);
    cyc_mod_poke(SmokeWorldXLow, uint8_t(x));
    cyc_mod_poke(SmokeWorldYHigh, uint16_t(y) >> 8);
    cyc_mod_poke(SmokeWorldYLow, uint8_t(y));
    return 0;
}

inline int cannon_smoke_drawn(const uint8_t *ram) {
    if (cyc_mod_isolated()) return 0;
    const int effect = ram[0xcd]; // BrickBust slot saved before drawing.
    if (effect >= 2) return 0;
    CycModRegs registers{};
    cyc_mod_regs(&registers);
    const int first = registers.y / 4;
    if (first + 1 >= int(extra_sprites.size())) return 0;
    const int mode = cyc_mod_peek(BrickBustMode + effect);
    if (mode < FirstCannonSmokeMode) {
        extra_sprites[first] = {};
        extra_sprites[first + 1] = {};
        return 0;
    }
    const int x = (mode - CannonSmokePageBias) * 256 + cyc_mod_peek(SmokeWorldXLow + effect);
    const int y = int16_t(cyc_mod_peek(SmokeWorldYHigh + effect) * 256 + cyc_mod_peek(SmokeWorldYLow + effect));
    for (int half = 0; half < 2; ++half) {
        const uint8_t *sprite = ram + 0x200 + (first + half) * 4;
        extra_sprites[first + half] = {x + half * 8, sprite[3], sprite[0], sprite[1], y};
    }
    return 0;
}
}
