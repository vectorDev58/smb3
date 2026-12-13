#include "compose.h"
#include "actors.h"
#include "art.h"
#include "backdrops.h"
#include "coop.h"
#include "cyc_core.h"
#include "cyc_render.h"
#include "cyc_run.h"
#include "cyc_video.h"
#include "frontend.h"
#include "hud.h"
#include "menu_art.h"
#include "settings.h"
#include "ui_language.h"
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <unordered_map>

namespace smb3::host {
namespace {
constexpr int NativeWidth = 256, Height = 240, PlayfieldHeight = 192;
constexpr int LevelRows = 27, LevelColumns = NativeWidth / 16;
constexpr int LevelScreenTiles = LevelRows * LevelColumns;
constexpr size_t ChrStart = 262144;
constexpr uint8_t ResultChrBank = 0x5e;
constexpr uint32_t GoalBlack = 0xff000000;
// The frame's ARGB colors back to their NES index. recolor looks up most of the picture's pixels, so
// this is a small open-addressing table rather than a hash map; a color keeps the first index with it.
struct FrameColors {
    std::array<uint32_t, 256> keys{};
    std::array<int16_t, 256> indices;
    FrameColors() { clear(); }
    static unsigned slot(uint32_t pixel) { return (pixel * 2654435761u) >> 24; }
    void clear() { indices.fill(-1); }
    void add(uint32_t pixel, unsigned index) {
        unsigned i = slot(pixel);
        for (; indices[i] >= 0; i = (i + 1) & 255) if (keys[i] == pixel) return;
        keys[i] = pixel;
        indices[i] = int16_t(index);
    }
    int find(uint32_t pixel) const {
        for (unsigned i = slot(pixel); indices[i] >= 0; i = (i + 1) & 255) if (keys[i] == pixel) return indices[i];
        return -1;
    }
} frame_colors;
std::array<uint32_t, NativeWidth * Height> background;
std::vector<uint32_t> sprite_layer;
// Rows above the playfield that a level's sprites may use: the floating HUD's picture goes on there.
// sprite_rows is sprite_layer from the playfield's first row.
int sprite_ceiling = 0;
uint32_t *sprite_rows = nullptr;
uint8_t line_mask(int y) { return cyc_render_line_mask(std::clamp(y, 0, Height - 1)); }
std::array<uint8_t, 32 * 32> original_player;
bool hud_floats() { return settings.hud == smb3::HudFloating; }
// Without the status bar's band the playfield moves down to the bottom edge, and the scene goes on above it
// for these rows, where the HUD floats.
int scene_lift() { return hud_floats() ? Height - PlayfieldHeight : 0; }
int scene_height() { return PlayfieldHeight + scene_lift(); }
// The map's board and the bonus games' panel only move halfway, to the middle of the picture.
int panel_drop() { return scene_lift() / 2; }
struct FrameSnapshot {
    std::array<uint8_t, 256> oam;
    std::array<uint8_t, 2048> ram;
    std::array<uint8_t, 32> palette;
    std::array<uint8_t, 8192> cart;
    size_t cart_size = 0;
    bool valid = false;
} frame_snapshot;
void (*following_observer)(void) = nullptr;
int following_line = -1;
struct ScreenEffect { int x8 = 0, y = -1, spread = 0, tile = -1, real = 0, seen = -2; };
std::array<ScreenEffect, 15> screen_effects; // Kill flash, 5 scores, 4 coins, 2 brick busts, 3 splashes.
int effect_tick = 0; // Emulated frames, for the effects seen in this frame or the one before.

}

void invalidate_frame_snapshot() { frame_snapshot.valid = false; }
uint64_t join_hint_until = 0;
void show_join_hint() { join_hint_until = cyc_cycle_count() + 240ull * 29781; } // Four seconds
void reset_screen_effects() { screen_effects = {}; }
void prepare_player_portrait() {
    original_player.fill(0);
    if (rom.size() == 393216) {
        const int patterns[] = {3, 1, 7, 5};
        for (int y = 0; y < 32; ++y)
            for (int x = 0; x < 16; ++x) {
                const int pattern = patterns[(y / 16) * 2 + x / 8];
                const uint8_t *tile = rom.data() + ChrStart + 84 * 1024 + (pattern & 0xfe) * 16 + (y % 16 / 8) * 16;
                original_player[y * 32 + x + 8] = smb3::tile_pixel(tile, 7 - (x & 7), y & 7);
            }
    }
}

const uint8_t *oam() { return frame_snapshot.valid ? frame_snapshot.oam.data() : cyc_render_oam(); }

void snapshot() {
    // SMB3's status split can alter OAM/CHR later in the frame. Keep the playfield's data.
    std::copy_n(cyc_render_oam(), frame_snapshot.oam.size(), frame_snapshot.oam.begin());
    std::copy_n(cyc_cpu_ram(), frame_snapshot.ram.size(), frame_snapshot.ram.begin());
    for (int i = 0; i < 32; ++i) frame_snapshot.palette[i] = cyc_render_palette(i);
    size_t size = 0;
    const uint8_t *cart = cyc_cart_ram(&size);
    frame_snapshot.cart_size = std::min(size, frame_snapshot.cart.size());
    if (cart && frame_snapshot.cart_size) std::copy_n(cart, frame_snapshot.cart_size, frame_snapshot.cart.begin());
    frame_snapshot.valid = true;
    smb3::displayed_extra_sprites = smb3::extra_sprites;
    smb3::displayed_top_sprites.swap(smb3::top_sprites);
    smb3::top_sprites.clear();
    hw_observe_line = following_line > 1 ? following_line : -1;
    cyc_run_observer = following_line > 1 ? following_observer : nullptr;
}

void frame_begin(void *) {
    following_observer = cyc_run_observer;
    following_line = following_observer ? hw_observe_line : -1;
    hw_observe_line = 1;
    cyc_run_observer = snapshot;
}

std::array<uint32_t, 4> character_colors(int index, unsigned form) {
    if (form == 5) return {0, 0xffb86b22, 0xffffd9b2, 0xff1f1f1f};
    if (form == 2) {
        if (index == 1) return {0, 0xff4cd950, 0xffffd9b2, 0xffdd591f};
        return {0, index == 2 ? 0xff27c3f2u : 0xffff92d5u, 0xffffd9b2, 0xfff73910};
    }
    if (index == 1) return {0, 0xff28b835, 0xffffd9b2, 0xff1f1f1f};
    return {0, index == 2 ? 0xff007effu : 0xffff50c8u, 0xffffd9b2, 0xff1f1f1f};
}

uint8_t chr_byte(unsigned address, const uint8_t *banks = nullptr) {
    if (rom.size() != 393216) return 0;
    if (!banks) banks = (frame_snapshot.valid ? frame_snapshot.ram.data() : cyc_cpu_ram()) + 0x719;
    const unsigned bank = address < 0x1000 ?
        (banks[address / 2048] & 0x7e) + (address / 1024 & 1) :
        banks[2 + (address - 0x1000) / 1024];
    return rom[ChrStart + (bank & 127) * 1024 + (address & 1023)];
}

struct SpriteRow {
    uint8_t low = 0, high = 0;
    bool flipped = false;

