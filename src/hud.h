#pragma once
// The floating HUD: the NES status bar's own tiles, without its panel, at the top corners of a picture
// whose scene runs from edge to edge. Only the end-of-level cards keep their frames.

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

namespace smb3 {

// The status bar is nametable rows 24-27, drawn with CHR banks 92-95. The inventory's colored item icons are
// sprite tiles $80-$BF of CHR bank 5. Both matched the NES picture pixel for pixel.
inline constexpr int StatusChrBank = 92, ItemIconChrBank = 5;
inline constexpr int StatusRows = 4, StatusColumns = 32;
using StatusTiles = std::array<uint8_t, StatusRows * StatusColumns>;

enum : uint8_t {
    CoinSign = 0xec, TimesSign = 0xfb, ZeroDigit = 0xf0,
    FrameTopLeft = 0xa0, FrameTop = 0xa1, FrameTopRight = 0xa2, FrameBottomRight = 0xa5, FrameRight = 0xa7,
    BlankTile = 0xfe, BadgeLeft = 0x74, BadgeRight = 0x75
};

// The bar's CHR values: 1 is the dark ink (and the black around the frame), 2 white, 3 the panel.
enum : uint8_t { StatusInk = 1, StatusWhite = 2, StatusPanel = 3 };

inline uint8_t status_tile(const StatusTiles &bar, int row, int column) { return bar[row * StatusColumns + column]; }

// The normal bar: the long panel ends at column 20 and the cards begin at 21. The inventory spans both.
inline bool status_bar_normal(const StatusTiles &bar) {
    return status_tile(bar, 0, 20) == FrameTopRight && status_tile(bar, 0, 21) == FrameTopLeft &&
           status_tile(bar, 1, 20) == FrameRight && status_tile(bar, 3, 20) == FrameBottomRight;
}

// Player_Power ($03DD) fills from bit 0: each set bit lights an arrow, and bit 6 the P, which blinks
// with bit 3 of the frame counter ($15), as the ROM draws it.
inline std::array<uint8_t, 8> p_meter_tiles(uint8_t power, uint8_t frame) {
    std::array<uint8_t, 8> tiles{};
    for (int i = 0; i < 6; ++i) tiles[i] = power >> i & 1 ? 0xee : 0xef;
    const bool lit = (power & 0x40) && !(frame & 8);
    tiles[6] = lit ? 0x2c : 0x3c;
    tiles[7] = lit ? 0x2d : 0x3d;
    return tiles;
}

// The P-meter's tiles keep the bar's colors; on the other tiles the bar's ink is the outline of white letters.
inline bool p_meter_tile(uint8_t tile) {
    return tile == 0xee || tile == 0xef || tile == 0x2c || tile == 0x2d || tile == 0x3c || tile == 0x3d;
}

// Tiles in rows and columns; owner says which player (0 or 1) a P-meter or badge tile belongs to, or -1.
struct TilePanel {
    int columns = 0, rows = 0;
    std::vector<uint8_t> tiles;
    std::vector<int8_t> owner;
    uint8_t at(int row, int column) const { return tiles[row * columns + column]; }
};

struct PanelRow {
    std::vector<uint8_t> tiles;
    std::vector<int8_t> owner;
    void add(uint8_t tile, int8_t who = -1) { tiles.push_back(tile); owner.push_back(who); }
};

inline TilePanel status_block(const StatusTiles &bar, int first_column, int columns) {
    TilePanel panel{columns, StatusRows, {}, std::vector<int8_t>(columns * StatusRows, -1)};
    for (int row = 0; row < StatusRows; ++row)
        for (int column = 0; column < columns; ++column) panel.tiles.push_back(status_tile(bar, row, first_column + column));
    return panel;
}

// Rows of tiles, padded to the widest with blanks.
inline TilePanel tile_rows(std::vector<PanelRow> rows) {
    size_t widest = 0;
    for (const auto &row : rows) widest = std::max(widest, row.tiles.size());
    TilePanel panel{static_cast<int>(widest), static_cast<int>(rows.size()), {}, {}};
    for (auto &row : rows) {
        row.tiles.resize(widest, BlankTile);
        row.owner.resize(widest, -1);
        panel.tiles.insert(panel.tiles.end(), row.tiles.begin(), row.tiles.end());
        panel.owner.insert(panel.owner.end(), row.owner.begin(), row.owner.end());
    }
    return panel;
}

struct FloatingHud { TilePanel left, right, cards; };

// At the top left the coins, in levels each player's P-meter (in co-op after the player's badge), then the
// world and the lives. At the top right the score, and the time in levels, over the cards.
inline FloatingHud floating_hud(const StatusTiles &bar, bool level, const std::vector<std::array<uint8_t, 8>> &meters) {
    auto copy = [&](PanelRow &row, int line, int first, int last) {
        for (int column = first; column <= last; ++column) row.add(status_tile(bar, line, column));
    };
    std::vector<PanelRow> left(1), right(1);
    const uint8_t tens = status_tile(bar, 1, 18); // The bar leaves it blank under ten coins
    left[0].add(CoinSign);
    left[0].add(TimesSign);
    left[0].add(tens == BlankTile ? ZeroDigit : tens);
    left[0].add(status_tile(bar, 1, 19));
    if (level) {
        for (size_t who = 0; who < meters.size(); ++who) {
            auto &row = left.emplace_back();
            if (meters.size() > 1) {
                row.add(BadgeLeft, static_cast<int8_t>(who));
                row.add(BadgeRight, static_cast<int8_t>(who));
                row.add(BlankTile);
            }
            for (uint8_t tile : meters[who]) row.add(tile, static_cast<int8_t>(who));
        }
        copy(right[0], 2, 8, 19); // Score, clock and time
    } else {
        copy(right[0], 2, 8, 14);
    }
    copy(left.emplace_back(), 1, 2, 6); // WORLD and its number
    copy(left.emplace_back(), 2, 2, 6); // The player's badge and lives
    return {tile_rows(left), tile_rows(right), status_block(bar, 21, 10)};
}

// Which pixels of a panel are the black around its frame: the ink connected to the panel's edge.
inline std::vector<uint8_t> panel_outside(const std::vector<uint8_t> &values, int width, int height) {
    std::vector<uint8_t> outside(values.size(), 0);
    std::vector<int> pending;
    auto visit = [&](int x, int y) {
        if (x < 0 || y < 0 || x >= width || y >= height) return;
        const int i = y * width + x;
        if (outside[i] || values[i] != StatusInk) return;
        outside[i] = 1;
        pending.push_back(i);
    };
    for (int x = 0; x < width; ++x) { visit(x, 0); visit(x, height - 1); }
    for (int y = 0; y < height; ++y) { visit(0, y); visit(width - 1, y); }
    while (!pending.empty()) {
        const int i = pending.back();
        pending.pop_back();
        const int x = i % width, y = i / width;
        visit(x - 1, y); visit(x + 1, y); visit(x, y - 1); visit(x, y + 1);
    }
    return outside;
}

struct PanelPlace { int left, top; };
struct FloatingPlaces { PanelPlace left, right, cards; };

// The cards' frames are drawn 3 pixels into their tiles, so they sit just under the score.
inline FloatingPlaces floating_places(int width, const FloatingHud &hud) {
    const int margin = width >= 320 ? 8 : 2, top = 4;
    const int right = width - margin - hud.right.columns * 8, cards = width - margin - hud.cards.columns * 8;
    return {{margin, top}, {right, top}, {cards, top + hud.right.rows * 8}};
}

} // namespace smb3
