#pragma once
#include "pixels.h"
#include <cmath>
#include <string>

namespace smb3 {
enum class Atmosphere { Clear, Wind, Bubbles, Snow, Embers };
enum class Scenery { Grass, Underground, Castle, Jungle, Snow, Night, Volcano, Bonus };
enum class Landform { None, Hills, Coast, Forest, Dunes, Peaks, Cliffs, Reef, Cloudbank };

struct Backdrop {
    const char *sky;
    const char *hills;
    uint32_t base;
    uint32_t horizon;
    bool fallback_clouds;
    Atmosphere atmosphere;
    Scenery scenery;
    Landform landform = Landform::None;
    int sky_row = 196;
    unsigned sky_opacity = 142;
    unsigned hills_opacity = 116;
    int sky_frame_ticks = 0;
    const char *cloud_overlay = nullptr;
};

inline Backdrop level_backdrop(int world, int tileset, int layout, int music, unsigned background, unsigned palette) {
    const bool dark = (background & 15) >= 13;
    static constexpr Backdrop desert{"Skies/DesertSky.png", "Desert", 0xffe6c7af, 0xffc89b7b,
                                    false, Atmosphere::Wind, Scenery::Grass, Landform::Dunes, 180, 142, 116};
    static constexpr Backdrop snow{"Skies/SnowSky.png", "Snow", 0xffd5e8ed, 0xffa3bacb,
                                  true, Atmosphere::Snow, Scenery::Snow, Landform::Peaks, 202, 108, 142};
    // The pack's underground hills are black; the drawn cliffs (landscape_layer) give caves some depth.
    static constexpr Backdrop cave{nullptr, nullptr, 0xff101922, 0xff293848,
                                  false, Atmosphere::Clear, Scenery::Underground, Landform::Cliffs};
    static constexpr Backdrop war{"Skies/MountainStars.png", "Volcano", 0xff151b25, 0xff473b49,
                                 false, Atmosphere::Embers, Scenery::Volcano, Landform::Peaks, 0, 137, 66, 12};
    static constexpr Backdrop night_sky{"Skies/MountainStars.png", nullptr, 0xff182638, 0xff182638,
                                       false, Atmosphere::Clear, Scenery::Night, Landform::None, 158, 160, 0, 12};
    static constexpr Backdrop outdoors[] = {
        {"Skies/DaySky.png", "Overworld", 0xffa8e3da, 0xff63b88c,
            true, Atmosphere::Clear, Scenery::Grass, Landform::Hills},
        desert,
        {"Skies/DaySky.png", nullptr, 0xffb5e1df, 0xff81b6b0,
            true, Atmosphere::Clear, Scenery::Grass, Landform::Coast},
        {"Skies/DaySky.png", "GardenHill", 0xffb8dfca, 0xff80ae7f,
            true, Atmosphere::Clear, Scenery::Jungle, Landform::Forest},
        {"Skies/DaySky.png", "Mountain", 0xffb5dce0, 0xff8ba7b5,
            true, Atmosphere::Clear, Scenery::Grass, Landform::Peaks},
        snow,
        {"Skies/DaySky.png", "Overworld", 0xffb3e1d4, 0xff7bba99,
            true, Atmosphere::Clear, Scenery::Jungle, Landform::Forest},
        war,
    };
    if (tileset == 6 || layout == 6 || music == 0x30)
        return {"Hills/CastleWater.png", "Underwater", 0xff3a5488, 0xff243b63,
                false, Atmosphere::Bubbles, Scenery::Underground, Landform::Reef, 320, 26, 80, 30};
    if (tileset == 2 || layout == 2)
        return {nullptr, "Castle", 0xff0a1117, 0xff222f39,
                false, Atmosphere::Clear, Scenery::Castle, Landform::Cliffs, 0, 0, 176};
    // Some levels with the underground tiles (3-4, 6-8) are outdoors under the ROM's light sky.
    if (dark && (tileset == 8 || tileset == 14 || music == 0x20 || layout == 8 || layout == 14))
        return cave;
    if (layout == 15 || layout == 22 || tileset == 7)
        return {nullptr, nullptr, 0xff30251d, 0xff30251d, false, Atmosphere::Clear, Scenery::Bonus};
    if (layout == 21) return war;
    if (tileset == 10) {
        if (palette == 5 || music == 0x50)
            return {nullptr, nullptr, 0xff151c24, 0xff151c24, false, Atmosphere::Clear, Scenery::Night};
        if (dark) return night_sky;
        Backdrop airship{"Hills/AirshipHills.png", nullptr, 0xffacdce0, 0xffe5f5ee,
                         true, Atmosphere::Clear, Scenery::Night, Landform::Cloudbank, 135, 183};
        airship.cloud_overlay = "Backgrounds/CloudOverlays/CloudOverlay.png";
        return airship;
    }
    if (tileset == 4 || tileset == 13 || layout == 4 || layout == 13 || music == 0x09) {
        if (dark) return night_sky;
        return {"Skies/MountainSky.png", nullptr, 0xffafdfdf, 0xffe8f6f1,
                true, Atmosphere::Clear, Scenery::Grass, Landform::Cloudbank, 196, 170};
    }
    if (tileset == 12 || layout == 12) {
        if (dark)
            return {"Skies/SnowStars.png", "SnowNight", 0xff162734, 0xff293f56,
                    false, Atmosphere::Snow, Scenery::Snow, Landform::Peaks, 148, 126, 84, 12};
        return snow;
    }
    if (dark) return world == 7 ? war : cave;
    if (tileset == 9 || layout == 9) return desert;
    return outdoors[std::clamp(world, 0, 7)];
}

// Distant ground under the pack's hills, which end in the air because they were drawn for SMB1's
// fixed floor. Drawn with pixel-art-studio; private/pixel-art/ground/build.py is the reference.
constexpr int GroundWidth = 128, GroundHeight = 24;
enum class GroundShape { None, Dunes, Mounds };
enum class GroundTexture { Flat, Checker, Pebbles, Glint };
struct HillsGround {
    GroundShape shape = GroundShape::None;
    GroundTexture texture = GroundTexture::Flat;
    uint32_t colors[4] = {}; // Index 0 is empty: outline, body, light
};

// The hills' own colors in SMB3-mastered v0.9.
inline HillsGround hills_ground(const char *hills) {
    const std::string name = hills ? hills : "";
    if (name == "Desert") return {GroundShape::Dunes, GroundTexture::Flat, {0, 0xffdf7f5c, 0xfffca66f, 0xffffc8b0}};
    if (name == "Overworld") return {GroundShape::Mounds, GroundTexture::Checker, {0, 0xff007700, 0xff009f00, 0xff41d83d}};
    if (name == "GardenHill" || name == "Mountain")
        return {GroundShape::Mounds, GroundTexture::Flat, {0, 0xff007700, 0xff73ac43, 0xff9ccc62}};
    if (name == "Underwater") return {GroundShape::Mounds, GroundTexture::Pebbles, {0, 0xff070e52, 0xff0e1ca4, 0xff192eea}};
    if (name == "Snow") return {GroundShape::Mounds, GroundTexture::Glint, {0, 0xff5c67bc, 0xffd7dcff, 0xffffffff}};
    if (name == "SnowNight") return {GroundShape::Mounds, GroundTexture::Glint, {0, 0xff072533, 0xff4242ff, 0xffabd9d6}};
    return {};
}

inline double dune_rows(int x) {
    const double turn = 2 * 3.14159265358979323846 * x / GroundWidth;
    return 11 + 4 * std::sin(2 * turn + 0.6) + 3 * std::sin(3 * turn + 2.1);
}

// Color indices of one 128 x 24 tile that repeats horizontally.
inline std::vector<uint8_t> ground_tile(const HillsGround &ground) {
    std::vector<uint8_t> tile(GroundWidth * GroundHeight, 0);
    auto at = [&](int x, int y) -> uint8_t & { return tile[y * GroundWidth + x]; };
    if (ground.shape == GroundShape::Dunes)
        for (int x = 0; x < GroundWidth; ++x) {
            const int top = GroundHeight - static_cast<int>(std::floor(dune_rows(x) + 0.5));
            const double slope = dune_rows(x + 1) - dune_rows(x - 1); // > 0: the face looks left, to the light
            for (int y = std::max(0, top); y < GroundHeight; ++y) {
                const int depth = y - top;
                const bool stripe = !(y & 1); // The pyramids' 1-pixel stripes
                if (slope < -0.3 && depth < 6) at(x, y) = stripe && depth > 2 ? 2 : 1; // Lee crescent
                else at(x, y) = depth == 0 || (depth < 4 && stripe) ? 3 : 2;
            }
        }
    if (ground.shape == GroundShape::Mounds) {
        // Center x, radius, visible height; big mounds first, small ones in front. Each draws its own
        // rim, so a front mound's arc crosses the ones behind it, as the pack's bushes do.
        static constexpr int mounds[][3] = {{10, 13, 13}, {34, 15, 16}, {55, 11, 10}, {76, 14, 14}, {98, 16, 12},
                                            {118, 12, 11}, {22, 9, 7}, {64, 8, 6}, {108, 9, 7}};
        auto body = [&](int x, int y) -> uint8_t {
            if (ground.texture == GroundTexture::Checker) return (x % 8) + (y % 8) < 7 ? 3 : 2;
            if (ground.texture == GroundTexture::Pebbles) return y >= 13 && (x * 7 + y * 3) % 23 < 2 ? 3 : 2;
            return 2;
        };
        for (const auto &mound : mounds) {
            const int center = mound[0], radius = mound[1], center_y = GroundHeight + radius - mound[2];
            auto inside = [&](int x, int y) {
                const int dx = wrap(x - center + GroundWidth / 2, GroundWidth) - GroundWidth / 2;
                return dx * dx + (y - center_y) * (y - center_y) <= radius * radius + radius;
            };
            for (int y = 0; y < GroundHeight; ++y)
                for (int x = 0; x < GroundWidth; ++x)
                    if (inside(x, y))
                        at(x, y) = !inside(x, y - 1) || !inside(x - 1, y) || !inside(x + 1, y) ? 1 : body(x, y);
        }
        if (ground.texture == GroundTexture::Glint) // White under the outline on the mounds' tops
            for (int x = 0; x < GroundWidth; ++x)
                for (int y = 1; y < GroundHeight - 1; ++y)
                    if (at(x, y) == 1 && at(x, y + 1) == 2 && at(x, y - 1) == 0) at(x, y + 1) = 3;
    }
    return tile;
}

struct BackdropFrame { int width, left; };

inline BackdropFrame backdrop_frame(const Image &layer, int tick, int frame_ticks) {
    if (!frame_ticks) return {layer.width, 0};
    // The two 512-pixel frames in SMB3-mastered v0.9 are side by side.
    constexpr int FrameSize = 512;
    if (layer.width != FrameSize * 2 || layer.height != FrameSize) return {0, 0};
    return {FrameSize, (tick / frame_ticks % 2) * FrameSize};
}

inline Image landscape_layer(const Backdrop &style, const uint8_t *hill_pattern, bool distant) {
    if (style.landform == Landform::None) return {};
    constexpr int Width = 512, Height = 112;
    struct Ridge { int center, half_width, height; };
    static constexpr Ridge near[] = {{13, 24, 88}, {46, 28, 66}, {97, 23, 38}, {171, 29, 78},
                                    {209, 24, 61}, {291, 35, 42}, {372, 29, 74}, {411, 25, 50}};
    static constexpr Ridge far[] = {{13, 37, 38}, {48, 28, 55}, {132, 36, 29}, {185, 28, 48},
                                   {246, 39, 76}, {276, 33, 51}, {350, 42, 40}, {468, 48, 63}};
    const bool coast = style.landform == Landform::Coast;
    const bool tall = style.landform == Landform::Forest || style.landform == Landform::Reef;
    const bool cliffs = style.landform == Landform::Cliffs;
    const bool dune = style.landform == Landform::Dunes;
    const bool peak = style.landform == Landform::Peaks || dune;
    const bool clouds = style.landform == Landform::Cloudbank;
    const bool tile_texture = hill_pattern && !distant && (style.landform == Landform::Hills || style.landform == Landform::Forest);
    const uint32_t body = blend(style.base, (style.horizon & 0xffffff) | (distant ? 0x68000000u : 0xc4000000u));
    const uint32_t light = blend(body, distant ? 0x12fff9eb : 0x30fff9eb);
    const uint32_t dark = blend(body, 0x20344851);
    Image result{Width, Height, std::vector<uint32_t>(Width * Height)};
    for (const auto &ridge : distant ? far : near) {
        const int half_width = tall ? ridge.half_width * 2 / 3 :
            dune || clouds || coast ? ridge.half_width * 3 / 2 : ridge.half_width;
        const int height = tall ? std::min(Height, ridge.height * 5 / 4) : coast ? ridge.height * 3 / 5 : ridge.height;
        for (int dx = -half_width; dx < half_width; ++dx) {
            const int x = wrap(ridge.center + dx, Width);
            const int distance = dx < 0 ? -dx : dx;
            const int radius = dune && dx > 0 ? half_width * 2 / 3 : half_width;
            int top = Height - height;
            if (peak) top += height * distance / radius;
            else if (cliffs) top += distance / 4 * 2;
            else top += std::min(height, half_width) * dx * dx / (half_width * half_width);
            for (int y = top; y < Height; ++y) {
                uint32_t pixel = body;
                if (tile_texture) pixel = tile_pixel(hill_pattern, x & 7, y & 7) == 2 ? light : body;
                else if (peak && dx > 0) pixel = dark;
                else if (cliffs && ((x + y / 8) & 7) == 0) pixel = dark;
                if (y - top < 2 && (!peak || dx <= 0)) pixel = light;
                result.pixels[y * Width + x] = pixel;
            }
        }
    }
    return result;
}

enum class WaterTile { Dry, Fill, Wave, SeaSurface, Submerged, Edge };

inline WaterTile water_tile(int tileset, unsigned tile, const uint8_t *limits, const uint8_t *solid) {
    // The hills and underground water-edge metatiles (submerged floors and slopes, as in 2-2 and 1-5)
    // include both solid ground and water texels.
    const bool hills = tileset == 3 || tileset == 14;
    if (hills && tile >= 0xe2 && tile <= 0xee) return WaterTile::Edge;
    const unsigned quadrant = tile >> 6;
    if (tile <= limits[quadrant] || tile >= solid[quadrant]) return WaterTile::Dry;
    if ((tileset == 6 || tileset == 8) && tile == 0x8b) return WaterTile::SeaSurface;
    if ((hills && tile == 0xc2) || (tile >= 0xdb && tile <= 0xdd) || tile == 0xe0 || tile == 0xe1)
        return WaterTile::Wave;
    if (((tileset == 6 || tileset == 8) && tile == 0x8c) || (hills && tile == 0xc3) || tile == 0xde)
        return WaterTile::Fill;
    return WaterTile::Submerged;
}

inline uint32_t water_overlay(WaterTile tile, unsigned texel, int row, uint32_t body, uint32_t crest) {
    if (tile == WaterTile::Dry || (tile == WaterTile::SeaSurface && row < 4) ||
        (tile == WaterTile::Edge && texel != 3)) return 0;
    if (tile == WaterTile::Wave) {
        if (!texel) return 0;
        return texel == 3 ? body : crest;
    }
    return body;
}

inline bool water_partition(unsigned update, unsigned raster, bool solid_floor) {
    return update == 0xa0 && (raster == 0xa0 || (raster == 0x40 && !solid_floor));
}

inline int atlas_row(Scenery scenery, bool coin) {
    switch (scenery) {
    case Scenery::Underground: return 1;
    case Scenery::Castle: return 2;
    case Scenery::Jungle: return coin ? 0 : 3;
    case Scenery::Snow: return coin ? 3 : 0;
    case Scenery::Night: return coin ? 4 : 1;
    case Scenery::Volcano: return coin ? 5 : 1;
    case Scenery::Bonus: return coin ? 6 : 0;
    default: return 0;
    }
}

// Fortress lava (TILE2_LAVATOP and TILE2_LAVABOTTOM in the disassembly).
inline bool lava_tile(int tileset, unsigned tile) { return tileset == 2 && (tile == 0x94 || tile == 0x95); }

// As in SMB1 Remastered's castles, sparks rise from the lava. Each 16-pixel lava column has up to
// two embers on their own loops; between rises an ember waits below the surface.
struct Ember { int dx, dy, size; uint32_t color; };
inline bool lava_ember(int column, int slot, int tick, Ember &ember) {
    const unsigned seed = static_cast<unsigned>(column * 2 + slot) * 2654435761u;
    const int period = 72 + static_cast<int>((seed >> 9) % 56), life = 40 + static_cast<int>((seed >> 5) % 24);
    const int age = (tick + static_cast<int>(seed >> 18)) % period;
    if (age >= life || (slot && (seed >> 27) & 1)) return false;
    const int sway = (age / 6 + static_cast<int>(seed >> 3 & 3)) % 4;
    ember.dx = static_cast<int>((seed >> 12) % 14) + (sway == 1 ? 1 : sway == 3 ? -1 : 0);
    ember.dy = -age * (10 + static_cast<int>((seed >> 4) % 6)) / 16;
    ember.size = age < life / 2 ? 2 : 1;
    const int stage = age * 3 / life;
    const unsigned alpha = stage < 2 ? 230 : 230 * (life - age) / (life - life * 2 / 3 + 1);
    ember.color = alpha << 24 | (stage == 0 ? 0xfff0a0 : stage == 1 ? 0xffa23c : 0xe5512b);
    return true;
}

// The wall metatile of one-screen Toad houses (7) and map pipes (14), and the empty tiles around a house.
inline int closed_room_wall(int tileset) { return tileset == 7 ? 0xe6 : tileset == 14 ? 0xab : -1; }
inline bool room_void(int tileset, unsigned tile) { return tileset == 7 && (tile == 0x09 || tile == 0x42); }
// Past the screen, a row of the king's room (tileset 2, layout 22) repeats the wall left of the first
// pillar, or the two tiles that alternate across the room: the ceiling and the checkered floor.
inline unsigned king_room_wall(const uint8_t *row, bool odd_column) { return row[0] == row[2] ? row[odd_column] : row[0]; }

// Stretch's white platforms (fortress metatiles $11-$13): without the ROM's white rim around the outline,
// and with the face lit from above and shaded toward its lower edge, they read as a slab, not a sticker.
// texel: the ROM's 2-bit value; face and outline: its palette colors for values 2 and 1.
inline uint32_t stretch_platform_pixel(unsigned tile, unsigned texel, int x, int y, uint32_t face, uint32_t outline) {
    const bool rim = y == 0 || y == 15 || (texel == 2 && (y == 1 || y == 14 || (tile == 0x11 && x == 0) ||
                                                          (tile == 0x13 && x == 15)));
    if (rim || !texel) return 0;
    if (texel == 1) return 0xff000000 | outline;
    constexpr uint32_t Shade = 0x6f7aa8;
    // Kept light: Stretch's white body comes out of the face.
    return blend(face, (y == 13 ? 0x60000000u : std::max(0, y - 3) * 7u << 24) | Shade);
}

enum class TileAnimation { None, Question, Brick, Coin };
// A running P-Switch keeps the room data and swaps the background CHR bank (PRG030), so every brick
// and the hidden coins $05 and $66 show the coin pattern, and coins show the brick's.
inline TileAnimation tile_animation(unsigned tile, bool p_switch = false) {
    const bool brick = tile >= 0x67 && tile <= 0x70;
    if (tile >= 0x60 && tile <= 0x65) return TileAnimation::Question;
    if (p_switch) return tile == 0x40 ? TileAnimation::Brick :
        brick || tile == 0x66 || tile == 0x05 ? TileAnimation::Coin : TileAnimation::None;
    if (brick) return TileAnimation::Brick;
    if (tile == 0x40) return TileAnimation::Coin;
    return TileAnimation::None;
}

inline uint32_t animated_tile_color(TileAnimation animation, unsigned palette, unsigned texel, int x, int y, int frame) {
    const uint32_t base = color(palette);
    if (animation == TileAnimation::None || (palette != 0x27 && palette != 0x36)) return base;
    if (animation == TileAnimation::Question) {
        // Keep the ROM's question mark and outline beneath a warm face and moving highlight.
        if (texel == 3) {
            const int sheen = x + y - (7 + frame * 5);
            return sheen == 0 || sheen == 1 ? 0xffffbf7b : 0xfff3a955;
        }
        if (y < 3) return 0xffffebc8;
    }
    if (animation == TileAnimation::Brick && (y & 7) == 1) return blend(base, 0x42fff5dc);
    if (animation == TileAnimation::Coin && texel == 2 && x == 5 + frame) return blend(base, 0x73fff5dc);
    return base;
}
}