    unsigned pixel(int x) const {
        const int shift = flipped ? x : 7 - x;
        return ((low >> shift) & 1) | (((high >> shift) & 1) << 1);
    }
};

SpriteRow sprite_row(const uint8_t *sprite, int y, const uint8_t *banks = nullptr) {
    const int top = sprite[0] + 1;
    const bool tall = cyc_render_line_sprite16(std::min(top, Height - 1));
    const int h = tall ? 16 : 8;
    if (y >= h) return {};
    if (sprite[2] & 0x80) y = h - 1 - y;
    const uint16_t pattern = tall ? (sprite[1] & 1) * 0x1000 +
        ((sprite[1] & 0xfe) + y / 8) * 16 :
        cyc_render_line_sprite_table(std::min(top, Height - 1)) + sprite[1] * 16;
    return {chr_byte(pattern + y % 8, banks), chr_byte(pattern + y % 8 + 8, banks), bool(sprite[2] & 0x40)};
}

// Player 2 in co-op: their own choice, never player 1's character.
int player2_character() {
    if (settings.partner != settings.character && settings.partner < available_characters()) return settings.partner;
    return settings.character == 1 ? 0 : 1;
}
// Whose player variables are in RAM: player 1's, unless co-op handed the lead to player 2.
int lead_character() { return smb3::coop.enabled && smb3::coop.partner_is_p1 ? player2_character() : settings.character; }
int partner_who() { return smb3::coop.partner_is_p1 ? settings.character : player2_character(); }

// Small, Super and Raccoon share the red or green palette of the character wearing them.
uint32_t player_color(unsigned nes_color, unsigned suit, bool star, int who) {
    if (who < 2 && !star && (suit < 2 || suit == 3) && (nes_color == 0x16 || nes_color == 0x2a))
        nes_color = who == 0 ? 0x16 : 0x2a;
    return smb3::sprite_color(nes_color);
}
uint32_t player_color(unsigned nes_color, const uint8_t *ram) {
    return player_color(nes_color, ram[0xed], ram[0x553] || ram[0x555], lead_character());
}

uint8_t sprite_palette(unsigned index) {
    return frame_snapshot.valid ? frame_snapshot.palette[index] : cyc_render_palette(index);
}

void cloud(uint32_t *out, int width, int left, int top, int span, uint32_t sky) {
    const uint32_t light = smb3::blend(sky, 0x81fffdf6), shade = smb3::blend(sky, 0x52fffdf6);
    for (int y = 0; y < 17; ++y) {
        for (int dx = std::max(-left, 0); dx < std::min(span, width - left); ++dx) {
            const int x = dx * 48 / span;
            const bool inside = (x - 9) * (x - 9) + (y - 14) * (y - 14) < 8 * 8 ||
                (x - 21) * (x - 21) + (y - 11) * (y - 11) < 10 * 10 ||
                (x - 31) * (x - 31) + (y - 10) * (y - 10) < 8 * 8 ||
                (x - 40) * (x - 40) + (y - 15) * (y - 15) < 6 * 6;
            if (inside) out[(top + y) * width + left + dx] = y < 14 ? light : shade;
        }
    }
}

// out is the playfield's first row; above it are `above` more rows of the picture. A sky continues its
// first row up there.
void backdrop_layer(uint32_t *out, int width, const Image &layer, int horizontal, int top, unsigned opacity,
                    int tick = 0, int frame_ticks = 0, int above = 0, bool sky = false) {
    if (layer.empty()) return;
    const auto frame = smb3::backdrop_frame(layer, tick, frame_ticks);
    if (!frame.width) return;
    const int start = smb3::wrap(horizontal, frame.width);
    for (int y = sky ? -above : std::max(-above, -top); y < std::min(PlayfieldHeight, layer.height - top); ++y) {
        const uint32_t *row = layer.pixels.data() + std::max(0, y + top) * layer.width + frame.left;
        int column = start;
        for (int x = 0; x < width; ++x) {
            const uint32_t pixel = row[column];
            if (++column == frame.width) column = 0;
            const uint32_t alpha = (pixel >> 24) * opacity / 255;
            if (alpha == 255) out[y * width + x] = pixel;
            else if (alpha) out[y * width + x] = smb3::blend(out[y * width + x], (pixel & 0xffffff) | alpha << 24);
        }
    }
}

// The sky is the first layer, over the scenery's flat base color: blended there once, it is then only copied,
// where every frame used to blend the same pixels again.
const Image &sky_over(const Image &sky, uint32_t base, unsigned opacity) {
    static const Image *source = nullptr;
    static uint32_t blended_base = 0;
    static unsigned blended_opacity = 0;
    static Image blended;
    if (source != &sky || blended_base != base || blended_opacity != opacity) {
        blended = sky;
        for (uint32_t &pixel : blended.pixels) {
            const uint32_t alpha = (pixel >> 24) * opacity / 255;
            pixel = alpha == 255 ? pixel : alpha ? smb3::blend(base, (pixel & 0xffffff) | alpha << 24) : base;
        }
        source = &sky;
        blended_base = base;
        blended_opacity = opacity;
    }
    return blended;
}

// With parallax off, every scenery layer moves with the ground, like SMB1 Remastered's setting.
int layer_offset(int camera_left, int width, int divisor) {
    return smb3::parallax_offset(camera_left, width, settings.parallax ? divisor : 1);
}

void ambient_particles(uint32_t *out, int width, int camera_left, int tick, smb3::Atmosphere atmosphere) {
    using smb3::Atmosphere;
    if (!settings.particles || atmosphere == Atmosphere::Clear) return;
    const bool rising = atmosphere == Atmosphere::Bubbles || atmosphere == Atmosphere::Embers;
    const uint32_t color = atmosphere == Atmosphere::Bubbles ? 0x6299c7e5 :
        atmosphere == Atmosphere::Embers ? 0x64de9f73 : atmosphere == Atmosphere::Snow ? 0x91fffdf8 : 0x58ffe9cc;
    const int offset = layer_offset(camera_left, width, 5);
    constexpr int period = 384;
    const int count = atmosphere == Atmosphere::Snow ? 20 : 12;
    for (int i = 0; i < count; ++i) {
        const int phase = (tick / (3 + i % 3) + i * 37) % (scene_height() + 4);
        const int y = (rising ? scene_height() - phase : phase) - 2;
        if (y < 1 || y + 1 >= scene_height()) continue;
        const int drift = atmosphere == Atmosphere::Wind ? tick / 3 : ((phase / 3 + i) & 7) - 4;
        for (int x = smb3::wrap(i * 97 - offset + drift, period); x < width; x += period) {
            if (atmosphere == Atmosphere::Bubbles && x > 0 && x + 1 < width) {
                out[(y - 1) * width + x] = smb3::blend(out[(y - 1) * width + x], color);
                out[y * width + x - 1] = smb3::blend(out[y * width + x - 1], color);
                out[y * width + x + 1] = smb3::blend(out[y * width + x + 1], color);
                out[(y + 1) * width + x] = smb3::blend(out[(y + 1) * width + x], color);
            } else {
                out[y * width + x] = smb3::blend(out[y * width + x], color);
                if (atmosphere == Atmosphere::Wind && x + 1 < width)
                    out[y * width + x + 1] = smb3::blend(out[y * width + x + 1], color);
            }
        }
    }
}

// The layers stand on the playfield's bottom edge; `above` rows of the picture before the playfield show
// what each layer has higher up, so nothing is stretched.
void backdrop(uint32_t *picture, int width, int camera_left, int camera_y, const smb3::Backdrop &style, int tick,
              int above = 0) {
    uint32_t *const out = picture + above * width;
    const int vertical = style.atmosphere == smb3::Atmosphere::Bubbles ? 0 : smb3::backdrop_height(camera_y) / 2;
    std::fill_n(picture, width * (above + PlayfieldHeight), style.base);
    std::fill_n(out + width * PlayfieldHeight, width * (Height - PlayfieldHeight - above), 0xff21343b);
    static const Image missing;
    const Image &sky = style.sky ? image(std::string("Backgrounds/") + style.sky) : missing;
    const int drift = style.fallback_clouds && !style.sky_frame_ticks ? tick / 15 : 0;
    const int sky_offset = layer_offset(camera_left, width, 10) + drift;
    const bool has_sky = smb3::backdrop_frame(sky, tick, style.sky_frame_ticks).width > 0;
    if (has_sky) {
        backdrop_layer(out, width, sky_over(sky, style.base, style.sky_opacity), sky_offset, style.sky_row, 255, tick,
                       style.sky_frame_ticks, above, true);
    } else if (style.fallback_clouds) {
        constexpr int Period = 416;
        const int offset = smb3::wrap(sky_offset, Period);
        for (int x = -Period; x < width + Period; x += Period) {
            cloud(out, width, x + 54 - offset, 33, 56, style.base);
            cloud(out, width, x + 244 - offset, 75, 36, style.base);
        }
    } else if (style.sky_frame_ticks && style.atmosphere != smb3::Atmosphere::Bubbles) {
        constexpr int Period = 384;
        for (int i = 0; i < 15; ++i) {
            const int y = 12 + i * 23 % 109;
            const unsigned alpha = (tick / 24 + i) % 5 == 0 ? 120 : 55;
            const uint32_t star = smb3::blend(style.base, alpha << 24 | 0xfff1cc);
            for (int x = smb3::wrap(15 + i * 73 - sky_offset, Period); x < width; x += Period)
                out[y * width + x] = star;
        }
    }
    const Image &hills = style.hills ? image(std::string("Backgrounds/Hills/") + style.hills + ".png") : missing;
    const int hills_offset = layer_offset(camera_left, width, 4);
    if (!hills.empty()) {
        const int top = vertical + hills.height - PlayfieldHeight + 8;
        backdrop_layer(out, width, hills, hills_offset, top, style.hills_opacity, 0, 0, above);
        // Distant ground fills the 8 rows under the hills and holds them up where pits and lakes show it.
        // Nearer than the hills, it is a little more solid.
        const smb3::HillsGround ground = smb3::hills_ground(style.hills);
        static std::unordered_map<std::string, std::vector<uint8_t>> tiles;
        auto &tile = tiles[style.hills];
        if (ground.shape != smb3::GroundShape::None && tile.empty()) tile = smb3::ground_tile(ground);
        const int first = hills.height - top + 8 - smb3::GroundHeight;
        const uint32_t alpha = std::min(255u, style.hills_opacity + 70) << 24;
        const int start = smb3::wrap(hills_offset, smb3::GroundWidth);
        for (int y = std::max(0, first); !tile.empty() && y < std::min(PlayfieldHeight, first + smb3::GroundHeight); ++y)
            for (int x = 0; x < width; ++x)
                if (const uint8_t index = tile[(y - first) * smb3::GroundWidth + (start + x) % smb3::GroundWidth])
                    out[y * width + x] = smb3::blend(out[y * width + x], (ground.colors[index] & 0xffffff) | alpha);
    } else if (style.landform != smb3::Landform::None && (style.hills || !has_sky)) {
        static smb3::Backdrop previous{};
        static Image near, far;
        if (previous.landform != style.landform || previous.base != style.base || previous.horizon != style.horizon) {
            // Use the grassland metatile's repeating triangular texture from the supplied ROM.
            const auto *pattern = rom.size() == 393216 ? rom.data() + ChrStart + 8 * 1024 + 0x0f * 16 : nullptr;
            near = smb3::landscape_layer(style, pattern, false);
            far = smb3::landscape_layer(style, pattern, true);
            previous = style;
        }
        backdrop_layer(out, width, far, layer_offset(camera_left, width, 7),
                       vertical / 2 + far.height - PlayfieldHeight, 255, 0, 0, above);
        backdrop_layer(out, width, near, hills_offset, vertical + near.height - PlayfieldHeight, 255, 0, 0, above);
    }
    if (style.cloud_overlay) {
        const Image &clouds = image(style.cloud_overlay);
        const int row = (clouds.height - PlayfieldHeight) / 2 + vertical / 6;
        backdrop_layer(out, width, clouds, layer_offset(camera_left, width, 5), row, 220, 0, 0, above);
    }
    ambient_particles(picture, width, camera_left, tick, style.atmosphere);
}

int camera_x(const uint8_t *ram) {
    const int ppu_x = cyc_render_line_scroll_x(80) & 255;
    const int next = ram[0x12] * 256 + ram[0xfd];
    // SMB3 streams horizontal columns into a 256-pixel ring, not a 512-pixel world page.
    return smb3::unwrap(ppu_x, next);
}

unsigned scenery_light(const uint8_t *ram) {
    const unsigned step = std::min<unsigned>(ram[0x41d], 4);
    if (ram[0x41b] == 1) return (4 - step) * 255 / 4;
    if (ram[0x41b] == 3) return step * 255 / 4;
    return 255;
}

int level_tile_address(int x, int y) {
    return (x / NativeWidth) * LevelScreenTiles + (y / 16) * LevelColumns + (x % NativeWidth) / 16;
}

int goal_edge(const uint8_t *cart, int goal_x) {
    // The level loader writes the zigzag as a vertical column of metatile 1.
    for (int x = goal_x; x >= std::max(0, goal_x - NativeWidth); x -= 16) {
        const int address = level_tile_address(x, 0);
        if (cart[address] == 1 && cart[address + LevelColumns] == 1 &&
            cart[address + 2 * LevelColumns] == 1) return x;
    }
    return -1;
}

struct TileFrames {
    const Image &question;
    const Image &brick;
    const Image &coin;
    int left;
    int blocks_top;
    int coin_top;
    unsigned light;
    bool p_switch;
};

struct MetatileFrame {
    std::array<uint32_t, 16 * 16> pixels, water;
};

struct LavaTop { int x, y, column; };

// The lava lights the wall behind it, fading over two tiles.
void lava_glow(uint32_t *out, int width, const std::vector<LavaTop> &tops, unsigned light) {
    for (const auto &top : tops)
        for (int dy = 1; dy <= 32; ++dy) {
            const int y = top.y + 4 - dy;
            if (y < 0 || y >= scene_height()) continue;
            const uint32_t glow = smb3::dim(static_cast<uint32_t>(33 - dy) * 3 << 24 | 0xff7a2c, light);
            for (int x = std::max(0, top.x); x < std::min(width, top.x + 16); ++x)
                out[y * width + x] = smb3::blend(out[y * width + x], glow);
        }
}

void lava_embers(uint32_t *out, int width, const std::vector<LavaTop> &tops, int tick, unsigned light) {
    for (const auto &top : tops)
        for (int slot = 0; slot < 2; ++slot) {
            smb3::Ember ember;
            if (!smb3::lava_ember(top.column, slot, tick, ember)) continue;
            const uint32_t color = smb3::dim(ember.color, light);
            for (int y = top.y + 4 + ember.dy; y < top.y + 4 + ember.dy + ember.size; ++y)
                for (int x = top.x + ember.dx; x < top.x + ember.dx + ember.size; ++x)
                    if (x >= 0 && x < width && y >= 0 && y < scene_height())
                        out[y * width + x] = smb3::blend(out[y * width + x], color);
        }
}

// The 8 x 8 pattern the room data places at this point, as the level loader writes it to the nametable.
unsigned terrain_pattern(unsigned tile, int tileset, int wx, int wy) {
    static constexpr int banks[] = {11,15,21,16,17,19,18,18,18,20,23,19,17,19,13};
    const unsigned quadrant = ((wx & 15) / 8) * 2 + ((wy & 15) / 8);
    return rom[banks[tileset] * 8192 + quadrant * 256 + tile];
}

unsigned terrain_texel(unsigned tile, int tileset, const uint8_t *chr_banks, int wx, int wy) {
    const unsigned pattern = terrain_pattern(tile, tileset, wx, wy);
    const unsigned bank = chr_banks[pattern >= 128] & 0x7e;
    const uint8_t *chr = rom.data() + ChrStart + bank * 1024 + (pattern & 127) * 16;
    return smb3::tile_pixel(chr, wx & 7, wy & 7);
}

uint32_t terrain_pixel(unsigned tile, unsigned value, int tileset, int wx, int wy,
                       bool goal_backdrop, const TileFrames &frames) {
    // The ice sky and decorative clouds have opaque stripes baked into their tiles.
    if (tileset == 12 && (tile == 0x80 || tile == 0x86 || (tile >= 0x08 && tile <= 0x0d))) return 0;
    const smb3::TileAnimation animation = smb3::tile_animation(tile, frames.p_switch);
    const bool coin = animation == smb3::TileAnimation::Coin;
    const Image *sheet = animation == smb3::TileAnimation::Question ? &frames.question :
        animation == smb3::TileAnimation::Brick ? &frames.brick : coin ? &frames.coin : nullptr;
    if (sheet && !sheet->empty()) {
        const int top = coin ? frames.coin_top : frames.blocks_top;
        const uint32_t pixel = sheet->at(frames.left + (wx & 15), top + (wy & 15));
        if (coin || pixel >> 24) return smb3::dim(pixel, frames.light);
    }
    if (settings.enhanced && tileset == 2 && tile >= 0x11 && tile <= 0x13)
        return smb3::stretch_platform_pixel(tile, value, wx & 15, wy & 15, smb3::color(sprite_palette(2)),
                                            smb3::color(sprite_palette(1)));
    if (!value) return 0;
    const int index = (tile >> 6) * 4 + value;
    const uint8_t color = frame_snapshot.valid ? frame_snapshot.palette[index] : cyc_render_palette(index);
    if (goal_backdrop && index < 4 && color == 0x0f) return GoalBlack;
    if (frames.light < 255 || !settings.enhanced) return smb3::color(color);
    return smb3::animated_tile_color(animation, color, value, wx & 15, wy & 15, frames.left / 16);
}

struct PlayerBounds {
    int left = 4096, top = 240, right = -4096, bottom = -1, first = 0;
    bool visible() const { return right >= left && bottom >= top; }
};

// One player's six sprites as its Player_Draw left them, placed on the wide screen.
struct PlayerTiles {
    const uint8_t *oam = nullptr;          // Six sprites of four bytes
    const uint8_t *banks = nullptr;        // PatTable_BankSel when they were drawn; nullptr: the frame's
    const uint8_t *suit_colors = nullptr;  // Palette 0 from PowerUp_Palettes; nullptr: the PPU's
    std::array<int, 6> left{};             // Screen X of each sprite
    int rise = 0;                          // Vertical scroll since they were drawn
    int top(int slot) const { return oam[slot * 4] + 1 + rise; }
};

PlayerBounds tile_bounds(const PlayerTiles &tiles) {
    PlayerBounds bounds;
    for (int slot = 0; slot < 6; ++slot) {
        const int top = tiles.top(slot), left = tiles.left[slot];
        if (top >= PlayfieldHeight) continue;
        for (int y = 0; y < 16 && y + top < PlayfieldHeight; ++y) {
            const auto row = sprite_row(tiles.oam + slot * 4, y, tiles.banks);
            for (int x = 0; x < 8; ++x)
                if (row.pixel(x)) {
                    bounds.left = std::min(bounds.left, left + x);
                    bounds.top = std::min(bounds.top, top + y);
                    bounds.right = std::max(bounds.right, left + x);
                    bounds.bottom = std::max(bounds.bottom, top + y);
                }
        }
    }
    return bounds;
}

// SMB3 keeps these effects at an eight-bit X relative to the NES screen, so past its 256 pixels they
// wrapped to the other side. Every emulated frame, a new effect is placed at the copy next to what made
// it: the block the game just changed, the actor that hit or was hit, a cannon or the player. It then
// keeps that copy while it moves, and its sprites are drawn there.
void update_screen_effects() {
    ++effect_tick;
    const uint8_t *ram = cyc_cpu_ram();
    size_t cart_size = 0;
    const uint8_t *cart = cyc_cart_ram(&cart_size);
    if (!smb3::wide_level(ram, true) || !cart || cart_size < 0x1fc6) return;
    const int scroll = ram[0x12] * 256 + ram[0xfd], scroll_y = ram[0x543]; // Horz_Scroll, Level_VertScroll
    const std::vector<int> block{ram[0x528] * 256 + ram[0x529] - scroll}, player{ram[0x75] * 256 + ram[0x90] - scroll};
    std::vector<int> defeated, hitters = player, actors = player, cannons;
    for (int i = 0; i < 8; ++i) {
        const int state = ram[0x661 + i], x = ram[0x76 + i] * 256 + ram[0x91 + i] - scroll;
        if (state) actors.push_back(x);
        if (state == 3 || state >= 6) defeated.push_back(x); // Shelled, killed, squashed or poofed
        if (state == 4 || state == 5) hitters.push_back(x);  // Held or kicked
        if (cart[0x1a15 + i]) cannons.push_back(cart[0x1a2d + i] * 256 + cart[0x1a35 + i] - scroll);
    }
    std::vector<int> effects;
    for (const auto &effect : screen_effects)
        if (effect_tick - effect.seen <= 1) effects.push_back(effect.real);
    using Origins = std::initializer_list<std::pair<const std::vector<int> *, int>>;
    auto place = [&](int x8, Origins origins) {
        for (const auto &[list, tolerance] : origins) { // In priority order, each within its tolerance.
            int best = 0, distance = tolerance + 1;
            for (int origin : *list) {
                const int x = smb3::unwrap(x8, origin);
                if (std::abs(x - origin) < distance) { distance = std::abs(x - origin); best = x; }
            }
            if (distance <= tolerance) return best;
        }
        // Only an effect whose origin vanished the same frame gets here.
        actors.insert(actors.end(), effects.begin(), effects.end());
        const int left = smb3::world_left(ram) - scroll;
        return smb3::wrapped_effect_x(x8, actors, left - 32, left + cyc_video_width() + 32);
    };
    auto track = [&](int index, bool active, int x8, int y, int spread, int tile, Origins origins) {
        auto &effect = screen_effects[index];
        if (!active) return;
        const int step = smb3::unwrap(x8, effect.x8) - effect.x8;
        // Effects move a few pixels per frame; a jump means the slot holds a new one.
        effect.real = effect_tick - effect.seen <= 1 && std::abs(step) <= 24 ? effect.real + step : place(x8, origins);
        effect = {x8, y, spread, tile, effect.real, effect_tick};
    };
    track(0, cart[0x1a46], (cart[0x1a48] - scroll) & 255, (cart[0x1a47] - scroll_y) & 255, 0, 0x57,
          {{&defeated, 16}, {&player, 40}}); // ShellKillFlash
    for (int i = 0; i < 5; ++i) // Scores
        track(1 + i, ram[0x79e + i], ram[0x7ad + i], ram[0x7a8 + i], 0, -1,
              {{&defeated, 8}, {&effects, 8}, {&actors, 8}, {&player, 32}});
    for (int i = 0; i < 4; ++i) // CoinPUp
        track(6 + i, cart[0x1fb2 + i], cart[0x1fba + i], cart[0x1fb6 + i], 0, -1, {{&block, 12}, {&hitters, 32}});
    for (int i = 0; i < 2; ++i) { // BrickBust: debris, or a poof at its upper Y
        if (cart[0x1f9a + i] >= smb3::FirstCannonSmokeMode) continue; // Cannon smoke has exact sprite positions.
        const bool debris = cart[0x1f9a + i] == 2;
        track(10 + i, cart[0x1f9a + i], cart[0x1fa0 + i], debris ? -1 : cart[0x1f9d + i], cart[0x1fa6 + i],
              debris ? 0x4b : -1, {{&block, 12}, {&cannons, 32}, {&defeated, 24}, {&actors, 24}});
    }
    for (int i = 0; i < 3; ++i) // Splash, which can stay fixed on screen vertically
        track(12 + i, cart[0x1f8e + i], (cart[0x1f94 + i] - scroll) & 255,
              (cart[0x1f91 + i] - (cart[0x1f97 + i] ? 0 : scroll_y)) & 255, 0, -1, {{&player, 24}, {&actors, 24}});
}

void place_screen_effects(std::array<int, 64> &positions, std::array<bool, 64> &grouped) {
    const uint8_t *sprites = oam();
    for (int slot = 0; slot < 64; ++slot) {
        const uint8_t *sprite = sprites + slot * 4;
        if (grouped[slot] || sprite[0] >= 0xef) continue;
        for (const auto &effect : screen_effects) {
            // The sprites can be a frame behind the effect, so allow a few pixels of travel.
            const int dx = smb3::unwrap(sprite[3], effect.x8) - effect.x8;
            if (effect_tick - effect.seen > 1 || dx < -effect.spread - 4 || dx > effect.spread + 12 ||
                (effect.y >= 0 && std::abs(sprite[0] - effect.y) > 4) || (effect.tile >= 0 && sprite[1] != effect.tile))
                continue;
            positions[slot] = effect.real + dx;
            grouped[slot] = true;
            break;
        }
    }
}

struct WandGrip { unsigned frame; int x, y; };

WandGrip wand_grip(unsigned form, int who) {
    // Use the hand in the Campaign jump pose. The frog suit holds its hand forward.
    if (!form) return {0x40, who == 3 ? 23 : 22, 17};
    if (form == 4) return {0x17, who == 2 ? 23 : 24, 21};
    return {0x06, who == 3 ? 24 : 22, who == 1 ? 2 : 7};
}

// The character art that takes the place of one player's tiles; empty when the ROM's tiles stay.
struct PlayerArt {
    smb3::Sprite picture{};
    PlayerBounds bounds;
    int x = 0, y = 0;
    uint8_t attributes = 0;
    bool flip = false, upside_down = false, rom_tiles = false, poof = false, shoe = false;
    bool visible() const { return smb3::sprite_visible(picture); }
};

// ram: the player's own variables (the co-op partner's are swapped into a copy).
PlayerArt player_art(const uint8_t *ram, int who, const PlayerTiles &tiles, bool holding_wand = false) {
    PlayerArt art;
    const PlayerBounds player = art.bounds = tile_bounds(tiles);
    const unsigned frame = ram[0xee];
    const bool spinning = frame >= 0x1a && frame <= 0x1d;
    const bool shoe = art.shoe = (frame == 0x43 || frame == 0x18) && ram[0x577];
    const bool poof = art.poof = player.visible() && smb3::player_poof(tiles.oam);
    const unsigned form = smb3::reference_form(ram[0xed], frame);
    const bool water = ram[0x575] != 0;
    smb3::Sprite &reference = art.picture;
    const uint8_t player_attr = tiles.oam[2];
    art.attributes = shoe ? tiles.oam[3 * 4 + 2] : player_attr;
    art.flip = !(art.attributes & 0x40);
    const int lower_row = tiles.top(0);
    art.x = tiles.left[0] - 8;
    art.y = shoe ? player.bottom + 1 - 32 : lower_row < PlayfieldHeight ? lower_row - 16 : tiles.top(3);
    if (holding_wand) {
        if (who != 0 && player.visible() && !poof)
            reference = smb3::campaign_sprite(player_sheet(who, "Campaign.png"), form, wand_grip(form, who).frame);
        return art;
    }
    if (who != 0 && player.visible() && !poof && frame != 0x1e) {
        const bool airborne = ram[0xd8] != 0;
        const bool attacking = (form == 3 || form == 5) ? ram[0x517] != 0 : ram[0x513] != 0;
        const auto pose = shoe ? smb3::AirbornePose::None :
            smb3::airborne_pose(form, frame, airborne, water, ram[0xcf] & 0x80, attacking);
        if (pose != smb3::AirbornePose::None)
            reference = smb3::airborne_sprite(player_sheet(who, "Airborne.png"), form, pose);
        // Older atlases reuse grounded poses in the six flight frames. The ROM still has those poses.
        const bool wing_pose = pose >= smb3::AirbornePose::Fly1 && pose <= smb3::AirbornePose::Flutter3;
        if (!wing_pose && !smb3::sprite_visible(reference)) {
            const bool facing_front = ram[0x571] || ram[0x558]; // Level_PipeMove or Player_PipeFace
            const unsigned atlas_frame = smb3::campaign_frame(form, frame, facing_front);
            if (who == 1 || smb3::campaign_pose(form, frame, water))
                reference = smb3::campaign_sprite(player_sheet(who, "Campaign.png"), form, atlas_frame);
            if (!shoe && !smb3::sprite_visible(reference))
                reference = player_sprite(who, form, smb3::reference_cell(form, frame, ram[0xbd] != 0, water));
        }
    }
    if (who == 1 && player.visible() && !smb3::sprite_visible(reference) && !poof &&
        !spinning && !shoe && frame != 0x1e && player.right - player.left < 28 &&
        player.bottom - player.top < 32) {
        art.x = player.left - 2;
        art.y = player.bottom + 1 - 32;
        for (int slot = 0; slot < 6; ++slot) {
            const int x0 = tiles.left[slot] - art.x;
            const int y0 = tiles.top(slot) - art.y;
            for (int y = std::max(0, -y0); y < 16 && y0 + y < 32; ++y) {
                const auto row = sprite_row(tiles.oam + slot * 4, y, tiles.banks);
                for (int x = std::max(0, -x0); x < 8 && x0 + x < 32; ++x) {
                    const unsigned pixel = row.pixel(x);
                    if (pixel) reference[(y0 + y) * 32 + x0 + x] = pixel;
                }
            }
        }
        reference = smb3::luigi_silhouette(reference);
        art.rom_tiles = true;
        art.flip = false;
    }
    if (art.visible() && spinning) {
        int left = 32, top = 32, right = 0, bottom = 0;
        for (int y = 0; y < 32; ++y)
            for (int x = 0; x < 32; ++x)
                if (reference[y * 32 + x]) {
                    left = std::min(left, x); right = std::max(right, x);
                    top = std::min(top, y); bottom = std::max(bottom, y);
                }
        const int pivot_x = (left + right + 1) / 2, pivot_y = (top + bottom + 1) / 2;
        art.upside_down = player_attr & 0x80;
        art.x = (player.left + player.right + 1) / 2 - (art.flip ? 32 - pivot_x : pivot_x);
        art.y = (player.top + player.bottom + 1) / 2 - (art.upside_down ? 32 - pivot_y : pivot_y);
    }
    return art;
}

unsigned tile_nes_color(const PlayerTiles &tiles, unsigned attributes, unsigned value) {
    const unsigned palette = attributes & 3;
    return !palette && tiles.suit_colors ? tiles.suit_colors[value] : sprite_palette(16 + palette * 4 + value);
}

void paint_player(const PlayerArt &art, const PlayerTiles &tiles, const uint8_t *ram, int who, int width,
                  const uint8_t *opaque, const uint8_t *pipe_cover = nullptr) {
    const auto colors = character_colors(who, smb3::reference_form(ram[0xed], ram[0xee]));
    const unsigned light = scenery_light(ram);
    const bool star = ram[0x553] || ram[0x555];
    const bool rainbow = settings.rainbow_star && ram[0x553]; // Player_StarInv
    const int rainbow_phase = static_cast<int>((cyc_cycle_count() / 29781) & 0xffffff) * 9;
    const bool in_pipe = ram[0x571] && pipe_cover && pipe_cover[0] < 0xf0 &&
        pipe_cover[1] == 0x77 && pipe_cover[2] == 0x20 && pipe_cover[5] == 0x77;
    const bool vertical_pipe = ram[0x571] & 2;
    int cover_start = 0, cover_end = 0;
    if (in_pipe) {
        // The ROM covers a 16 x 32 box. Extend that cover across the wider character art.
        // The second mask row gives the top even when the first row starts offscreen.
        cover_start = vertical_pipe ? pipe_cover[4] + 1 - 16 :
            tiles.left[0] + smb3::unwrap(pipe_cover[3], tiles.oam[3]) - tiles.oam[3];
        cover_end = cover_start + (vertical_pipe ? 32 : 16);
    }
    for (int y = 0; y < 32; ++y)
        for (int x = 0; x < 32; ++x) {
            const int px = art.x + x, py = art.y + y;
            if (px < 0 || px >= width || py < -sprite_ceiling || py >= PlayfieldHeight || !(line_mask(py) & 0x10)) continue;
            if (in_pipe) {
                const int position = vertical_pipe ? py : px;
                const int first = vertical_pipe ? art.bounds.top : art.bounds.left;
                const int last = vertical_pipe ? art.bounds.bottom : art.bounds.right;
                const bool before = position < cover_start && first < cover_start;
                const bool after = position >= cover_end && last >= cover_end;
                if (!before && !after) continue;
            }
            const unsigned role = art.picture[(art.upside_down ? 31 - y : y) * 32 + (art.flip ? 31 - x : x)];
            if (!role) continue;
            const unsigned nes = tile_nes_color(tiles, art.attributes, role);
            const uint32_t rom = player_color(nes, ram[0xed], star, who);
            const uint32_t color = rainbow ? smb3::rainbow(art.rom_tiles ? rom : colors[role], rainbow_phase + py * 6) :
                art.rom_tiles ? rom : star ? smb3::sprite_color(nes) : smb3::dim(colors[role], light);
            const int i = py * width + px;
            sprite_rows[i] = smb3::sprite_priority(sprite_rows[i], color, art.attributes & 0x20, opaque[i]);
        }
}

// The ROM's own tiles of a player drawn apart from the frame's OAM: the co-op partner as Mario, or
// the first three, its Kuribo's shoe, in their own colors.
void draw_player_tiles(const PlayerTiles &tiles, const uint8_t *ram, int who, int width,
                       const uint8_t *opaque, int count = 6) {
    const bool star = ram[0x553] || ram[0x555];
    for (int slot = count - 1; slot >= 0; --slot) {
        const uint8_t *sprite = tiles.oam + slot * 4;
        if (sprite[0] >= 0xef) continue;
        const int top = tiles.top(slot);
        const int h = cyc_render_line_sprite16(std::clamp(top, 0, Height - 1)) ? 16 : 8;
        for (int y = 0; y < h; ++y) {
            const int py = top + y;
            if (py < -sprite_ceiling || py >= PlayfieldHeight || !(line_mask(py) & 0x10)) continue;
            const auto row = sprite_row(sprite, y, tiles.banks);
            for (int x = 0; x < 8; ++x) {
                const int px = tiles.left[slot] + x;
                const unsigned value = row.pixel(x);
                if (!value || px < 0 || px >= width) continue;
                const int i = py * width + px;
                const unsigned nes = tile_nes_color(tiles, sprite[2], value);
                const uint32_t color = count == 6 ? player_color(nes, ram[0xed], star, who) : smb3::sprite_color(nes);
                sprite_rows[i] = smb3::sprite_priority(sprite_rows[i], color, sprite[2] & 0x20, opaque[i]);
            }
        }
    }
}

// A character standing, for menus, ghosts and bubbles: Selector.png, or its Super form.
std::array<uint32_t, 32 * 32> character_portrait(int index, bool peace = false) {
    std::array<uint32_t, 32 * 32> result{};
    const auto &poses = player_sheet(index, "Selector.png");
    if (poses.width == 64 && poses.height == 32) {
        for (int y = 0; y < 32; ++y)
            for (int x = 0; x < 32; ++x) {
                const uint32_t pixel = poses.at(x + (peace ? 32 : 0), y);
                result[y * 32 + x] = pixel >> 24 ? pixel | 0xff000000 : 0;
            }
        return result;
    }
    smb3::Sprite pixels = original_player;
    if (index == 1) {
        pixels = smb3::campaign_sprite(player_sheet(index, "Campaign.png"), 1, 0x0e);
        if (!smb3::sprite_visible(pixels)) pixels = smb3::luigi_silhouette(original_player);
    }
    if (index >= 2) pixels = player_sprite(index, 1, 0);
    const auto palette = index != 0 ? character_colors(index, 1) : std::array<uint32_t, 4>{
        0, cyc_render_color_value(0x16), cyc_render_color_value(0x36), cyc_render_color_value(0x0f)};
    for (int i = 0; i < 32 * 32; ++i) result[i] = pixels[i] ? palette[pixels[i]] | 0xff000000 : 0;
    return result;
}

// A co-op player who is away: a ghost the lead can touch, or a bubble floating back to the lead.
void draw_away_partner(uint32_t *out, int width, int origin, int camera, const uint8_t *ram) {
    const auto &coop = smb3::coop;
    if (coop.ghost && coop.ghost < 90 && (coop.ghost & 4)) return; // Blinks before it floats away.
    const auto picture = character_portrait(partner_who());
    const int bob = static_cast<int>(std::lround(2 * std::sin(effect_tick * 0.1)));
    const int center_x = origin + coop.away_x - camera;
    const int center_y = coop.away_y - (ram[0x542] * 256 + ram[0x543]) + bob; // Level_VertScrollH, Level_VertScroll
    for (int y = 0; y < 32; ++y)
        for (int x = 0; x < 32; ++x) {
            const uint32_t pixel = picture[y * 32 + x];
            const int px = center_x - 16 + x, py = center_y - 16 + y;
            if (!pixel || px < 0 || px >= width || py < -sprite_ceiling || py >= PlayfieldHeight) continue;
            uint32_t &target = out[py * width + px];
            target = coop.ghost ? smb3::blend(target, (pixel & 0xffffff) | 0x90000000) : pixel;
        }
    if (!coop.bubble) return;
    for (int dy = -17; dy <= 17; ++dy)
        for (int dx = -17; dx <= 17; ++dx) {
            const int distance = dx * dx + dy * dy, px = center_x + dx, py = center_y + dy;
            if (distance > 17 * 17 || px < 0 || px >= width || py < -sprite_ceiling || py >= PlayfieldHeight) continue;
            const bool shine = (dx + 8) * (dx + 8) + (dy + 8) * (dy + 8) <= 6;
            uint32_t &target = out[py * width + px];
            target = smb3::blend(target, shine ? 0xe0ffffffu : distance >= 15 * 15 ? 0xc8e8f8ffu : 0x3090d0ffu);
        }
}

// The crown marks the player the camera follows, as in Super Mario Bros. Wonder.
void draw_crown(uint32_t *out, int width, const PlayerBounds &lead) {
    static constexpr const char *const crown[] = {"g..g..g", "gg.g.gg", "ggggggg", "grgbgrg", "ggggggg"};
    const int left = (lead.left + lead.right + 1) / 2 - 3, top = lead.top - 8;
    auto paint = [&](int x, int y, uint32_t color) {
        if (x >= 0 && x < width && y >= -sprite_ceiling && y < PlayfieldHeight) out[y * width + x] = color;
    };
    for (int y = -1; y <= 5; ++y)
        for (int x = -1; x <= 7; ++x) {
            auto at = [&](int cx, int cy) { return cx >= 0 && cx < 7 && cy >= 0 && cy < 5 && crown[cy][cx] != '.'; };
            if (!at(x, y) && (at(x - 1, y) || at(x + 1, y) || at(x, y - 1) || at(x, y + 1)))
                paint(left + x, top + y, 0xff2a1606);
        }
    for (int y = 0; y < 5; ++y)
        for (int x = 0; x < 7; ++x)
            if (crown[y][x] != '.')
                paint(left + x, top + y, crown[y][x] == 'r' ? 0xffe8402c : crown[y][x] == 'b' ? 0xff4c8cf8 : 0xfff8c838);
}

// Above the top edge the ROM hides a player's rows (Y = $FF) after placing them: their tiles stay, and
// Player_AboveTop ($0544) with Player_SpriteY ($B4) still give the top row's height. The six sprites come
// back 64 rows lower, for a PlayerTiles rise 64 smaller. The top row (slots 3-5) is at the sprite Y and the
// bottom row 16 lower; upside down ($EF bit 7) they swap.
bool raise_hidden_player(const uint8_t *sprites, const uint8_t *ram, std::array<uint8_t, 24> &raised) {
    if (!sprite_ceiling || !(ram[0x544] & 0x80)) return false;
    const int top = int16_t(ram[0x544] << 8 | ram[0xb4]);
    if (top < -64) return false;
    const bool upside_down = ram[0xef] & 0x80;
    std::copy_n(sprites, raised.size(), raised.begin());
    for (int slot = 0; slot < 6; ++slot) {
        const int y = sprites[slot * 4];
        raised[slot * 4] = y == 0xff ? uint8_t(top + ((slot >= 3) != upside_down ? 0 : 16) + 64) :
            y >= 0xf0 ? 0xff : uint8_t(y + 64);
    }
    return true;
}

// The playfield's sprites. out and opaque start at the playfield's first row, with sprite_ceiling rows of
// the picture above it.
void draw_sprites(uint32_t *out, int width, int origin, const uint8_t *ram, const uint8_t *opaque) {
    const int lead_index = lead_character(); // The player in RAM, whose sprites are in OAM.
    sprite_layer.assign(width * (sprite_ceiling + PlayfieldHeight), 0);
    uint32_t *const sprites = sprite_rows = sprite_layer.data() + sprite_ceiling * width;
    const uint8_t *sprites_oam = oam();
    const int first = ram[0x58e] / 4; // Player_SprOff
    const int camera = ram[0x3ef] ? 0 : camera_x(ram);
    const int camera_y = ram[0x542] * 256 + ram[0x543];
    const int player_x = smb3::unwrap(sprites_oam[first * 4 + 3], ram[0x75] * 256 + ram[0x90] - camera);
    std::array<int, 64> positions, tops;
    std::array<bool, 64> grouped{};
    for (int slot = 0; slot < 64; ++slot) {
        positions[slot] = sprites_oam[slot * 4 + 3];
        tops[slot] = sprites_oam[slot * 4] + 1;
    }
    for (int slot = first; slot < std::min(first + 6, 64); ++slot) {
        positions[slot] = smb3::unwrap(positions[slot], player_x);
        grouped[slot] = true;
    }
    for (int object = 0; object < 8; ++object) {
        if (!ram[0x661 + object]) continue;
        const int object_first = ram[0x58f + object] / 4;
        int end = std::min(object_first + 8, 64);
        if (first > object_first) end = std::min(end, first);
        for (int other = 0; other < 8; ++other)
            if (ram[0x661 + other] && ram[0x58f + other] / 4 > object_first)
                end = std::min(end, ram[0x58f + other] / 4);
        const int expected = ram[0x76 + object] * 256 + ram[0x91 + object] - camera;
        const int anchor = smb3::unwrap(ram[0xac + object], expected);
        for (int slot = object_first; slot < end; ++slot) {
            if (grouped[slot] || std::abs(smb3::unwrap(positions[slot], ram[0xac + object]) - ram[0xac + object]) > 32) continue;
            positions[slot] = smb3::unwrap(positions[slot], anchor);
            grouped[slot] = true;
        }
    }
    for (int slot = 0; slot < 64; ++slot) {
        const auto &extra = smb3::displayed_extra_sprites[slot];
        const bool anchored_y = extra.world_y != smb3::NoWorldY;
        if ((width > NativeWidth || anchored_y) && !(slot >= first && slot < first + 6) &&
            extra.y == sprites_oam[slot * 4] && extra.tile == sprites_oam[slot * 4 + 1] &&
            extra.x == sprites_oam[slot * 4 + 3]) {
            positions[slot] = extra.world_x - camera;
            if (anchored_y) tops[slot] = extra.world_y - camera_y + 1;
            grouped[slot] = true;
        }
    }
    if (width > 256 && !ram[0x3ef])
        place_screen_effects(positions, grouped);
    PlayerTiles lead_tiles{sprites_oam + std::min(first, 58) * 4};
    std::array<uint8_t, 24> raised_lead;
    if (first <= 58 && raise_hidden_player(lead_tiles.oam, ram, raised_lead)) {
        lead_tiles.oam = raised_lead.data();
        lead_tiles.rise = -64;
        for (int slot = 0; slot < 6; ++slot) tops[first + slot] = lead_tiles.top(slot);
    }
    for (int slot = 0; slot < 6; ++slot) lead_tiles.left[slot] = origin + positions[std::min(first, 58) + slot];
    const bool holding_wand = ram[0x70a] == 10 && ram[0x7bd] >= 3 && ram[0x7bd] <= 7; // Level_GetWandState
    const PlayerArt lead = first <= 58 ? player_art(ram, lead_index, lead_tiles, holding_wand) : PlayerArt{};
    const bool replacement = lead.visible();
    if (holding_wand && replacement) {
        const auto grip = wand_grip(smb3::reference_form(ram[0xed], ram[0xee]), lead_index);
        const int hand_x = lead.x + (lead.flip ? 31 - grip.x : grip.x);
        for (int slot = 0; slot < 63; ++slot) {
            const uint8_t *left = sprites_oam + slot * 4;
            const uint8_t *right = left + 4;
            // The held wand is two mirrored $99 tiles with the same cycling palette.
            if (left[0] >= 0xef || left[0] != right[0] || left[1] != 0x99 || right[1] != 0x99 ||
                left[2] > 3 || right[2] != (left[2] | 0x40) || right[3] != uint8_t(left[3] + 8)) continue;
            positions[slot] = hand_x - origin - (lead.flip ? 8 : 7);
            positions[slot + 1] = positions[slot] + 8;
            tops[slot] = tops[slot + 1] = lead.y + grip.y - 14;
            grouped[slot] = grouped[slot + 1] = true;
            break;
        }
    }
    const bool rainbow = settings.rainbow_star && ram[0x553]; // Player_StarInv
    const int rainbow_phase = static_cast<int>((cyc_cycle_count() / 29781) & 0xffffff) * 9;
    // The co-op partner, from the sprites its own Player_Update drew, behind everything else.
    // Its RAM view and suit palette are its own; the PPU's palette 0 follows the lead's suit.
    std::array<uint8_t, 2048> partner_ram;
    if (smb3::coop.enabled && smb3::coop_partner_active()) {
        const auto &coop = smb3::coop;
        std::copy_n(ram, partner_ram.size(), partner_ram.begin());
        for (size_t i = 0; i < smb3::CoopRamSize; ++i) partner_ram[smb3::CoopRam[i]] = coop.partner[i];
        const int suit = coop.partner[smb3::Suit];
        PlayerTiles tiles{coop.sprites.data(), coop.banks.data(), smb3::coop_palettes ?
            smb3::coop_palettes + (suit < 2 || suit == 3 ? 0 : std::min(suit, 7)) * 4 : nullptr};
        tiles.rise = coop.scroll_y - ram[0x543]; // Level_VertScroll then and now
        std::array<uint8_t, 24> raised_partner;
        if (raise_hidden_player(tiles.oam, partner_ram.data(), raised_partner)) {
            tiles.oam = raised_partner.data();
            tiles.rise -= 64;
        }
        const int relative_x = smb3::coop_x(coop.partner.data()) - coop.scroll_x;
        for (int slot = 0; slot < 6; ++slot)
            tiles.left[slot] = origin + coop.scroll_x + smb3::unwrap(coop.sprites[slot * 4 + 3], relative_x) - camera;
        const int who = partner_who();
        const PlayerArt art = player_art(partner_ram.data(), who, tiles);
        if (!art.visible()) draw_player_tiles(tiles, partner_ram.data(), who, width, opaque);
        else {
            paint_player(art, tiles, partner_ram.data(), who, width, opaque);
            if (art.shoe) draw_player_tiles(tiles, partner_ram.data(), who, width, opaque, 3);
        }
    }
    // Actors and enemy projectiles above the top edge, from their isolated reruns (src/actors.h).
    for (const auto &above : smb3::displayed_top_sprites) {
        const uint8_t sprite[4] = {0, above.tile, above.attributes, 0};
        const int left = origin + above.world_x - camera, top = above.world_y - camera_y + 1;
        for (int y = 0; y < (cyc_render_line_sprite16(1) ? 16 : 8); ++y) {
            const int py = top + y;
            if (py < -sprite_ceiling || py >= 0) continue;
            const auto row = sprite_row(sprite, y);
            for (int x = 0; x < 8; ++x) {
                const int px = left + x;
                const unsigned value = row.pixel(x);
                if (!value || px < 0 || px >= width) continue;
                const int i = py * width + px;
                const uint32_t color = smb3::sprite_color(sprite_palette(16 + (above.attributes & 3) * 4 + value));
                sprites[i] = smb3::sprite_priority(sprites[i], color, above.attributes & 0x20, opaque[i]);
            }
        }
    }
    // The ROM still controls timing, visibility and priority for every character.
    for (int slot = 63; slot >= 0; --slot) {
        const uint8_t *sprite = sprites_oam + slot * 4;
        const int top = tops[slot], left = origin + positions[slot];
        const bool is_player = !lead.poof && slot >= first + (lead.shoe ? 3 : 0) && slot < first + 6;
        if (is_player && replacement) {
            if (slot == first + 5) paint_player(lead, lead_tiles, ram, lead_index, width, opaque, sprites_oam);
            continue;
        }
        const int h = cyc_render_line_sprite16(std::clamp(top, 0, Height - 1)) ? 16 : 8;
        for (int y = std::max(0, -sprite_ceiling - top); y < h && y + top < PlayfieldHeight; ++y) {
            const int py = top + y;
            if (!(line_mask(py) & 0x10)) continue;
            const auto row = sprite_row(sprite, y);
            for (int x = 0; x < 8 && x + left < width; ++x) {
                const int px = left + x;
                if (px < 0) continue;
                if (!grouped[slot] && sprite[3] + x >= NativeWidth) continue;
                const unsigned value = row.pixel(x);
                const int i = py * width + px;
                if (!value) continue;
                const int palette_index = 16 + (sprite[2] & 3) * 4 + value;
                const unsigned color = sprite_palette(palette_index);
                uint32_t pixel = is_player ? player_color(color, ram) : smb3::sprite_color(color);
                if (is_player && rainbow) pixel = smb3::rainbow(pixel, rainbow_phase + py * 6);
                sprites[i] = smb3::sprite_priority(sprites[i], pixel, sprite[2] & 0x20, opaque[i]);
            }
        }
    }
    uint32_t *const picture = out - sprite_ceiling * width;
    if (settings.shadows)
        smb3::shadow(picture, width, sprite_ceiling + PlayfieldHeight, sprite_layer, 3, 4, opaque - sprite_ceiling * width);
    for (size_t i = 0; i < sprite_layer.size(); ++i)
        if (sprite_layer[i]) picture[i] = sprite_layer[i];
    if (smb3::coop.enabled && smb3::coop.present) {
        if (!smb3::coop_partner_active()) draw_away_partner(out, width, origin, camera, ram);
        if (lead.bounds.visible() && !ram[0xf1]) draw_crown(out, width, lead.bounds);
    }
}

uint32_t recolor(uint32_t pixel, bool sprite = false) {
    const int found = frame_colors.find(pixel);
    if (found < 0) return pixel;
    return sprite ? smb3::sprite_color(found) : smb3::color(found);
}

bool inventory_visible(const uint8_t *ram) {
    return ram[0x5f2] || ram[0x3e6]; // Inventory_Open or InvFlip_Counter
}

constexpr uint32_t HudBand = 0xff111311;

// The status bar's NES black takes the band's black, so the panels sit on one dark strip.
uint32_t hud_color(uint32_t native_pixel) {
    const uint32_t pixel = recolor(native_pixel);
    return pixel == smb3::color(0x0f) ? HudBand : pixel;
}

// A character's initial in the 6 x 5 box of the <M> badge: L for Luigi, T for Toad and Toadette. Mario keeps the ROM's M.
void paint_badge_letter(uint32_t *out, int width, int left, int top, int character) {
    if (character < 1 || character > 3) return;
    static constexpr const char *const letters[][5] = {
        {"oo....", "oo....", "oo....", "oo....", "oooooo"},
        {"oooooo", "..oo..", "..oo..", "..oo..", "..oo.."}};
    static constexpr uint32_t colors[] = {0, 0xffb4e987, 0xffb6dcfc, 0xfffad5ee};
    const auto &letter = letters[character == 1 ? 0 : 1];
    for (int y = 0; y < 5; ++y)
        for (int x = 0; x < 6; ++x)
            if (left + x >= 0 && left + x < width && top + y >= 0 && top + y < Height)
                out[(top + y) * width + left + x] = letter[y][x] == 'o' ? colors[character] : HudBand;
}

// Player 1's badge shows the chosen character's initial in the 6 x 5 box where the ROM draws <M>.
// The letter is only replaced while the bar shows that exact M, so the flip animation is untouched.
void draw_badge(uint32_t *out, int width, int left, const uint32_t *native, const uint8_t *ram) {
    if (!settings.character || (ram[0x726] & 1)) return; // Player 2 keeps the ROM's <L>.
    static constexpr const char *const mario[] = {"o...oo", "oo.ooo", "oooooo", "o.o.oo", "o...oo"};
    auto shows_mario = [&](int top) {
        for (int y = 0; y < 5; ++y)
            for (int x = 0; x < 6; ++x) {
                const uint32_t pixel = recolor(native[(top + y) * NativeWidth + 21 + x]);
                const bool white = pixel == smb3::color(0x30) || pixel == smb3::color(0x20);
                if (white != (mario[y][x] == 'o')) return false;
            }
        return true;
    };
    // The map's status bar sits one row higher than the levels'.
    const int top = shows_mario(212) ? 212 : shows_mario(211) ? 211 : 0;
    if (top) paint_badge_letter(out, width, left + 21, top, settings.character);
}

// "2P [Start] JOIN" in the status bar's letters while player 2 could drop in: in the gap between the
// split panels when it fits, else over the top of the picture, on the band's color or, with the floating
// HUD, in an ink outline like its digits.
void draw_join_hint(uint32_t *out, int width) {
    if (coop.enabled || cyc_cycle_count() >= join_hint_until) return;
    static const smb3::HintArt art = smb3::hint_art(rom, false);
    const char *label = smb3_text("JOIN", "UNIRSE");
    const int total = 16 + 6 + 19 + 6 + 8 * static_cast<int>(std::strlen(label));
    const int gap_left = 6 + 160, gap_right = width - 6 - 88;
    const bool in_band = settings.hud == smb3::HudPanels && gap_right - gap_left >= total + 8;
    const int x = in_band ? (gap_left + gap_right - total) / 2 : (width - total) / 2, y = in_band ? 206 : 6;
    auto put = [&](int px, int py, uint32_t c) { if (px >= 0 && px < width && py >= 0 && py < Height) out[py * width + px] = c; };
    if (!in_band && !hud_floats())
        for (int py = y - 3; py < y + 14; ++py)
            for (int px = x - 4; px < x + total + 4; ++px) put(px, py, HudBand);
    auto text = [&](int px, const char *letters) {
        for (; *letters; ++letters, px += 8) {
            const auto glyph = smb3::menu_glyph(rom, static_cast<unsigned char>(*letters));
            auto ink = [&](int gx, int gy) { return gx >= 0 && gx < 8 && gy >= 0 && gy < 10 && glyph[gy * 8 + gx]; };
            for (int gy = -1; gy < 11; ++gy)
                for (int gx = -1; gx < 9; ++gx) {
                    if (ink(gx, gy)) put(px + gx, y - 1 + gy, 0xfffff9eb);
                    else if (hud_floats() && (ink(gx - 1, gy) || ink(gx + 1, gy) || ink(gx, gy - 1) || ink(gx, gy + 1)))
                        put(px + gx, y - 1 + gy, HudBand);
                }
        }
    };
    text(x, "2P");
    for (int py = 0; py < 11; ++py) // The Start button drawn for the menus' hints
        for (int px = 0; px < 19; ++px)
            if (const uint32_t c = art.icons.at(4 * smb3::HintCell + px, 18 + py); c >> 24) put(x + 22 + px, y + py, c);
    text(x + 47, label);
}

// The status bar as the PPU shows it under the playfield: its tiles, the picture line of its first row,
// and the color of each CHR value, taken from the picture so the panels follow the ROM's fades.
struct StatusBar {
    smb3::StatusTiles tiles{};
    std::array<uint32_t, 4> colors{};
    int top = -1;
};

unsigned status_value(uint8_t tile, int x, int y) {
    if (rom.size() != 393216) return smb3::StatusInk;
    return smb3::tile_pixel(rom.data() + ChrStart + (smb3::StatusChrBank + tile / 64) * 1024 + tile % 64 * 16, x, y);
}

StatusBar read_status_bar(const uint32_t *native) {
    StatusBar bar;
    // The first line showing row 24 with the bar's corner in it. Water levels show row 24 of the other
    // nametable, their pond, just above the bar.
    auto table = [](int line) {
        return static_cast<uint16_t>((cyc_render_line_scroll_y(line) >= Height ? 0x2800 : 0x2000) |
                                     (cyc_render_line_scroll_x(line) & 256 ? 0x400 : 0));
    };
    for (int y = PlayfieldHeight; y < Height && bar.top < 0; ++y) {
        const int scroll = cyc_render_line_scroll_y(y);
        if (scroll % Height / 8 == 24 && cyc_render_nametable(table(y) + 24 * 32 + 1) == smb3::FrameTopLeft)
            bar.top = y - scroll % 8;
    }
    if (bar.top < 0 || bar.top + smb3::StatusRows * 8 > Height) return {};
    for (int row = 0; row < smb3::StatusRows; ++row) {
        // A row's middle line: the split's first line can carry a stray horizontal scroll.
        const uint16_t base = table(bar.top + row * 8 + 4);
        for (int column = 0; column < smb3::StatusColumns; ++column)
            bar.tiles[row * smb3::StatusColumns + column] = cyc_render_nametable(base + (24 + row) * 32 + column);
    }
    if (smb3::status_tile(bar.tiles, 0, 1) != smb3::FrameTopLeft) return {};
    // The top frame's tiles hold all three values. The most common color of each wins: in levels the
    // first line still shows the playfield's backdrop.
    std::array<std::unordered_map<uint32_t, int>, 4> counts;
    for (int y = std::max(0, PlayfieldHeight - bar.top); y < 8; ++y)
        for (int x = 8; x < 24; ++x) {
            const unsigned value = status_value(smb3::status_tile(bar.tiles, 0, x / 8), x % 8, y);
            const uint32_t color = hud_color(native[(bar.top + y) * NativeWidth + x]);
            if (++counts[value][color] > counts[value][bar.colors[value]] || !bar.colors[value]) bar.colors[value] = color;
        }
    return bar;
}

// Each player's color fills the lit arrows and P of their meter in co-op: Mario, Luigi, Toad, Toadette.
uint32_t player_hud_color(int character) {
    static constexpr uint8_t colors[] = {0x16, 0x2a, 0x12, 0x25};
    return smb3::sprite_color(colors[std::clamp(character, 0, 3)]);
}

// The end-of-level cards in the bar's frame. The black around the frame shows the scene, and the cards
// cast the remaster's shadow.
void draw_cards(uint32_t *out, int width, int left, int top, const smb3::TilePanel &panel, const StatusBar &bar) {
    const int w = panel.columns * 8, h = panel.rows * 8;
    // The cards change a few times a level: their pixels and outline are kept until then.
    static std::vector<uint8_t> tiles, values, outside;
    if (panel.tiles != tiles) {
        tiles = panel.tiles;
        values.assign(w * h, 0);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) values[y * w + x] = status_value(panel.at(y / 8, x / 8), x % 8, y % 8);
        outside = smb3::panel_outside(values, w, h);
    }
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const int px = left + x, py = top + y;
            if (px < 0 || px >= width || py < 0 || py >= Height) continue;
            const bool shaded = settings.shadows && x >= 2 && y >= 2 && !outside[(y - 2) * w + x - 2];
            if (!outside[y * w + x]) out[py * width + px] = bar.colors[values[y * w + x]];
            else if (shaded) out[py * width + px] = smb3::blend(out[py * width + px], 0x66000000);
        }
}

