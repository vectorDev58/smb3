#pragma once
#include "pixels.h"
#include <cstdlib>
#include <cstring>
#include <utility>
#include <vector>

namespace smb3 {
constexpr uint32_t StageInk = 0xff221b1e;
constexpr uint32_t StageIvory = 0xfff8e9ce;
constexpr int StagePatternPeriod = 32;
constexpr int CurtainFoldPeriod = 64;

inline bool stage_repeating_row(const uint32_t *row) {
    // Ignore the outermost tile on either side, where the PPU can clip the picture.
    return std::equal(row + 8, row + 248 - StagePatternPeriod, row + 8 + StagePatternPeriod);
}

inline uint32_t stage_fabric(uint32_t pixel, int column) {
    const int fold = std::abs(wrap(column + CurtainFoldPeriod / 2, CurtainFoldPeriod) - CurtainFoldPeriod / 2);
    if (pixel == color(0x0f)) pixel = StageInk;
    return dim(pixel, 255 - fold / 4 * 5);
}

// strength 4 is the menus' spotlight; the title's scenery fills its sides and takes less.
inline uint32_t stage_backdrop(uint32_t pixel, int x, int y, int width, int height, unsigned strength = 4) {
    const int column = (2 * x + 1 - width) * 32 / width;
    const int row = y * 32 / height - 18;
    const unsigned shade = (column * column + row * row) / 84 * strength;
    if (pixel == color(0x0f)) return blend(StageInk, (shade << 24) | 0x08060a);
    return blend(pixel, (shade << 24) | 0xb17046);
}

// A wide title gets a layout drawn for it, after a fan's 16:9 redraw of the title screen
// (miniluv73): the hill groups set in from the edges with shrubs outside them, four swirl clouds,
// the small swirl away from the edge and two "?" blocks at the right. Pieces are rectangles of the
// NES picture, placed by the NES column and background row where their top-left corner goes.
struct TitlePlacement {
    int x0, x1, y0, y1; // Source rectangle in NES columns and background rows
    int left, top;      // Where (x0, y0) goes
    bool moves;         // The source becomes stage; a copy leaves it in place
};
constexpr int TitleShrubSize = 16; // 1-1's floor shrub, tileset 1 metatile $86
struct TitleShrubs { int left, count; }; // A row of shrubs on the floor, from this NES column
struct TitleLayout {
    std::vector<TitlePlacement> pieces;
    std::vector<TitleShrubs> shrubs;
    int blocks_left = 0, blocks_top = 0, right_hills_shift = 0;
    bool wide = false;
};

inline TitleLayout title_layout(int width) {
    TitleLayout layout;
    const int margin = (width - 256) / 2;
    if (margin < 40) return layout; // Narrow pictures keep the NES layout.
    auto column = [&](int permille) { return width * permille / 1000 - margin; };
    const int left_hills = column(60), right_hills = column(900) - 80; // The right shadow ends at 90%
    layout.wide = true;
    layout.right_hills_shift = right_hills - 192;
    layout.pieces = {
        {0, 64, 104, 192, left_hills, 104, true},
        {192, 256, 104, 192, right_hills, 104, true},
        {224, 256, 92, 104, right_hills + 32, 92, true},
        {12, 50, 44, 64, column(30), 30, true},   // Top-left swirl
        {204, 240, 28, 48, column(700), 44, true}, // Top-right swirl
        // The small swirl the NES screen's edge touches stays on its rows, where the NES left-column clip is mended.
        {0, 16, 92, 104, column(190), 92, true},
        {204, 240, 28, 48, column(160), 60, false},
        {204, 240, 28, 48, column(850), 66, false},
    };
    layout.shrubs = {{column(0) - 4, 2}, {column(1000) - 3 * TitleShrubSize + 4, 3}};
    // Two more in each wide gap between the hills and the middle of the floor.
    for (const auto &[from, to] : {std::pair{left_hills + 64, column(300)}, std::pair{column(700), right_hills}})
        if (to - from >= 3 * TitleShrubSize) layout.shrubs.push_back({(from + to) / 2 - TitleShrubSize, 2});
    layout.blocks_left = column(1000) - 34;
    layout.blocks_top = 128;
    return layout;
}

// Where a title actor's NES X (its left edge) goes: unchanged in the middle, where the intro's action
// is, and stretched at the sides so the NES screen's edges meet the picture's. Actors then enter
// and leave at the real edge.
inline int title_actor_x(int x, int margin) {
    constexpr int Left = 104, Right = 136, Last = 240; // Last: an actor flush with the right edge
    if (x < Left) return x - margin * (Left - x) / Left;
    if (x > Right) return x + margin * (x - Right) / (Last - Right);
    return x;
}

inline std::array<uint8_t, 80> menu_glyph(const std::vector<uint8_t> &rom, unsigned character) {
    std::array<uint8_t, 80> result{};
    bool acute = false, tilde = false, dots = false;
    switch (character) {
        case 0xc1: case 0xe1: character = 'A'; acute = true; break;
        case 0xc9: case 0xe9: character = 'E'; acute = true; break;
        case 0xcd: case 0xed: character = 'I'; acute = true; break;
        case 0xd3: case 0xf3: character = 'O'; acute = true; break;
        case 0xda: case 0xfa: character = 'U'; acute = true; break;
        case 0xd1: case 0xf1: character = 'N'; tilde = true; break;
        case 0xdc: case 0xfc: character = 'U'; dots = true; break;
    }
    if (character >= 'a' && character <= 'z') character -= 'a' - 'A';
    const int pattern = character >= 'A' && character <= 'Z' ? 0x30 + character - 'A' : -1;
    if (pattern >= 0 && rom.size() == 393216) {
        const uint8_t *tile = rom.data() + 262144 + 94 * 1024 + pattern * 16;
        for (int y = 0; y < 8; ++y)
            for (int x = 0; x < 8; ++x)
                result[(y + 2) * 8 + x] = tile_pixel(tile, x, y) != 3;
    } else {
        std::array<uint8_t, 8> rows{};
        switch (character) {
            case '0': rows = {0x3c,0x66,0x66,0x66,0x66,0x3c}; break;
            case '1': rows = {0x18,0x38,0x18,0x18,0x18,0x3c}; break;
            case '2': rows = {0x3c,0x66,0x0c,0x18,0x30,0x7e}; break;
            case '3': rows = {0x7c,0x06,0x3c,0x06,0x66,0x3c}; break;
            case '4': rows = {0x0c,0x1c,0x2c,0x4c,0x7e,0x0c}; break;
            case '5': rows = {0x7e,0x60,0x7c,0x06,0x66,0x3c}; break;
            case '6': rows = {0x1c,0x30,0x7c,0x66,0x66,0x3c}; break;
            case '7': rows = {0x7e,0x06,0x0c,0x18,0x30,0x30}; break;
            case '8': rows = {0x3c,0x66,0x3c,0x66,0x66,0x3c}; break;
            case '9': rows = {0x3c,0x66,0x66,0x3e,0x0c,0x38}; break;
            case '.': case 0xb7: rows = {0,0,0,0,0,0,0x18,0x18}; break;
            case ',': rows = {0,0,0,0,0,0x18,0x18,0x10}; break;
            case ':': rows = {0,0x18,0x18,0,0,0x18,0x18,0}; break;
            case ';': rows = {0,0x18,0x18,0,0,0x18,0x18,0x10}; break;
            case '!': rows = {0x18,0x18,0x18,0x18,0x18,0,0x18,0}; break;
            case '?': rows = {0x3c,0x66,0x06,0x0c,0x18,0,0x18,0}; break;
            case '<': rows = {0x06,0x0c,0x18,0x30,0x18,0x0c,0x06,0}; break;
            case '>': rows = {0x60,0x30,0x18,0x0c,0x18,0x30,0x60,0}; break;
            case '-': rows = {0,0,0,0x7e,0,0,0,0}; break;
            case '+': rows = {0,0x18,0x18,0x7e,0x18,0x18,0,0}; break;
            case '/': rows = {0x02,0x06,0x0c,0x18,0x30,0x60,0x40,0}; break;
            case '\\': rows = {0x40,0x60,0x30,0x18,0x0c,0x06,0x02,0}; break;
            case '_': rows = {0,0,0,0,0,0,0,0x7e}; break;
            case '=': rows = {0,0,0x7e,0,0x7e,0,0,0}; break;
            case '(': rows = {0x0c,0x18,0x30,0x30,0x30,0x18,0x0c,0}; break;
            case ')': rows = {0x30,0x18,0x0c,0x0c,0x0c,0x18,0x30,0}; break;
            case '%': rows = {0x62,0x66,0x0c,0x18,0x30,0x66,0x46,0}; break;
        }
        for (int y = 0; y < 8; ++y)
            for (int x = 0; x < 8; ++x) result[(y + 2) * 8 + x] = (rows[y] >> (7 - x)) & 1;
    }
    if (acute) { result[4] = 1; result[8 + 3] = 1; }
    if (tilde) { result[2] = result[3] = result[5] = result[8 + 1] = result[8 + 4] = 1; }
    if (dots) result[2] = result[5] = 1;
    return result;
}

// Input hints drawn in the menus' style, for players without Vryell's icons: row 0 the keyboard, row 1
// an Xbox-style controller. Each icon sits in a HintCell-wide cell; `width` is how much of it it uses.
// Icon order: vertical, horizontal, confirm, back, start, clear, menu (HintIcon in frontend.cpp).
constexpr int HintCell = 40, HintIcons = 7;
struct HintArt { Image icons; std::array<std::array<int, HintIcons>, 2> width{}; };
inline HintArt hint_art(const std::vector<uint8_t> &rom, bool spanish) {
    constexpr uint32_t Ink = 0xff292823, Paper = 0xffffedca, Edge = 0xffd49648, White = 0xfffff9eb, Body = 0xff8f8c84;
    HintArt art{{HintCell * HintIcons, 32, std::vector<uint32_t>(HintCell * HintIcons * 32)}, {}};
    auto put = [&](int x, int y, uint32_t c) {
        if (x >= 0 && y >= 0 && x < art.icons.width && y < art.icons.height) art.icons.pixels[y * art.icons.width + x] = c;
    };
    auto text = [&](int x, int y, const char *label, uint32_t c) { // The ROM's letters, 8 x 8
        for (; *label; ++label, x += 8) {
            const auto glyph = menu_glyph(rom, static_cast<unsigned char>(*label));
            for (int gy = 0; gy < 8; ++gy)
                for (int gx = 0; gx < 8; ++gx) if (glyph[(gy + 2) * 8 + gx]) put(x + gx, y + gy, c);
        }
    };
    auto shape = [&](int x, int y, const char *const *rows, int height, uint32_t c) { // '#' marks
        for (int r = 0; r < height; ++r)
            for (int i = 0; rows[r][i]; ++i) if (rows[r][i] == '#') put(x + i, y + r, c);
    };
    // A key: ink outline with round corners, a paper face and a darker lower edge.
    auto key = [&](int x, int y, int width) {
        for (int i = 1; i < width - 1; ++i) { put(x + i, y, Ink); put(x + i, y + 14, Ink); }
        for (int r = 1; r < 14; ++r) {
            put(x, y + r, Ink); put(x + width - 1, y + r, Ink);
            for (int i = 1; i < width - 1; ++i) put(x + i, y + r, r < 12 ? Paper : Edge);
        }
    };
    static const char *const up[] = {"...#...", "..###..", ".#####.", "#######", "..###..", "..###..", "..###.."};
    static const char *const down[] = {"..###..", "..###..", "..###..", "#######", ".#####.", "..###..", "...#..."};
    static const char *const left[] = {"...#...", "..##...", ".######", "#######", ".######", "..##...", "...#..."};
    static const char *const right[] = {"...#...", "...##..", "######.", "#######", "######.", "...##..", "...#..."};
    static const char *const enter[] = {"........#", "........#", "..#.....#", ".##.....#", "#########", ".##......", "..#......"};
    auto label_key = [&](int cell, const char *label) {
        const int width = static_cast<int>(std::strlen(label)) * 8 + 4;
        key(cell * HintCell, 0, width);
        text(cell * HintCell + 2, 3, label, Ink);
        art.width[0][cell] = width;
    };
    key(0, 0, 13); shape(3, 4, up, 7, Ink); key(14, 0, 13); shape(17, 4, down, 7, Ink); art.width[0][0] = 27;
    key(HintCell, 0, 13); shape(HintCell + 3, 4, left, 7, Ink); key(HintCell + 14, 0, 13);
    shape(HintCell + 17, 4, right, 7, Ink); art.width[0][1] = 27;
    for (const int cell : {2, 4}) { key(cell * HintCell, 0, 15); shape(cell * HintCell + 3, 4, enter, 7, Ink); art.width[0][cell] = 15; }
    label_key(3, "ESC");
    label_key(5, spanish ? "SUPR" : "DEL");
    label_key(6, "ESC");
    // The controller: a round face button with its letter, a cross-shaped pad, Start and a bumper.
    // A 15-pixel circle drawn by hand: the first and last column of the face on each row.
    static constexpr int face[15][2] = {{5, 9}, {3, 11}, {2, 12}, {1, 13}, {1, 13}, {0, 14}, {0, 14}, {0, 14},
                                         {0, 14}, {0, 14}, {1, 13}, {1, 13}, {2, 12}, {3, 11}, {5, 9}};
    auto round = [&](int x, int y, uint32_t fill, const char *letter) {
        for (int r = 0; r < 15; ++r)
            for (int i = face[r][0]; i <= face[r][1]; ++i) {
                const bool rim = r == 0 || r == 14 || i == face[r][0] || i == face[r][1] ||
                    i < face[r - 1][0] || i > face[r - 1][1] || i < face[r + 1][0] || i > face[r + 1][1];
                put(x + i, y + r, rim ? Ink : fill);
            }
        text(x + 4, y + 4, letter, White);
    };
    auto pad = [&](int x, int y, bool vertical) {
        auto inside = [](int dx, int dy) { return (std::abs(dx) <= 2 && std::abs(dy) <= 7) || (std::abs(dy) <= 2 && std::abs(dx) <= 7); };
        for (int r = 0; r < 15; ++r)
            for (int i = 0; i < 15; ++i) {
                const int dx = i - 7, dy = r - 7;
                if (!inside(dx, dy)) continue;
                const bool rim = !inside(dx - 1, dy) || !inside(dx + 1, dy) || !inside(dx, dy - 1) || !inside(dx, dy + 1);
                const bool lit = vertical ? std::abs(dx) <= 1 && std::abs(dy) >= 4 : std::abs(dy) <= 1 && std::abs(dx) >= 4;
                put(x + i, y + r, rim ? Ink : lit ? White : Body);
            }
    };
    pad(0, 16, true); art.width[1][0] = 15;
    pad(HintCell, 16, false); art.width[1][1] = 15;
    round(2 * HintCell, 16, 0xff2bb143, "A"); art.width[1][2] = 15;
    round(3 * HintCell, 16, 0xffde4866, "B"); art.width[1][3] = 15;
    round(5 * HintCell, 16, 0xfff0c351, "Y"); art.width[1][5] = 15;
    for (int r = 0; r < 11; ++r) // Start: a pill with three lines
        for (int i = 0; i < 19; ++i) {
            const bool corner = (r == 0 || r == 10) && (i < 2 || i > 16);
            if (corner) continue;
            const bool rim = r == 0 || r == 10 || i == 0 || i == 18 || ((r == 1 || r == 9) && (i == 1 || i == 17));
            const bool line = (r == 3 || r == 5 || r == 7) && i >= 6 && i <= 12;
            put(4 * HintCell + i, 18 + r, rim ? Ink : line ? White : Body);
        }
    art.width[1][4] = 19;
    for (int r = 0; r < 12; ++r) // RB: a shoulder bumper, rounder on top
        for (int i = 0; i < 22; ++i) {
            const int inset = r == 0 ? 3 : r == 1 ? 1 : 0;
            if (i < inset || i >= 22 - inset) continue;
            const bool rim = r == 0 || r == 11 || i == inset || i == 21 - inset || (r == 1 && (i == 1 || i == 20));
            put(6 * HintCell + i, 18 + r, rim ? Ink : Body);
        }
    text(6 * HintCell + 3, 20, "RB", White);
    art.width[1][6] = 22;
    return art;
}

struct MenuArt { Image title, scenery, curtain, cursor; };
inline MenuArt menu_art(const std::vector<uint8_t> &rom) {
    MenuArt result;
    if (rom.size() != 393216) return result;
    std::array<uint8_t, 1024> nametable{};
    nametable.fill(0x5c);
    constexpr size_t bank = 25 * 8192, table = bank + 0x5da;
    for (int entry = 8; entry < 34; ++entry) {
        const int address = rom[table + entry * 2] | rom[table + entry * 2 + 1] << 8;
        if (address < 0xc000 || address >= 0xe000) return {};
        size_t cursor = bank + address - 0xc000;
        for (int command = 0; command < 64 && cursor + 3 < bank + 8192 && rom[cursor]; ++command) {
            int target = rom[cursor] * 256 + rom[cursor + 1];
            const int flags = rom[cursor + 2], count = flags & 63;
            cursor += 3;
            const int bytes = flags & 64 ? 1 : count;
            if (!count || cursor + bytes >= bank + 8192) return {};
            for (int i = 0; i < count; ++i) {
                if (target >= 0x2000 && target < 0x2400)
                    nametable[target - 0x2000] = rom[cursor + (flags & 64 ? 0 : i)];
                target += flags & 128 ? 32 : 1;
            }
            cursor += bytes;
        }
    }
    const uint8_t palette[] = {0x37,0x0f,0x30,0x16,0x37,0x0f,0x21,0x02,
                               0x37,0x0f,0x2a,0x1a,0x37,0x0f,0x27,0x02};
    result.title = {176, 120, std::vector<uint32_t>(176 * 120)};
    result.scenery = {256, 240, std::vector<uint32_t>(256 * 240)};
    result.curtain = {CurtainFoldPeriod, 24, std::vector<uint32_t>(CurtainFoldPeriod * 24)};
    for (int y = 0; y < 240; ++y)
        for (int x = 0; x < 256; ++x) {
            const int tx = x / 8, ty = y / 8, pattern = nametable[ty * 32 + tx];
            const int attributes = nametable[960 + ty / 4 * 8 + tx / 4];
            const int group = (attributes >> ((ty % 4 / 2) * 4 + tx % 4 / 2 * 2)) & 3;
            const unsigned value = tile_pixel(rom.data() + 262144 + 120 * 1024 + pattern * 16, x & 7, y & 7);
            const uint32_t pixel = value ? color(palette[group * 4 + value]) : 0;
            const bool title = (ty >= 4 && ty <= 7 && tx >= 11 && tx <= 21) ||
                (ty >= 8 && ty <= 12 && tx >= 5 && tx <= 26) || (ty >= 13 && ty <= 18 && tx >= 14 && tx <= 20);
            if (title && x >= 40 && x < 216 && y >= 32 && y < 152)
                result.title.pixels[(y - 32) * 176 + x - 40] = pixel;
            if (group == 2) result.scenery.pixels[y * 256 + x] = pixel;
            if (x < result.curtain.width && y < result.curtain.height)
                result.curtain.pixels[y * result.curtain.width + x] = stage_fabric(color(palette[group * 4 + value]), x);
        }
    result.cursor = {8, 16, std::vector<uint32_t>(8 * 16)};
    const uint8_t cursor_palette[] = {0, 0x16, 0x36, 0x0f};
    for (int y = 0; y < 16; ++y)
        for (int x = 0; x < 8; ++x) {
            const uint8_t *tile = rom.data() + 262144 + 127 * 1024 + 0x1e0 + (y / 8) * 16;
            const unsigned value = tile_pixel(tile, x, y & 7);
            if (value) result.cursor.pixels[y * 8 + x] = color(cursor_palette[value]);
        }
    return result;
}
}
