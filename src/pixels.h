#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace smb3 {
struct Image {
    int width = 0, height = 0;
    std::vector<uint32_t> pixels;
    bool empty() const { return pixels.empty(); }
    uint32_t at(int x, int y) const {
        return x >= 0 && y >= 0 && x < width && y < height ? pixels[y * width + x] : 0;
    }
};

inline unsigned tile_pixel(const uint8_t *tile, int x, int y) {
    const int shift = 7 - x;
    return ((tile[y] >> shift) & 1) | (((tile[y + 8] >> shift) & 1) << 1);
}

inline uint32_t blend(uint32_t under, uint32_t over) {
    const unsigned alpha = over >> 24;
    uint32_t result = 0xff000000;
    for (int shift : {0, 8, 16}) {
        unsigned value = (((over >> shift) & 255) * alpha +
                          ((under >> shift) & 255) * (255 - alpha) + 127) / 255;
        result |= value << shift;
    }
    return result;
}

inline uint32_t dim(uint32_t pixel, unsigned light) {
    if (light == 255) return pixel;
    uint32_t result = pixel & 0xff000000;
    for (int shift : {0, 8, 16})
        result |= ((((pixel >> shift) & 255) * light + 127) / 255) << shift;
    return result;
}

// Classic graphics point this at the console's own 64 colors for the frame; null keeps the remaster's.
inline const uint32_t *classic_palette = nullptr;

// Shared NES color indices keep every original animation, tile and palette cycle.
inline uint32_t color(unsigned index) {
    if (classic_palette) return classic_palette[index & 63];
    static constexpr uint32_t palette[64] = {
        0x77756c,0x1d319a,0x2f1fae,0x5b1a9b,0x7f196c,0x8f2337,0x8e301a,0x71411a,
        0x485717,0x226a20,0x186d29,0x18674d,0x1a5477,0x292823,0x292823,0x292823,
        0xb6b3a4,0x3a70e2,0x604ee7,0x993cdf,0xc438ae,0xde4866,0xd96629,0xbc7f2b,
        0x89a12b,0x4eb231,0x2bb143,0x26aa80,0x2896c1,0x292823,0x292823,0x292823,
        0xfff5dc,0x86b8f5,0xa994f6,0xdd81f0,0xf87be1,0xff8bae,0xffa75e,0xf0c351,
        0xc7dd55,0x95eb51,0x6eeb77,0x63efc9,0x7adcef,0x77756c,0x292823,0x292823,
        0xfff9eb,0xcde2fc,0xddd4fc,0xf0ccf9,0xfccaf5,0xffd0d9,0xffdabb,0xfbe7b0,
        0xe8f0ac,0xd3f6af,0xc2f6c5,0xbcf7e3,0xc5eff4,0xb6b3a4,0x292823,0x292823
    };
    return 0xff000000 | palette[index & 63];
}

inline uint32_t sprite_color(unsigned index) {
    index &= 63;
    if (classic_palette) return classic_palette[index];
    if ((index & 15) >= 14 || index == 0x0d || index == 0x1d) return 0xff1f1f1f;
    switch (index) {
    case 0x16: return 0xfff73910;
    case 0x27: return 0xffffaf55;
    case 0x2a: return 0xff28b835;
    case 0x36: return 0xffffd9b2;
    default: return color(index);
    }
}

inline unsigned sprite_palette_light(const uint8_t *current, const uint8_t *target) {
    auto brightest = [](const uint8_t *palette) {
        unsigned brightness = 0;
        for (int i = 1; i < 4; ++i) {
            const unsigned shade = (palette[i] >> 4) & 3;
            const unsigned hue = palette[i] & 15;
            if (hue < 13 || (hue == 13 && shade >= 2))
                brightness = std::max(brightness, shade + 1);
        }
        return brightness;
    };
    const unsigned full = brightest(target);
    return full ? std::min(brightest(current), full) * 255 / full : 255;
}

inline int wrap(int value, int size) { return (value % size + size) % size; }

inline int unwrap(int value, int reference, int period = 256) {
    return reference + wrap(value - reference + period / 2, period) - period / 2;
}

// Scores, debris, coins and the shell's kill flash keep an eight-bit X relative to the NES screen.
// Pick the copy, 256 pixels apart, nearest to whatever spawned it (the player, an actor or an effect).
inline int wrapped_effect_x(int x8, const std::vector<int> &anchors, int left, int right) {
    int best = x8, distance = 1 << 30;
    for (int x = x8 - 768; x < x8 + 1024; x += 256) {
        if (x < left || x >= right) continue;
        for (int anchor : anchors)
            if (std::abs(x - anchor) < distance) { distance = std::abs(x - anchor); best = x; }
    }
    return best;
}

// SMB1 Remastered's rainbow star: the sprite's shading over a hue that moves with phase.
inline uint32_t rainbow(uint32_t pixel, int phase) {
    const unsigned light = (((pixel >> 16) & 255) * 77 + ((pixel >> 8) & 255) * 151 + (pixel & 255) * 28) >> 8;
    if (light < 48) return pixel; // Outlines stay dark.
    const int hue = wrap(phase, 360);
    auto channel = [&](int n) {
        const int k = (n * 60 + hue) % 360;
        const int ramp = std::max(0, std::min({k, 240 - k, 60}));
        return unsigned(255 - 255 * ramp / 60) * (96 + light * 5 / 8) / 255;
    };
    return 0xff000000 | channel(5) << 16 | channel(3) << 8 | channel(1);
}

inline int native_origin(int camera, int width, int level_width) {
    if (level_width <= width) return std::clamp((width - level_width) / 2 + camera, 0, width - 256);
    const int left = std::clamp(camera - (width - 256) / 2, 0, level_width - width);
    return std::clamp(camera - left, 0, width - 256);
}

inline int level_origin(int camera, int width, int level_width, int goal_x = -1) {
    if (goal_x < 0) return native_origin(camera, width, level_width);
    const int center = (width - 256) / 2;
    const int start = std::max(0, center - std::max(0, goal_x - 192));
    return std::clamp(camera + start, 0, center);
}

inline int goal_position(const uint8_t *cart, size_t size) {
    if (!cart || size < 0x1bd1) return -1;
    for (int index = 0; index < 48; ++index) {
        const int id = cart[0x1b41 + index * 3];
        if (id == 0xff) break;
        if (id == 0x41) return cart[0x1b42 + index * 3] * 16;
    }
    return -1;
}

inline int backdrop_height(int camera_y) { return camera_y - 239; }

inline int parallax_offset(int view_left, int width, int divisor) {
    return (view_left + width / 2) / divisor - width / 2;
}

inline uint32_t sprite_priority(uint32_t previous, uint32_t pixel, bool behind, bool opaque) {
    // A sprite behind the background still masks sprites with a lower OAM priority.
    return !(pixel >> 24) ? previous : behind && opaque ? 0 : pixel;
}

template<typename Pixel>
inline void shadow(uint32_t *canvas, int width, int height, const std::vector<Pixel> &mask,
                   int dx = 3, int dy = 4, const uint8_t *cover = nullptr) {
    for (int y = dy; y < height; ++y)
        for (int x = dx; x < width; ++x) {
            const int i = y * width + x;
            if (mask[(y - dy) * width + x - dx] && !mask[i] && (!cover || !cover[i]))
                canvas[i] = blend(canvas[i], 0x66000000);
        }
}
}