// Status bar tiles without the bar's panel, whose color shows the scene. The bar's digits and letters are
// white inside its ink, and the P-meter keeps its colors. The thin $ and x are ink alone: they become a
// gold $ and a white x in an ink outline. In co-op a player's lit arrows and P take their character's
// color, and their badge their initial.
void draw_hud_text(uint32_t *out, int width, int left, int top, const smb3::TilePanel &text, const StatusBar &bar,
                   const std::array<int, 2> &characters, bool tint) {
    const int w = text.columns * 8, h = text.rows * 8;
    std::vector<uint32_t> layer(w * h, 0);
    std::vector<uint8_t> outlined(w * h, 0);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const uint8_t tile = text.at(y / 8, x / 8);
            const int who = text.owner[(y / 8) * text.columns + x / 8], i = y * w + x;
            const unsigned value = status_value(tile, x % 8, y % 8);
            if (value == smb3::StatusPanel) continue;
            if (tile == smb3::CoinSign || tile == smb3::TimesSign) {
                layer[i] = tile == smb3::CoinSign ? smb3::sprite_color(0x27) : bar.colors[smb3::StatusWhite];
                outlined[i] = 1;
            } else {
                const bool lit = tile == 0xee || tile == 0x2c || tile == 0x2d;
                layer[i] = tint && who >= 0 && lit && value == smb3::StatusWhite ? player_hud_color(characters[who]) :
                    bar.colors[value];
            }
        }
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const int px = left + x, py = top + y;
            if (px < 0 || px >= width || py < 0 || py >= Height) continue;
            bool edge = false;
            for (int dy = -1; dy <= 1 && !layer[y * w + x]; ++dy)
                for (int dx = -1; dx <= 1; ++dx)
                    if (x + dx >= 0 && x + dx < w && y + dy >= 0 && y + dy < h && outlined[(y + dy) * w + x + dx]) edge = true;
            if (layer[y * w + x]) out[py * width + px] = layer[y * w + x];
            else if (edge) out[py * width + px] = bar.colors[smb3::StatusInk];
        }
    for (int row = 0; row < text.rows; ++row)
        for (int column = 0; column < text.columns; ++column) {
            const int who = text.owner[row * text.columns + column];
            if (who >= 0 && text.at(row, column) == smb3::BadgeLeft)
                paint_badge_letter(out, width, left + column * 8 + 5, top + row * 8 + 2, characters[who]);
        }
}

// An inventory item in the colors the ROM gives the highlighted one: two 8 x 16 sprites from InvItem's tables
// (left tile at $54B1, right tile at $54BE, its attributes at $54CB, the item's color at $34514).
std::array<uint32_t, 16 * 16> item_icon(unsigned item) {
    std::array<uint32_t, 16 * 16> icon{};
    if (rom.size() != 393216 || item < 1 || item > 13) return icon;
    const uint8_t tiles[] = {rom[0x54b1 + item], rom[0x54be + item]};
    const bool mirrored = rom[0x54cb + item] & 0x40;
    const uint32_t colors[] = {0, smb3::sprite_color(0x30), smb3::sprite_color(rom[0x34514 + item] & 63), smb3::sprite_color(0x0f)};
    for (int half = 0; half < 2; ++half) {
        if (tiles[half] < 0x80 || tiles[half] >= 0xc0) continue;
        for (int y = 0; y < 16; ++y) {
            const uint8_t *chr = rom.data() + ChrStart + smb3::ItemIconChrBank * 1024 + ((tiles[half] & 0xfe) + y / 8 - 0x80) * 16;
            for (int x = 0; x < 8; ++x) {
                icon[y * 16 + half * 8 + x] = colors[smb3::tile_pixel(chr, half && mirrored ? 7 - x : x, y % 8)];
            }
        }
    }
    return icon;
}

// The item whose icon starts with this tile in the inventory's table at $3427C (four tiles per item).
unsigned inventory_item(uint8_t tile) {
    for (unsigned item = 1; rom.size() == 393216 && item <= 13; ++item)
        if (rom[0x3427c + item * 4] == tile) return item;
    return 0;
}

void draw_floating_hud(uint32_t *out, int width, int origin, const uint32_t *native, bool inventory, const uint8_t *ram,
                       bool level) {
    const StatusBar bar = read_status_bar(native);
    if (bar.top < 0) return;
    // The corners keep the last normal bar while the power selector replaces it.
    static smb3::StatusTiles normal{};
    static bool have_normal = false;
    if (smb3::status_bar_normal(bar.tiles)) {
        normal = bar.tiles;
        have_normal = true;
    }
    static_assert(smb3::CoopRam[20] == 0x3dd, "Player_Power is the partner's twentieth byte");
    const bool pair = level && coop.enabled && coop.present;
    const auto lead = smb3::p_meter_tiles(ram[0x3dd], ram[0x15]), partner = smb3::p_meter_tiles(coop.partner[20], ram[0x15]);
    std::vector<std::array<uint8_t, 8>> meters{lead};
    if (pair) meters = coop.partner_is_p1 ? std::vector{partner, lead} : std::vector{lead, partner};
    const std::array<int, 2> characters{settings.character, player2_character()};
    if (have_normal) {
        const auto hud = smb3::floating_hud(normal, level, meters);
        const auto places = smb3::floating_places(width, hud);
        draw_hud_text(out, width, places.left.left, places.left.top, hud.left, bar, characters, pair);
        // The lives' badge shows player 1's initial while it is their turn, as on the bar (draw_badge).
        if (settings.character && !(ram[0x726] & 1))
            paint_badge_letter(out, width, places.left.left + 5, places.left.top + (hud.left.rows - 1) * 8 + 2, settings.character);
        draw_hud_text(out, width, places.right.left, places.right.top, hud.right, bar, characters, false);
        draw_cards(out, width, places.cards.left, places.cards.top, hud.cards, bar);
    }
    if (!inventory || !ram[0x5f2] || ram[0x3e6] != 4) return; // Inventory_Open; $03E6 is 1-3 while it flips, 4 once open
    // The power selector's items, each in its colors, along the bottom edge in the NES's columns. The
    // highlighted one (InvHilite_X, $03E8) has a white outline.
    const int highlighted = (ram[0x3e8] - 72) / 24, top = Height - 20;
    for (int slot = 0; slot < 7; ++slot) {
        const int left = origin + (9 + slot * 3) * 8;
        const auto icon = item_icon(inventory_item(smb3::status_tile(bar.tiles, 1, 9 + slot * 3)));
        auto at = [&](int x, int y) { return x >= 0 && x < 16 && y >= 0 && y < 16 && icon[y * 16 + x]; };
        for (int y = -1; y < 17; ++y)
            for (int x = -1; x < 17; ++x) {
                const int px = left + x, py = top + y;
                if (px < 0 || px >= width || py < 0 || py >= Height) continue;
                if (at(x, y)) out[py * width + px] = icon[y * 16 + x];
                else if (slot == highlighted && (at(x - 1, y) || at(x + 1, y) || at(x, y - 1) || at(x, y + 1)))
                    out[py * width + px] = bar.colors[smb3::StatusWhite];
            }
    }
}

void draw_status_bar(uint32_t *out, int width, int origin, const uint32_t *native, bool inventory, const uint8_t *ram) {
    if (hud_floats()) {
        // Levels show the P-meter; the map and the bonus games (tilesets 15-17) the world and lives.
        draw_floating_hud(out, width, origin, native, inventory, ram, ram[0x70a] > 0 && ram[0x70a] < 15);
        return;
    }
    if (inventory) {
        // The flip and the chest reward both travel across a single continuous panel.
        for (int y = PlayfieldHeight; y < Height; ++y) {
            const uint32_t *source = native + y * NativeWidth;
            uint32_t *row = out + y * width;
            std::fill_n(row, origin, hud_color(source[0]));
            for (int x = 0; x < NativeWidth; ++x) row[origin + x] = hud_color(source[x]);
            std::fill_n(row + origin + NativeWidth, width - origin - NativeWidth, hud_color(source[NativeWidth - 1]));
        }
        draw_badge(out, width, origin, native, ram);
        return;
    }
    if (settings.hud == smb3::HudClassic) { // The NES status bar in one piece, centered on the band.
        std::fill_n(out + PlayfieldHeight * width, (Height - PlayfieldHeight) * width, HudBand);
        for (int y = PlayfieldHeight; y < Height; ++y)
            for (int x = 8; x < NativeWidth; ++x) out[y * width + origin + x] = hud_color(native[y * NativeWidth + x]);
        draw_badge(out, width, origin, native, ram);
        return;
    }
    const int margin = width >= 320 ? 6 : 0;
    std::fill_n(out + PlayfieldHeight * width, (Height - PlayfieldHeight) * width, HudBand);
    for (int y = 196; y < 228; ++y) {
        const uint32_t *source = native + y * NativeWidth;
        uint32_t *row = out + y * width;
        // Levels blank the NES's left 8 pixels to the sky colour; the panel starts after them.
        for (int x = 8; x < 168; ++x) row[margin + x - 8] = hud_color(source[x]);
        for (int x = 0; x < 88; ++x) row[width - margin - 88 + x] = hud_color(source[168 + x]);
    }
    draw_badge(out, width, margin - 8, native, ram);
}

void draw_hud(uint32_t *out, int width, int origin, const uint32_t *native, bool inventory, const uint8_t *ram) {
    draw_status_bar(out, width, origin, native, inventory, ram);
    draw_join_hint(out, width);
}

// The world intro and game over boxes spell MARIO in background tiles. Like the HUD badge, player 1's
// character takes its place in the picture only, so the simulation stays the same for every character.
void draw_player_name(const uint8_t *ram) {
    if (!settings.character || (ram[0x726] & 1)) return; // Player 2 keeps the ROM's LUIGI.
    static constexpr uint8_t mario[] = {0xba, 0xbc, 0xe9, 0xfc, 0xf0};
    static constexpr uint8_t names[][8] = { // The map font; $FE clears the rest of the old name.
        {}, {0xec, 0xda, 0xfc, 0xeb, 0xfc, 0xfe, 0xfe, 0xfe}, {0xea, 0xf0, 0xbc, 0xee, 0xfe, 0xfe, 0xfe, 0xfe},
        {0xea, 0xf0, 0xbc, 0xee, 0xe8, 0xea, 0xea, 0xe8}};
    std::array<int, 4 * 30> starts;
    starts.fill(-2); // -2: row not searched yet, -1: no name in it.
    for (int y = 0; y < PlayfieldHeight; ++y) {
        const int raster_y = cyc_render_line_scroll_y(y), row = raster_y % Height / 8, fine_y = raster_y % Height & 7;
        for (int x = 0; x < NativeWidth; ++x) {
            const int raster_x = (cyc_render_line_scroll_x(y) + x) & 511;
            const uint16_t table = 0x2000 | (raster_y >= Height ? 0x800 : 0) | (raster_x & 256 ? 0x400 : 0);
            int &start = starts[((table >> 10) & 3) * 30 + row];
            if (start == -2) {
                start = -1;
                for (int column = 0; column < 32 && start < 0; ++column) {
                    bool match = true;
                    for (int i = 0; i < 5; ++i)
                        match &= cyc_render_nametable(table + row * 32 + ((column + i) & 31)) == mario[i];
                    if (match) start = column;
                }
            }
            const int column = (raster_x & 255) / 8, letter = (column - start) & 31;
            if (start < 0 || letter >= 8) continue;
            const uint16_t pattern = cyc_render_line_bg_table(y) + names[settings.character][letter] * 16 + fine_y;
            const unsigned shift = 7 - (raster_x & 7);
            // chr_byte reads the playfield's banks; the status bar switches them later in the frame.
            const unsigned value = ((chr_byte(pattern) >> shift) & 1) | (((chr_byte(pattern + 8) >> shift) & 1) << 1);
            const uint8_t attribute = cyc_render_nametable(table + 0x3c0 + row / 4 * 8 + column / 4);
            const unsigned palette = (attribute >> ((row & 2 ? 4 : 0) | (column & 2 ? 2 : 0))) & 3;
            background[y * NativeWidth + x] = cyc_render_color_value(cyc_render_palette(value ? palette * 4 + value : 0));
        }
    }
}

// How far the ROM's fade has dimmed the first background palette: 255 at full brightness.
unsigned palette_fade_light() {
    uint8_t current[4];
    for (int i = 0; i < 4; ++i) current[i] = sprite_palette(i);
    return frame_snapshot.valid && frame_snapshot.cart_size >= 0x1dfe ?
        smb3::sprite_palette_light(current, frame_snapshot.cart.data() + 0x1dde) : 255;
}

// A darker copy of the scenery below and to the right of a floating board or panel.
void drop_shadow(uint32_t *out, int width, int left, int top, int right, int bottom) {
    for (int y = std::max(0, top + 4); y < std::min(Height, bottom + 4); ++y)
        for (int x = std::max(0, left + 4); x < std::min(width, right + 4); ++x)
            out[y * width + x] = smb3::blend(out[y * width + x], 0x5a141c24);
}

void draw_map(uint32_t *out, int width, int origin, const uint32_t *native, const uint8_t *ram) {
    draw_player_name(ram);
    const unsigned map_power = ram[0x3f3];
    const bool cloud_power = map_power == 7;
    // The first color to reach the top count wins a tie, the same on every standard library.
    std::unordered_map<uint32_t, int> counts;
    uint32_t ground = 0;
    int maximum = 0;
    for (int y = 32; y < 184; ++y)
        for (int x = 16; x < 240; ++x) {
            const uint32_t pixel = background[y * 256 + x];
            if (++counts[pixel] > maximum) { maximum = counts[pixel]; ground = pixel; }
        }
    const uint32_t ground_color = recolor(ground);
    // The remastered board floats over its world's scenery and follows the ROM's palette fades.
    const unsigned light = palette_fade_light();
    const int drop = panel_drop();
    uint32_t *const board = out + drop * width;
    if (settings.enhanced) {
        const int world = std::min<int>(ram[0x727], 7);
        const int tick = static_cast<int>((cyc_cycle_count() / 29781) & 0x3fffffff);
        backdrop(out, width, camera_x(ram) - origin, 239, smb3::level_backdrop(world, 0, 0, 0, 0x21, 0), tick, scene_lift());
        drop_shadow(board, width, origin + 9, 25, origin + 245, 188);
    }
    for (int y = 0; hud_floats() && y < Height; ++y)
        if (y < drop || y >= drop + PlayfieldHeight)
            for (int x = 0; x < width; ++x)
                out[y * width + x] = settings.enhanced ? smb3::dim(out[y * width + x], light) : 0xffffedca;
    std::vector<uint8_t> decoration(width * PlayfieldHeight, 0);
    for (int y = 0; y < PlayfieldHeight; ++y)
        for (int x = 0; x < width; ++x) {
            const int source_x = x - origin;
            const bool shadow = source_x >= 13 && source_x < 249 && y >= 29 && y < 192;
            uint32_t pixel = !settings.enhanced ? (shadow ? 0xffd4b89a : 0xffffedca) : smb3::dim(board[y * width + x], light);
            if (source_x >= 10 && source_x < 246 && y >= 26 && y < 190) pixel = smb3::dim(0xffe4b18a, light);
            if (source_x >= 12 && source_x < 244 && y >= 28 && y < 188) pixel = smb3::dim(0xff292823, light);
            if (source_x >= 14 && source_x < 242 && y >= 30 && y < 186) pixel = ground_color;
            if (source_x >= 16 && source_x < 240 && y >= 32 && y < 184) {
                const uint32_t source = background[y * 256 + source_x];
                pixel = recolor(source);
                decoration[y * width + x] = source != ground;
            }
            board[y * width + x] = pixel;
        }
    if (settings.shadows) smb3::shadow(board, width, PlayfieldHeight, decoration, 2, 3);
    auto &sprites = sprite_layer;
    sprites.assign(width * PlayfieldHeight, 0);
    const uint8_t *data = oam();
    const uint8_t *native_opaque = cyc_frame_bg_opaque();
    const int current = ram[0x726] & 1;
    const int expected = ram[0x77 + current] * 256 + ram[0x79 + current] - camera_x(ram);
    // The world intro and GAME OVER boxes show the small player facing front in slots 33 and 34:
    // tiles $2D and $2F, or $61 mirrored.
    const uint8_t left_tile = data[33 * 4 + 1], right_tile = data[34 * 4 + 1];
    const bool boxed = data[35 * 4] >= PlayfieldHeight && data[33 * 4] < PlayfieldHeight &&
        ((left_tile == 0x61 && right_tile == 0x61) || (left_tile == 0x2d && right_tile == 0x2f));
    const uint8_t *player = data + (boxed ? 33 : 35) * 4;
    const int player_x = boxed ? player[3] : smb3::unwrap(player[3], expected);
    const int pose = boxed ? 2 :
        smb3::map_pose(map_power, player[1], player[2], ram[0x8c + current] != 0, ram[0x15] & 8);
    const unsigned form = pose >= 2 ? 0 : map_power == 8 ? 3 : map_power <= 6 ? map_power : 0;
    const Image *map_sheet = settings.character && pose >= 0 && player[0] < PlayfieldHeight ?
        &player_sheet(settings.character, "Map.png") : nullptr;
    const bool has_map_art = map_sheet && map_sheet->width == 192 && map_sheet->height == 224;
    smb3::Sprite fallback{};
    if (map_sheet && !has_map_art && pose < 2) {
        const unsigned cell = form == 0 ? 19 + pose : form < 3 ? 18 + pose : pose;
        fallback = player_sprite(settings.character, form, cell);
    }
    const bool replacement = has_map_art || smb3::sprite_visible(fallback);
    const int last_replaced_slot = cloud_power ? 34 : 36;
    const auto colors = character_colors(settings.character, form);
    auto paint_map_player = [&]() {
        const int left = origin + player_x - 8, top = player[0] + 1 - 16 - (cloud_power ? 16 : 0);
        const int palette_index = 16 + (player[2] & 3) * 4;
        uint8_t palette[4];
        for (int i = 0; i < 4; ++i) palette[i] = sprite_palette(palette_index + i);
        // The warp can leave Fade_State set after the PPU has restored the map palette.
        const unsigned light = frame_snapshot.valid && frame_snapshot.cart_size >= 0x1dfe ?
            smb3::sprite_palette_light(palette, frame_snapshot.cart.data() + 0x1dde + palette_index) : 255;
        for (int y = 0; y < 32; ++y)
            for (int x = 0; x < 32; ++x) {
                const int px = left + x, py = top + y, source_x = px - origin;
                if (px < 0 || px >= width || source_x < 0 || source_x >= NativeWidth || py < 0 || py >= PlayfieldHeight ||
                    !(cyc_render_line_mask(py) & 0x10)) continue;
                const uint32_t pixel = has_map_art ? map_sheet->at(pose * 32 + x, form * 32 + y) :
                    colors[fallback[y * 32 + x]];
                if (!(pixel >> 24)) continue;
                const unsigned role = has_map_art ? smb3::character_role(pixel, form, true) : fallback[y * 32 + x];
                const uint32_t color = ram[0x3f2] ? smb3::sprite_color(palette[role]) : smb3::dim(pixel, light);
                const int dest = py * width + px;
                sprites[dest] = smb3::sprite_priority(sprites[dest], color, player[2] & 0x20,
                    native_opaque[py * NativeWidth + source_x]);
            }
    };
    for (int slot = 63; slot >= 0; --slot) {
        if (replacement && slot >= 33 && slot <= last_replaced_slot) {
            if (slot == last_replaced_slot) paint_map_player();
            continue;
        }
        const uint8_t *sprite = data + slot * 4;
        const bool player_slot = slot >= 33 && slot <= 36;
        const int column = player_slot ? smb3::unwrap(sprite[3], player_x) : sprite[3];
        const int top = sprite[0] + 1, left = origin + column;
        for (int y = 0; y < 16 && top + y < PlayfieldHeight; ++y) {
            const auto row = sprite_row(sprite, y);
            for (int x = 0; x < 8 && left + x < width; ++x) {
                if (left + x < 0 || column + x < 0 || column + x >= 256) continue;
                const unsigned value = row.pixel(x);
                if (!value) continue;
                const unsigned color = sprite_palette(16 + (sprite[2] & 3) * 4 + value);
                const uint32_t pixel = smb3::sprite_color(player_slot && !cloud_power && !ram[0x3f2] &&
                    (color == 0x16 || color == 0x2a) ?
                    (settings.character ? 0x2a : 0x16) : color);
                const int dest = (top + y) * width + left + x;
                sprites[dest] = smb3::sprite_priority(sprites[dest], pixel, sprite[2] & 0x20,
                    native_opaque[(top + y) * 256 + column + x]);
            }
        }
    }
    if (settings.shadows) smb3::shadow(board, width, PlayfieldHeight, sprites);
    for (size_t i = 0; i < sprites.size(); ++i) if (sprites[i]) board[i] = sprites[i];
    draw_hud(out, width, origin, native, inventory_visible(ram), ram);
}

struct TitleSpritePatch {
    static constexpr int Size = 32;
    static constexpr uint32_t RevealBackground = 1;
    int left = 0, top = 0;
    std::array<uint32_t, Size * Size> pixels{};

    uint32_t at(int x, int y) const {
        x -= left;
        y -= top;
        return x >= 0 && x < Size && y >= 0 && y < Size ? pixels[y * Size + x] : 0;
    }
};

TitleSpritePatch title_luigi(const uint8_t *ram) {
    TitleSpritePatch patch;
    if (ram[0xde] > 1 || ram[0xc2] != 1 || ram[0xc4] != 0x28) return patch;
    constexpr int first = 0x28 / 4, last = first + 5, size = TitleSpritePatch::Size;
    const auto *data = oam();
    const auto *opaque = cyc_frame_bg_opaque();
    patch.left = static_cast<int8_t>(ram[0x76]) * 256 + ram[0x86] - 8;
    patch.top = static_cast<int8_t>(ram[0x7e]) * 256 + ram[0x8e] + 1;
    const int left = std::max(0, patch.left), right = std::min(NativeWidth, patch.left + size);
    const int top = std::max(0, patch.top), bottom = std::min(PlayfieldHeight, patch.top + size);
    if (left >= right || top >= bottom) return patch;

    auto visit_sprite = [&](int slot, const auto &paint) {
        const auto *sprite = data + 4 * slot;
        const int x0 = sprite[3], y0 = sprite[0] + 1;
        for (int y = std::max(top, y0); y < std::min(bottom, y0 + 16); ++y) {
            const uint8_t mask = cyc_render_line_mask(y);
            if (!(mask & 0x10)) continue;
            const int clip = mask & 4 ? left : std::max(left, 8);
            const auto row = sprite_row(sprite, y - y0);
            for (int x = std::max(clip, x0); x < std::min(right, x0 + 8); ++x) {
                const unsigned role = row.pixel(x - x0);
                if (role) paint(x, y, role, sprite[2]);
            }
        }
    };
    auto index = [&](int x, int y) { return (y - patch.top) * size + x - patch.left; };
    smb3::Sprite original{};
    for (int slot = last; slot >= first; --slot) {
        visit_sprite(slot, [&](int x, int y, unsigned role, uint8_t) { original[index(x, y)] = role; });
    }
    if (!smb3::sprite_visible(original)) return patch;

    const bool falling = ram[0xb6] && !(ram[0x9e] & 0x80);
    auto sprite = smb3::campaign_sprite(player_sheet(1, "Campaign.png"), 1, smb3::title_luigi_frame(ram[0xc0], falling));
    const uint8_t flags = ram[0xb8];
    if (!smb3::sprite_visible(sprite)) sprite = smb3::luigi_silhouette(original);
    else if (!(flags & 0x40)) {
        for (int y = 0; y < size; ++y) std::reverse(sprite.begin() + y * size, sprite.begin() + (y + 1) * size);
    }

    // Repaint only the pixels covered by one of Luigi's silhouettes, in OAM order.
    for (int slot = 63; slot >= 0; --slot) {
        if (slot >= first && slot <= last) {
            if (slot != last) continue;
            for (int y = top; y < bottom; ++y)
                for (int x = left; x < right; ++x) {
                    const int i = index(x, y);
                    const uint8_t mask = cyc_render_line_mask(y);
                    if (!sprite[i] || !(mask & 0x10) || (x < 8 && !(mask & 4))) continue;
                    patch.pixels[i] = smb3::sprite_color(sprite_palette(20 + sprite[i]));
                }
            continue;
        }
        visit_sprite(slot, [&](int x, int y, unsigned role, uint8_t attributes) {
            const int i = index(x, y);
            if (!original[i] && !sprite[i]) return;
            const auto color = smb3::sprite_color(sprite_palette(16 + (attributes & 3) * 4 + role));
            patch.pixels[i] = smb3::sprite_priority(patch.pixels[i], color, attributes & 0x20, opaque[y * NativeWidth + x]);
        });
    }
    for (size_t i = 0; i < patch.pixels.size(); ++i)
        if (original[i] && !patch.pixels[i]) patch.pixels[i] = TitleSpritePatch::RevealBackground;
    return patch;
}

bool in_title(const uint8_t *ram) {
    // The credits share this raster mode and use a different background CHR bank.
    return ram[0x101] == 0x20 && ram[0x719] == 0x78;
}

// The CONTINUE / END box after a game over (GameOver_DoMenu, PRG010) takes only START, which the
// remaster otherwise keeps for its pause menu: GameOver_State ($0728) is 1 and the cursor is drawn
// at Sprite_RAM+$94 with tile $6F, X $68 and Y $60 or $68.
bool game_over_menu(const uint8_t *ram) {
    return ram[0x728] == 1 && ram[0x295] == 0x6f && ram[0x297] == 0x68 && (ram[0x294] == 0x60 || ram[0x294] == 0x68);
}

void draw_title(uint32_t *out, int width, int origin, const uint8_t *ram) {
    const uint32_t stage = cyc_render_color_value(sprite_palette(0));
    const uint32_t backdrop = smb3::color(sprite_palette(0));
    const auto luigi = title_luigi(ram);
    // The native intro skip also loads the old menu. Its three text rows share the same tile span.
    const bool native_menu = frontend.active && ram[0xde] >= 2;
    const uint8_t *data = oam();
    const auto *cursor = data + 60 * 4;
    // The intro's actors are the title objects: X low $85, X high $75, Y $8D. Each sprite moves with
    // its nearest one, so an actor never comes apart where title_actor_x stretches the sides.
    struct TitleActor { int x, y, shift; };
    std::vector<TitleActor> actors;
    for (int i = 0; i < 8; ++i)
        if (!ram[0x75 + i]) actors.push_back({ram[0x85 + i], ram[0x8d + i], smb3::title_actor_x(ram[0x85 + i], origin) - ram[0x85 + i]});
    auto shift_at = [&](int column, int y) {
        int shift = 0, nearest = 24; // Farther than that: not an actor (the native menu's cursor)
        for (const auto &actor : actors) {
            const int distance = std::abs(column - actor.x - 8) + std::abs(y - actor.y - 12) / 2;
            if (distance < nearest) { nearest = distance; shift = actor.shift; }
        }
        return shift;
    };
    // Mario's and Luigi's six sprites each start at the OAM offsets in $C3 and $C4 (title objects 0 and
    // 1); a tail or a hand can reach nearer another object, such as a stomped Goomba's.
    auto player_shift = [&](int player) { return smb3::title_actor_x(ram[0x85 + player], origin) - ram[0x85 + player]; };
    auto slot_shift = [&](int slot, int column, int y) {
        for (int player = 0; player < 2; ++player)
            if (!ram[0x75 + player] && slot >= ram[0xc3 + player] / 4 && slot < ram[0xc3 + player] / 4 + 6)
                return player_shift(player);
        return shift_at(column, y);
    };
    // The sprites come from OAM, not from the picture: a sprite pixel the color of the NES background
    // behind it would vanish where the wide layout moved that background away.
    static std::vector<uint32_t> sprites;
    static std::vector<int> shifts;
    sprites.assign(NativeWidth * Height, 0);
    shifts.assign(NativeWidth * Height, 0);
    const uint8_t *opaque = cyc_frame_bg_opaque();
    for (int slot = 63; slot >= 0; --slot) {
        const uint8_t *sprite = data + slot * 4;
        const int left = sprite[3], top = sprite[0] + 1, shift = slot_shift(slot, left + 4, top + 8);
        for (int y = 0; y < 16 && top + y < Height; ++y) {
            const uint8_t mask = cyc_render_line_mask(top + y);
            if (!(mask & 0x10)) continue;
            const auto row = sprite_row(sprite, y);
            for (int x = 0; x < 8 && left + x < NativeWidth; ++x) {
                const unsigned value = row.pixel(x);
                if (!value || (left + x < 8 && !(mask & 4))) continue;
                const int i = (top + y) * NativeWidth + left + x;
                const uint32_t color = smb3::sprite_color(sprite_palette(16 + (sprite[2] & 3) * 4 + value));
                sprites[i] = smb3::sprite_priority(sprites[i], color, sprite[2] & 0x20, opaque[i]);
                shifts[i] = shift;
            }
        }
    }
    const int luigi_shift = player_shift(1);
    static std::vector<uint32_t> actor_layer;
    actor_layer.assign(width * Height, 0);
    for (int y = 0; y < Height; ++y)
        for (int column = 0; column < NativeWidth; ++column) {
            const int i = y * NativeWidth + column;
            uint32_t pixel = sprites[i];
            int shift = shifts[i];
            if (native_menu && cursor[1] == 0xdf && cursor[3] == 72 && (cursor[0] == 151 || cursor[0] == 167) &&
                column >= 72 && column < 80 && y > cursor[0] && y <= cursor[0] + 16) pixel = 0;
            if (const uint32_t replacement = luigi.at(column, y)) {
                pixel = replacement == TitleSpritePatch::RevealBackground ? 0 : replacement;
                shift = luigi_shift;
            }
            const int x = origin + column + shift;
            if (pixel && x >= 0 && x < width) actor_layer[y * width + x] = pixel;
        }
    auto actor_at = [&](int x, int y) { return x >= 0 && x < width && y >= 0 ? actor_layer[y * width + x] : 0; };
    const int curtain_height = ram[0xde] == 0 ? PlayfieldHeight : 24;
    const bool curtain_visible = sprite_palette(3) != sprite_palette(0);
    // The intro scrolls the whole scene in. Pieces are placed by the background row each line shows.
    const int scene_scroll = cyc_render_line_scroll_y(150) - 150;
    // Shrubs and the right hills' shadow take the left hill's own colors, so they follow its fades: a
    // light and a dark triangle texel and its black shadow.
    auto hill_texel = [&](int x, int bg_y) {
        const int y = bg_y - scene_scroll;
        return y >= 0 && y < Height ? background[y * NativeWidth + x] : stage;
    };
    const uint32_t hill_light = hill_texel(16, 152), hill_dark = hill_texel(16, 159), hill_black = hill_texel(40, 152);
    // The blocks are not in the title's palette: they fade as much as the hills' light green ($2A) has.
    auto brightness = [](uint32_t c) { return ((c >> 16) & 255) + ((c >> 8) & 255) + (c & 255); };
    const unsigned scene_light = std::min(255u, 255 * brightness(recolor(hill_light)) / brightness(smb3::color(0x2a)));
    const int shrub_top = PlayfieldHeight - smb3::TitleShrubSize;
    // 1-1's floor shrub (tileset 1 metatile $86, patterns in CHR bank 8) in the hills' greens.
    auto shrub = [&](int x, int y) {
        const unsigned pattern = rom[15 * 8192 + ((x / 8) * 2 + y / 8) * 256 + 0x86];
        const unsigned value = smb3::tile_pixel(rom.data() + ChrStart + 8 * 1024 + pattern * 16, x & 7, y & 7);
        return value == 0 ? stage : value == 1 ? hill_black : value == 2 ? hill_light : hill_dark;
    };
    const smb3::TitleLayout layout = smb3::title_layout(width);
    // Two "?" blocks: the pack's, or the ROM's metatile $60 (patterns $98-$9B of CHR bank $60) in 1-1's
    // palette 1. They hang over the floor at the right of a wide layout.
    static const Image no_art;
    const Image &block_art = settings.enhanced ? image("Blocks/QuestionBlock.png") : no_art;
    const int block_frame = static_cast<int>((cyc_cycle_count() / 29781 / 12) & 3) * 16;
    auto question_block = [&](int x, int y) -> uint32_t {
        if (!block_art.empty()) return block_art.at(block_frame + x, y);
        const uint8_t *chr = rom.data() + ChrStart + 0x60 * 1024 + (0x98 + (x / 8) * 2 + y / 8 - 0x80) * 16;
        static constexpr uint8_t colors[] = {0, 0x0f, 0x36, 0x27};
        const unsigned value = smb3::tile_pixel(chr, x & 7, y & 7);
        return value ? smb3::color(colors[value]) : 0;
    };
    for (int y = 0; y < Height; ++y) {
        const auto *row = background.data() + y * NativeWidth;
        const int bg_y = cyc_render_line_scroll_y(y);
        const bool floor = y >= PlayfieldHeight;
        const bool fabric = curtain_visible && !floor && cyc_render_line_scroll_y(y) < curtain_height &&
                            smb3::stage_repeating_row(row);
        const bool restore_left = native_menu && !(cyc_render_line_mask(y) & 2);
        const int tile_row = y / 8;
        const uint8_t *left_tile = nullptr;
        int left_palette = 0;
        if (restore_left && !floor && !fabric) {
            const auto pattern = cyc_render_nametable(0x2000 + tile_row * 32);
            left_tile = rom.data() + ChrStart + 0x78 * 1024 + pattern * 16;
            const auto attribute = cyc_render_nametable(0x23c0 + tile_row / 4 * 8);
            left_palette = ((attribute >> (tile_row & 2 ? 4 : 0)) & 3) * 4;
        }
        // The NES picture's own color at a column inside it.
        auto scene = [&](int column) {
            const bool menu_text = native_menu && column >= 80 && column < 184 &&
                (y / 8 == 19 || y / 8 == 21 || y / 8 == 23);
            if (menu_text) return stage;
            if (restore_left && column < 8) {
                // Skipping the intro enables the NES left-column clip, which would leave a seam in widescreen.
                if (!left_tile) return row[smb3::StagePatternPeriod + column];
                const int color = smb3::tile_pixel(left_tile, column, y & 7);
                return color ? cyc_render_color_value(sprite_palette(left_palette + color)) : stage;
            }
            return row[column];
        };
        // What a wide layout shows at a column of the picture, in NES columns.
        auto spread = [&](int column) {
            for (const auto &piece : layout.pieces) {
                const int x = column - piece.left + piece.x0, source_y = bg_y - piece.top + piece.y0;
                const int screen_y = y + source_y - bg_y;
                if (x < piece.x0 || x >= piece.x1 || source_y < piece.y0 || source_y >= piece.y1 ||
                    screen_y < 0 || screen_y >= Height) continue;
                const uint32_t art = screen_y == y ? scene(x) : background[screen_y * NativeWidth + x];
                if (art != stage) return art;
            }
            // The right hills end at the NES screen's edge; their shadow, as the left hills' falls, is
            // their silhouette 16 pixels right and 8 down.
            const int shadow_x = column - layout.right_hills_shift;
            if (layout.wide && shadow_x >= NativeWidth && shadow_x < NativeWidth + 16 && bg_y >= 104 && bg_y < PlayfieldHeight &&
                y - 8 >= 0 && background[(y - 8) * NativeWidth + shadow_x - 16] != stage) return hill_black;
            if (bg_y >= shrub_top && bg_y < PlayfieldHeight)
                for (const auto &row_of : layout.shrubs) {
                    const int x = column - row_of.left;
                    if (x >= 0 && x < row_of.count * smb3::TitleShrubSize)
                        if (const uint32_t art = shrub(x % smb3::TitleShrubSize, bg_y - shrub_top); art != stage) return art;
                }
            for (const auto &piece : layout.pieces) // A piece that moved away leaves the stage
                if (piece.moves && bg_y >= piece.y0 && bg_y < piece.y1 && column >= piece.x0 && column < piece.x1) return stage;
            return column >= 0 && column < NativeWidth ? scene(column) : stage;
        };
        for (int x = 0; x < width; ++x) {
            const int column = x - origin;
            const int sample = smb3::StagePatternPeriod + smb3::wrap(column, smb3::StagePatternPeriod);
            const bool own = column >= 0 && column < NativeWidth && !(restore_left && column < 8);
            const uint32_t art = floor || fabric ? row[own ? column : sample] : spread(column);
            uint32_t pixel = recolor(art);
            if (floor) {
                if (pixel == smb3::color(0x0f)) pixel = smb3::StageInk;
                else if (pixel == smb3::color(0x30) || pixel == smb3::color(0x20)) pixel = smb3::StageIvory;
            } else if (fabric) {
                pixel = smb3::stage_fabric(pixel, column);
            } else if (art == stage) {
                pixel = smb3::stage_backdrop(backdrop, x, y, width, PlayfieldHeight, 0); // Flat, as the NES
            }
            const int block_x = column - layout.blocks_left, block_y = bg_y - layout.blocks_top;
            if (layout.wide && !floor && !fabric && block_x >= 0 && block_x < 32 && block_y >= 0 && block_y < 16 &&
                art == stage && hill_light != stage)
                if (const uint32_t block = question_block(block_x & 15, block_y); block >> 24) pixel = smb3::dim(block, scene_light);
            const uint32_t actor = actor_at(x, y);
            if (actor) pixel = actor;
            else if (settings.shadows && !floor && !fabric && art == stage && actor_at(x - 3, y - 4))
                pixel = smb3::blend(pixel, 0x55000000);
            out[y * width + x] = pixel;
        }
    }
}

int compose_game(uint32_t *out, int width, int height, int native_x0, const uint32_t *native, void *) {
    if (height != Height) return 0;
    const uint8_t *ram = frame_snapshot.valid ? frame_snapshot.ram.data() : cyc_cpu_ram();
    const bool title = in_title(ram);
    const bool starting = cyc_cycle_count() < 300000 || (frontend.active && frontend.screen == smb3::Screen::Intro);
    if ((title || starting) && !(cyc_render_line_mask(80) & 0x18)) {
        std::fill_n(out, width * Height, smb3::StageInk);
        return 1;
    }
    if (!cyc_render_background(background.data())) return 0;
    frame_colors.clear();
    for (unsigned color = 0; color < 64; ++color) frame_colors.add(cyc_render_color_value(color), color);
    const int tileset = ram[0x70a], world = std::min<int>(ram[0x727], 7);
    bool black = true;
    for (int i = 0; i < 32; ++i)
        if ((cyc_render_palette(i) & 15) < 13 && cyc_render_palette(i) != 0x0f) black = false;
    if (black) return 0;
    if (title) {
        cyc_render_set_native_origin(native_x0);
        draw_title(out, width, native_x0, ram);
        return 1;
    }
    static std::array<uint32_t, 64> console_colors;
    for (unsigned color = 0; color < 64; ++color) console_colors[color] = cyc_render_color_value(color);
    if (!settings.enhanced) smb3::classic_palette = console_colors.data(); // compose() restores the remaster's.
    if (ram[0x101] == 0x20) {
        cyc_render_set_native_origin(native_x0);
        for (int y = 0; y < Height; ++y) {
            std::unordered_map<uint32_t, int> counts;
            uint32_t stage = background[y * 256];
            int maximum = 0;
            for (int x = 0; x < 256; ++x) {
                const uint32_t pixel = background[y * 256 + x];
                if (++counts[pixel] > maximum) { maximum = counts[pixel]; stage = pixel; }
            }
            for (int x = 0; x < width; ++x) {
                const int column = x - native_x0;
                const int repeat = y >= 192 ? 32 : 16;
                const int sample = smb3::wrap(column, repeat);
                const int source = y * 256 + std::clamp(column, 0, 255);
                if (column >= 0 && column < 256)
                    out[y * width + x] = recolor(native[source], native[source] != background[source]);
                else out[y * width + x] = recolor(y >= 192 || y < 24 ? background[y * 256 + sample] : stage);
            }
        }
        return 1;
    }
    const bool level = tileset > 0 && tileset < 15 && (cyc_render_line_mask(80) & 8);
    const bool map = tileset == 0 && ram[0x101] == 0 && ram[0x729] < 0x11;
    if (map) { draw_map(out, width, native_x0, native, ram); return 1; }
    const bool toad_house = tileset == 7;
    size_t cart_size = frame_snapshot.cart_size;
    const uint8_t *cart = frame_snapshot.valid ? frame_snapshot.cart.data() : cyc_cart_ram(&cart_size);
    const bool horizontal = level && !ram[0x3ef];
    const int end = std::min<int>(ram[0x22] + 1, 15) * NativeWidth;
    const bool rebuild = horizontal && cart && cart_size >= size_t(end / NativeWidth * LevelScreenTiles) &&
                         rom.size() == 393216;
    const int camera = horizontal ? camera_x(ram) : 0;
    const int goal_x = horizontal ? smb3::goal_position(cart, cart_size) : -1;
    const int edge = rebuild && goal_x >= 0 && goal_x < end ? goal_edge(cart, goal_x) : -1;
    const bool course_clear = level && cart && cart_size > 0x1974 && (cart[0x1974] & 0x80);
    const bool result_text = course_clear && ram[0x71a] == ResultChrBank;
    const bool bonus_scene = course_clear && ram[0x719] == ResultChrBank;
    const int origin = horizontal ? smb3::level_origin(camera, width, end, goal_x) : native_x0;
    cyc_render_set_native_origin(origin);
    const int layout = cart && cart_size > 0x1ebd ? cart[0x1ebd] : 0;
    // Pal_Data keeps the room's original backdrop color through fades and palette effects.
    const unsigned background_color = cart && cart_size > 0x1dde ? cart[0x1dde] : sprite_palette(0);
    // The bonus games (intro, Spade sliders, N-Spade cards) frame a panel on black, like the map's
    // board. The remaster floats the panel over its world's scenery instead.
    const bool bonus_panel = tileset >= 15 && tileset <= 17;
    const smb3::Backdrop style = bonus_panel ? smb3::level_backdrop(world, 0, 0, 0, 0x21, 0) :
        smb3::level_backdrop(world, tileset, layout, ram[0x462], background_color, ram[0x73a]);
    const int tick = static_cast<int>((cyc_cycle_count() / 29781) & 0x3fffffff);
    // The scenery follows the ROM's fades, which dim the room's palette, down to a blank screen.
    const unsigned light = std::min(level ? scenery_light(ram) : 255u, palette_fade_light());
    const uint8_t *native_opaque = cyc_frame_bg_opaque();
    // The panel spans every pixel of the picture that is not black. The Spade game surrounds it with
    // black tiles and hides the sliding rows' wraparound under black sprites.
    const uint32_t panel_black = cyc_render_color_value(0x0f);
    int panel_left = NativeWidth, panel_top = PlayfieldHeight, panel_right = 0, panel_bottom = 0;
    for (int y = 0; bonus_panel && y < PlayfieldHeight; ++y)
        for (int x = 0; x < NativeWidth; ++x)
            if (native[y * NativeWidth + x] != panel_black) {
                panel_left = std::min(panel_left, x);
                panel_right = std::max(panel_right, x + 1);
                panel_top = std::min(panel_top, y);
                panel_bottom = std::max(panel_bottom, y + 1);
            }
    // With the floating HUD the playfield sits on the picture's bottom edge (the bonus games' panel in the
    // middle), and the room goes on above it.
    const int lift = bonus_panel ? panel_drop() : scene_lift();
    if (bonus_scene) std::fill_n(out, width * scene_height(), GoalBlack);
    else {
        if (settings.enhanced)
            backdrop(out, width, camera - origin, horizontal ? ram[0x543] : 239, style, tick, scene_lift());
        else {
            std::fill_n(out, width * scene_height(), smb3::color(background_color));
            ambient_particles(out, width, camera - origin, tick, style.atmosphere);
        }
        if (light < 255) // Fully dark, it takes the black the native picture shows.
            for (int i = 0; i < width * Height; ++i) out[i] = light ? smb3::dim(out[i], light) : smb3::color(0x0f);
        if (settings.enhanced && panel_left < panel_right)
            drop_shadow(out, width, origin + panel_left, panel_top + lift, origin + panel_right, panel_bottom + lift);
    }
    const int rows = level ? scene_height() : Height;
    static std::vector<uint8_t> opaque;
    static std::vector<uint32_t> terrain, water;
    opaque.assign(width * rows, 0);
    terrain.assign(width * rows, 0);
    water.clear();
    static std::vector<uint8_t> written;
    written.assign(NativeWidth * PlayfieldHeight, 0);
    static std::vector<LavaTop> lava_tops;
    lava_tops.clear();
    if (rebuild && !bonus_scene) {
        uint8_t chr_banks[] = {ram[0x719], ram[0x71a]};
        // The result and dialogue font takes over the second bank. Keep the room's terrain graphics.
        if (ram[0x71a] == ResultChrBank && layout < 23)
            chr_banks[1] = rom[0x3d779 + layout];
        static const Image classic_tile;
        auto pack = [&](const char *name) -> const Image & { return settings.enhanced ? image(name) : classic_tile; };
        const TileFrames frames{pack("Blocks/QuestionBlock.png"), pack("Tilesets/Terrain/BrickBlock.png"),
            pack("Items/StaticCoin.png"), (tick / 12 % 4) * 16,
            smb3::atlas_row(style.scenery, false) * 16, smb3::atlas_row(style.scenery, true) * 16, light,
            chr_banks[1] == 0x3e && layout < 23 && rom[0x3d779 + layout] != 0x3e}; // The P-Switch bank
        // Level_MinTileUWByQuad and Tile_AttrTable give the swimming range of each palette group.
        const uint8_t *water_limits = rom.data() + 0x200 + (tileset - 1) * 4;
        const uint8_t *solid_limits = cart_size > 0x1e97 ? cart + 0x1e94 : nullptr;
        const uint32_t water_body = smb3::dim(style.atmosphere == smb3::Atmosphere::Bubbles ? 0x32477fac : 0x884386ca, light);
        const uint32_t water_crest = smb3::dim(0xbcdcf6ff, light);
        // The pack's lava: four 16-pixel frames of the surface above a 16 x 16 fill tile.
        const Image &lava = pack("Tilesets/Liquids.png");
        const bool lava_art = lava.width == 64 && lava.height == 128;
        const int lava_frame = tick / 8 % 4 * 16;
        // Decode each visible metatile once with this frame's CHR bank, palette and animation.
        static std::array<MetatileFrame, 512> metatiles;
        std::array<bool, 512> decoded{};
        auto metatile = [&](unsigned tile, bool goal) -> const MetatileFrame & {
            const unsigned key = tile + (goal ? 256 : 0);
            auto &image = metatiles[key];
            if (decoded[key]) return image;
            const auto material = solid_limits ? smb3::water_tile(tileset, tile, water_limits, solid_limits) :
                smb3::WaterTile::Dry;
            const bool liquid = material == smb3::WaterTile::Fill || material == smb3::WaterTile::Wave;
            const bool surface = tile == 0x94, pack_lava = lava_art && smb3::lava_tile(tileset, tile);
            for (int y = 0; y < 16; ++y)
                for (int x = 0; x < 16; ++x) {
                    const int i = y * 16 + x;
                    const unsigned texel = terrain_texel(tile, tileset, chr_banks, x, y);
                    image.water[i] = smb3::water_overlay(material, texel, y, water_body, water_crest);
                    const bool water_texel = liquid || (material == smb3::WaterTile::Edge && image.water[i]);
                    image.pixels[i] = water_texel ? 0 : pack_lava ?
                        smb3::dim(lava.at(surface ? lava_frame + x : x, (surface ? 32 : 48) + y), light) :
                        terrain_pixel(tile, texel, tileset, x, y, goal, frames);
                }
            decoded[key] = true;
            return image;
        };
        // One-screen Toad houses, map pipes and the king's rooms are closed rooms: their wall continues
        // past the screen edges and fills the empty space around the room, so widescreen has no black void.
        const int room_wall = end == NativeWidth ? smb3::closed_room_wall(tileset) : -1;
        const bool king_room = end == NativeWidth && tileset == 2 && layout == 22;
        const bool closed_room = room_wall >= 0 || king_room;
        int water_line = PlayfieldHeight;
        int ordinary_y = 0;
        if (smb3::water_partition(ram[0x100], ram[0x101], ram[0x58b] != 0)) {
            constexpr int Split = PlayfieldHeight - 32;
            constexpr int LastTileY = LevelRows * 16;
            ordinary_y = cyc_render_line_scroll_y(Split - 1) - (Split - 1);
            for (int y = Split; y < PlayfieldHeight; ++y) {
                const int raster_y = cyc_render_line_scroll_y(y);
                if (raster_y >= LastTileY - 32 && raster_y < LastTileY && raster_y != ordinary_y + y) {
                    water_line = y;
                    break;
                }
            }
        }
        for (int row = 0; row < rows; ++row) {
            // Rows above the playfield continue its scroll upward, into the room's rows above the camera.
            const int y = row - lift;
            const int raster_y = y < 0 ? cyc_render_line_scroll_y(0) + y : cyc_render_line_scroll_y(y);
            const bool fixed_water = y >= water_line;
            // The IRQ displays pond tiles here. Continue the room behind that water strip. Above the room's top
            // edge its first row repeats: open sky stays open, a ceiling goes on up.
            int wy = fixed_water ? ordinary_y + y : raster_y;
            if (wy < 0) wy &= 15;
            const bool room_row = wy >= 0 && wy < LevelRows * 16;
            if (!fixed_water && !room_row) continue;
            const bool wave_row = fixed_water && y - water_line < 8 && raster_y < LevelRows * 16;
            // Extend the interior floor at the goal without repeating its terminal edge.
            const int repeat_from = edge >= 0 && wy / 16 == LevelRows - 1 ? end - 32 : end - 16;
            const int repeat_after = repeat_from + 16;
            for (int x = closed_room ? 0 : std::max(0, origin - camera); x < width;) {
                int wx = camera + x - origin;
                if (goal_x >= 0 && wx >= repeat_after) wx = repeat_from + (wx & 15);
                const bool outside = wx < 0 || wx >= end;
                if (outside && !closed_room) break;
                const int count = std::min(width - x, 16 - (wx & 15));
                const int texel = (wy & 15) * 16 + (wx & 15);
                unsigned id = room_row && !outside ? cart[level_tile_address(wx, wy)] : 0;
                const bool fill = closed_room && room_row && (outside || smb3::room_void(tileset, id));
                if (fill) id = king_room ? smb3::king_room_wall(cart + level_tile_address(0, wy), wx & 16) : room_wall;
                if (settings.enhanced && !outside && (wy & 15) == 0 && id == 0x94 && smb3::lava_tile(tileset, id))
                    lava_tops.push_back({x - (wx & 15), row, wx / 16});
                const auto *tile = room_row ? &metatile(id, edge >= 0 && wx >= edge) : nullptr;
                const unsigned wave = wave_row && !outside ? cart[level_tile_address(wx, raster_y)] : 0;
                // The added wall fades a little with its distance from the room.
                const int distance = wx < 0 ? -wx : std::max(0, wx - end + 1);
                const unsigned fill_light = 255 - std::min(distance, 160) * 3 / 5;
                for (int j = 0; j < count; ++j) {
                    const int dest = row * width + x + j;
                    uint32_t liquid = fixed_water ? water_body : 0;
                    if (tile) {
                        const uint32_t pixel = fill ? smb3::dim(tile->pixels[texel + j], fill_light) : tile->pixels[texel + j];
                        terrain[dest] = pixel;
                        opaque[dest] = pixel >> 24 != 0;
                        if (!fixed_water) liquid = tile->water[texel + j];
                    }
                    if (wave_row && !outside) {
                        const unsigned value = terrain_texel(wave, tileset, chr_banks, wx + j, raster_y);
                        liquid = smb3::water_overlay(smb3::WaterTile::Wave, value, raster_y & 15, water_body, water_crest);
                    }
                    if (liquid) {
                        if (water.empty()) water.resize(width * rows);
                        water[dest] = liquid;
                    }
                }
                x += count;
            }
        }
        // The king's dialogue, the princess's letter and other scenes write text straight to the
        // nametable. Keep the PPU's picture wherever it no longer matches the room data. The NES
        // edge columns are skipped: they hold the column being streamed in.
        // Airship cannons update the room data. The NES nametable can alias their pose 256 pixels away.
        const bool wide_airship = width > NativeWidth && tileset == 10 && (ram[0x5fc] & 1);
        const int overlay_rows = wide_airship ? 0 : water_line;
        for (int y = 0; y < overlay_rows; ++y) {
            const int raster_y = cyc_render_line_scroll_y(y), scroll = cyc_render_line_scroll_x(y);
            if (raster_y >= LevelRows * 16 || ((scroll - camera) & 255)) continue; // Rows a raster split moved.
            const uint16_t row = (raster_y >= Height ? 0x2800 : 0x2000) + raster_y % Height / 8 * 32;
            bool changed = false;
            for (int x = 16; x < NativeWidth - 16; ++x) {
                const int wx = camera + x, ppu_x = (scroll + x) & 511;
                if (wx >= end - 16) break;
                if (x == 16 || !(wx & 7))
                    changed = cyc_render_nametable((ppu_x & 256 ? row | 0x400 : row) + (ppu_x & 255) / 8) !=
                        terrain_pattern(cart[level_tile_address(wx, raster_y)], tileset, wx, raster_y);
                if (changed) written[y * NativeWidth + x] = 1;
            }
        }
    }
    lava_glow(out, width, lava_tops, light);
    const uint32_t native_black = cyc_render_color_value(0x0f);
    const bool overlays_only = rebuild && !bonus_scene;
    for (int y = 0; y < (level ? PlayfieldHeight : rows) && y + lift < Height; ++y) { // Below a level's playfield is the status bar
        const int wy = cyc_render_line_scroll_y(y);
        // The normal result writes the two lines and the card into rows 4 through 9 of $2800.
        const bool result_row = result_text && wy >= Height + 4 * 8 && wy < Height + 10 * 8;
        // Toad types into $28C8. Keep the live 17-by-8-tile box over the remastered room.
        const bool dialogue_row = overlays_only && toad_house && wy >= Height + 6 * 8 && wy < Height + 14 * 8;
        const bool written_row = overlays_only && !result_row && y < PlayfieldHeight &&
            std::any_of(written.begin() + y * NativeWidth, written.begin() + (y + 1) * NativeWidth, [](uint8_t w) { return w; });
        if (overlays_only && !dialogue_row && !result_row && !written_row) continue;
        for (int x = 0; x < NativeWidth; ++x) {
            const int source = y * NativeWidth + x;
            // Text boxes cover the room, backdrop pixels included.
            const bool box = (dialogue_row && x >= 8 * 8 && x < 25 * 8) || (written_row && written[source]);
            if (overlays_only && !box && !(result_row && !dialogue_row && background[source] != native_black)) continue;
            const int dest = (y + lift) * width + origin + x;
            const bool in_panel = x >= panel_left && x < panel_right && y >= panel_top && y < panel_bottom;
            if (bonus_panel && !in_panel) continue;
            if (box || !level || native_opaque[source]) {
                opaque[dest] = box ? native_opaque[source] : 1;
                terrain[dest] = recolor(level ? background[source] : native[source]);
                if (bonus_scene && y < PlayfieldHeight && background[source] == native_black)
                    terrain[dest] = GoalBlack;
            }
        }
    }
    if (settings.shadows && level) smb3::shadow(out, width, rows, opaque);
    for (size_t i = 0; i < terrain.size(); ++i) {
        if (terrain[i] >> 24 == 255) out[i] = terrain[i];
        else if (terrain[i] >> 24) out[i] = smb3::blend(out[i], terrain[i]);
    }
    if (settings.particles) lava_embers(out, width, lava_tops, tick, light);
    if (level) {
        // The sprites are drawn from the playfield's first row, and in the scene's rows above it.
        sprite_ceiling = lift;
        draw_sprites(out + lift * width, width, origin, ram, opaque.data() + lift * width);
        sprite_ceiling = 0;
    }
    for (size_t i = 0; i < water.size(); ++i)
        if (water[i]) out[i] = smb3::blend(out[i], water[i]);
    if (level || bonus_panel) draw_hud(out, width, native_x0, native, toad_house && inventory_visible(ram), ram);
    return 1;
}

int compose(uint32_t *out, int width, int height, int native_x0, const uint32_t *native, void *context) {
#ifdef CYC_WITH_RECOMP_UI
    const bool on_title = frontend.shows_title() && !title_picture.empty();
    const Image &picture = on_title ? title_picture : paused_picture;
    if (!picture.empty() && height == picture.height) {
        const int origin = on_title ? title_native_origin : (picture.width - NativeWidth) / 2;
        if (width == picture.width && native_x0 == origin) {
            std::copy(picture.pixels.begin(), picture.pixels.end(), out);
        } else {
            for (int y = 0; y < height; ++y)
                for (int x = 0; x < width; ++x) {
                    int column = x - native_x0 + origin;
                    if (on_title && (column < 0 || column >= picture.width) && (y < 24 || y >= PlayfieldHeight))
                        column = smb3::wrap(column, smb3::StagePatternPeriod);
                    out[y * width + x] = picture.at(std::clamp(column, 0, picture.width - 1), y);
                }
        }
        cyc_render_set_native_origin(native_x0);
        return 1;
    }
#endif
    const int composed = compose_game(out, width, height, native_x0, native, context);
    smb3::classic_palette = nullptr; // The menus always use the remaster's colors.
    return composed;
}

} // namespace smb3::host
