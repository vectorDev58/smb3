#include "art.h"
#include "resource_packs.h"
#include "ui_host.h"
#include <cstdio>
#include <unordered_map>
#include "webp/decode.h"

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_MAX_DIMENSIONS 8192
#include "stb_image.h"
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#include "third_party/stb_image_write.h" // recomp-ui's full copy; NESRecomp's writes RGB only.

#ifdef CYC_WITH_SDL
#include <SDL.h>
#endif

namespace smb3 {
namespace {
struct ArtCache {
    bool loaded = false;
    std::vector<std::filesystem::path> sprite_directories; // resource_packs/*/Sprites, as in SMB1 Remastered packs.
    std::unordered_map<std::string, Image> images;
    bool exporting = false; // --export-assets rebuilds assets/ from the downloads, so it skips the old copy.
    std::vector<std::string> converted_images; // Names built from the downloads, in the order they were made.
    int character_count = 2;
} art_cache;
}

bool art_available() { return !art_cache.sprite_directories.empty(); }
int available_characters() { return art_cache.character_count; }

static Image rgba_image(const unsigned char *rgba, int width, int height) {
    Image result;
    result.width = width;
    result.height = height;
    result.pixels.resize(static_cast<size_t>(width) * height);
    for (size_t i = 0; i < result.pixels.size(); ++i)
        result.pixels[i] = (uint32_t(rgba[i * 4 + 3]) << 24) |
                          (uint32_t(rgba[i * 4]) << 16) |
                          (uint32_t(rgba[i * 4 + 1]) << 8) | rgba[i * 4 + 2];
    return result;
}

// Reading via filesystem preserves non-ASCII paths on Windows.
static FILE *open_file(const std::filesystem::path &path, bool write = false) {
#ifdef _WIN32
    return _wfopen(path.c_str(), write ? L"wb" : L"rb");
#else
    return std::fopen(path.c_str(), write ? "wb" : "rb");
#endif
}

static bool write_png(const std::filesystem::path &path, const Image &picture) {
    std::vector<unsigned char> rgba(picture.pixels.size() * 4);
    for (size_t i = 0; i < picture.pixels.size(); ++i) {
        const uint32_t pixel = picture.pixels[i];
        rgba[i * 4] = pixel >> 16 & 255;
        rgba[i * 4 + 1] = pixel >> 8 & 255;
        rgba[i * 4 + 2] = pixel & 255;
        rgba[i * 4 + 3] = pixel >> 24;
    }
    FILE *file = open_file(path, true);
    if (!file) return false;
    const auto put = [](void *context, void *data, int size) {
        std::fwrite(data, 1, size, static_cast<FILE *>(context));
    };
    const bool encoded = stbi_write_png_to_func(put, file, picture.width, picture.height, 4, rgba.data(),
                                                picture.width * 4);
    const bool written = !std::ferror(file);
    return (std::fclose(file) == 0) && encoded && written;
}

static bool png_size(const std::filesystem::path &path, int &width, int &height) {
    FILE *file = open_file(path);
    if (!file) return false;
    int channels = 0;
    const bool valid = stbi_info_from_file(file, &width, &height, &channels);
    std::fclose(file);
    return valid;
}

static Image load_image(const std::filesystem::path &path, int64_t max_pixels = 4194304) {
    FILE *file = open_file(path);
    if (!file) return {};
    int channels = 0;
    int width = 0, height = 0;
    if (!stbi_info_from_file(file, &width, &height, &channels) ||
        width <= 0 || height <= 0 || static_cast<int64_t>(width) * height > max_pixels) {
        std::fclose(file);
        return {};
    }
    unsigned char *rgba = stbi_load_from_file(file, &width, &height, &channels, 4);
    std::fclose(file);
    if (!rgba) return {};
    Image result = rgba_image(rgba, width, height);
    stbi_image_free(rgba);
    return result;
}

std::vector<uint8_t> read_file(const std::filesystem::path &path, size_t limit) {
    std::error_code error;
    const auto size = std::filesystem::file_size(path, error);
    if (error || size > limit) return {};
    FILE *file = open_file(path);
    if (!file) return {};
    std::vector<uint8_t> data(static_cast<size_t>(size));
    const bool complete = (data.empty() || std::fread(data.data(), 1, data.size(), file) == data.size()) &&
                          std::fgetc(file) == EOF && !std::ferror(file);
    std::fclose(file);
    if (!complete) data.clear();
    return data;
}

// The newer character sheet is published as WebP. Only that exact size is decoded.
static Image load_webp(const std::filesystem::path &path, int width, int height) {
    const auto data = read_file(path, 16 * 1024 * 1024);
    int actual_width = 0, actual_height = 0;
    if (data.empty() || !WebPGetInfo(data.data(), data.size(), &actual_width, &actual_height) ||
        actual_width != width || actual_height != height) return {};
    uint8_t *rgba = WebPDecodeRGBA(data.data(), data.size(), &actual_width, &actual_height);
    if (!rgba) return {};
    Image result = rgba_image(rgba, actual_width, actual_height);
    WebPFree(rgba);
    return result;
}

static Image load_art(const std::string &name) {
    Image result;
    for (size_t i = 0; result.empty() && i < art_cache.sprite_directories.size(); ++i) result = load_image(art_cache.sprite_directories[i] / name);
    return result;
}

const Image &image(const std::string &name) {
    auto found = art_cache.images.find(name);
    if (found == art_cache.images.end()) found = art_cache.images.emplace(name, load_art(name)).first;
    return found->second;
}

const Image &player_sheet(int index, const char *filename) {
    return image(std::string("Players/") + Characters[index] + "/" + filename);
}

smb3::Sprite player_sprite(int index, unsigned form, unsigned cell) {
    if (index < 2 || index > 3) return {};
    const char *const sheets[] = {"Small.png", "Big.png", "Fire.png"};
    const char *sheet = form >= 3 || (!form && cell >= 24) ? "Campaign.png" : sheets[form];
    return smb3::reference_sprite(player_sheet(index, sheet), form, cell);
}

static bool any_missing(std::initializer_list<const char *> names) {
    for (const char *name : names)
        if (image(name).empty()) return true;
    return false;
}

static void add_missing(smb3::NamedImages art) {
    for (auto &[name, picture] : art)
        if (image(name).empty()) {
            art_cache.converted_images.push_back(name);
            art_cache.images[name] = std::move(picture);
        }
}

// Packs follow SMB1 Remastered: each folder in resource_packs/ keeps its art under Sprites/.
// The character sheets and Vryell's icons are converted here from the player's downloads.
// shortcut: ZIP downloads must be extracted first; read them in place if players keep missing that step.
static void load_resource_packs(const std::filesystem::path &root) {
    std::error_code error;
    std::filesystem::create_directories(root, error); // Shows players where packs go.
    std::vector<std::filesystem::path> files;
    const size_t first_pack = art_cache.sprite_directories.size();
    for (std::filesystem::recursive_directory_iterator entry(
             root, std::filesystem::directory_options::skip_permission_denied, error), end;
         !error && entry != end; entry.increment(error)) {
        if (!entry->is_directory(error)) files.push_back(entry->path());
        else if (entry->path().filename() == "Sprites") {
            art_cache.sprite_directories.push_back(entry->path());
            entry.disable_recursion_pending();
        }
    }
    std::sort(art_cache.sprite_directories.begin() + first_pack, art_cache.sprite_directories.end());
    std::sort(files.begin(), files.end());
    constexpr int64_t SheetPixels = 1 << 24;
    for (const auto &file : files) {
        const auto extension = file.extension();
        int width = 0, height = 0;
        const bool png = extension == ".png" && png_size(file, width, height);
        if (png && width == smb3::CampaignSheetWidth && height == smb3::CampaignSheetHeight) {
            if (any_missing({"Players/Luigi/Campaign.png", "Players/Toad/Campaign.png", "Players/Toadette/Campaign.png"}))
                add_missing(smb3::campaign_art(load_image(file, SheetPixels)));
        } else if ((png && width == smb3::ReferenceSheetWidth && height == smb3::ReferenceSheetHeight) ||
                   extension == ".webp") {
            if (any_missing({"Players/Mario/Selector.png", "Players/Luigi/Selector.png", "Players/Toad/Selector.png",
                             "Players/Toadette/Selector.png", "Players/Luigi/Map.png", "Players/Toad/Map.png",
                             "Players/Toadette/Map.png", "Players/Luigi/Airborne.png", "Players/Toad/Airborne.png",
                             "Players/Toadette/Airborne.png"}))
                add_missing(smb3::reference_art(png ? load_image(file, SheetPixels) :
                    load_webp(file, smb3::ReferenceSheetWidth, smb3::ReferenceSheetHeight)));
        } else if (png && file.filename() == "kb_dark_all.png" && any_missing({"Controls/Hints.png"})) {
            add_missing({{"Controls/Hints.png",
                          smb3::hint_atlas(load_image(file), load_image(file.parent_path() / "controller_xbox.png"))}});
        }
    }
}

// Saves, resource packs and the prepared art live beside the executable.
std::filesystem::path executable_directory() {
    std::filesystem::path base = std::filesystem::current_path();
#ifdef CYC_WITH_SDL
    char *executable_path = SDL_GetBasePath();
    if (executable_path) { base = std::filesystem::u8path(executable_path); SDL_free(executable_path); }
#endif
    return base;
}

void load_local_art() {
    if (art_cache.loaded) return;
    art_cache.loaded = true;
    art_cache.images.clear(); // Drop lookups made before the packs were found.
    const std::filesystem::path base = executable_directory();
    // The prepared copy comes first; the conversions below then find their output and skip the downloads.
    const auto prepared = base / "assets" / "Sprites";
    std::error_code error;
    if (!art_cache.exporting && std::filesystem::is_directory(prepared, error)) art_cache.sprite_directories.push_back(prepared);
    load_resource_packs(base / "resource_packs");
    art_cache.character_count = 4;
    // Form 3 reads Campaign.png, which Toad and Toadette need for every suit beyond Fire.
    for (int index = 2; index < 4; ++index)
        for (unsigned form = 0; form < 4; ++form)
            if (!smb3::sprite_visible(player_sprite(index, form, 0))) art_cache.character_count = 2;
}

// --export-assets DIR: writes the art converted from resource_packs/ for tools/smb3.py assets, then exits.
bool export_assets(const char *directory) {
    art_cache.exporting = true;
    load_local_art();
    for (const auto &name : art_cache.converted_images) {
        const auto path = std::filesystem::u8path(directory) / name;
        std::error_code error;
        std::filesystem::create_directories(path.parent_path(), error);
        if (error || !write_png(path, art_cache.images[name])) {
            std::fprintf(stderr, "Could not write %s\n", path.u8string().c_str());
            return false;
        }
        std::printf("%s\n", name.c_str());
    }
    return true;
}

unsigned little16(const uint8_t *bytes) { return bytes[0] | bytes[1] << 8; }
uint32_t little32(const uint8_t *bytes) { return little16(bytes) | uint32_t(little16(bytes + 2)) << 16; }

uint32_t crc32(const std::vector<uint8_t> &bytes) {
    uint32_t crc = 0xffffffff;
    for (const uint8_t byte : bytes) {
        crc ^= byte;
        for (int bit = 0; bit < 8; ++bit) crc = crc >> 1 ^ (0xedb88320 & (0u - (crc & 1)));
    }
    return ~crc;
}

// smb3-pc-assets.zip from tools/smb3.py assets: Sprites/, credits/ and CREDITS.md, stored or deflated.
// Every file is checked (name, size, CRC) into a staging folder, which then becomes `destination`.
// CREDITOS.md is the credits page's name in the art ZIPs shared before it was renamed.
bool credits_page(const std::string &name) { return name == "CREDITS.md" || name == "CREDITOS.md"; }

static bool install_assets_zip(const std::filesystem::path &zip, const std::filesystem::path &destination) {
    const auto data = read_file(zip, 64u << 20);
    const auto staging = destination.parent_path() / "assets.tmp";
    std::error_code error;
    std::filesystem::remove_all(staging, error);
    auto fail = [&] { std::filesystem::remove_all(staging, error); return false; };
    size_t end = std::string::npos;
    for (size_t i = data.size() >= 22 ? data.size() - 22 + 1 : 0; i-- > 0 && data.size() - i <= 22 + 65535;)
        if (little32(&data[i]) == 0x06054b50) { end = i; break; }
    if (end == std::string::npos) return false;
    const unsigned count = little16(&data[end + 10]);
    size_t at = little32(&data[end + 16]);
    bool credits = false, sprites = false;
    // Entries may share one local file, so each 16 MiB limit alone does not bound what gets written.
    uint64_t unpacked = 0;
    for (unsigned entry = 0; entry < count; ++entry) {
        if (at + 46 > data.size() || little32(&data[at]) != 0x02014b50) return fail();
        const unsigned method = little16(&data[at + 10]), name_length = little16(&data[at + 28]);
        const uint32_t crc = little32(&data[at + 16]), packed = little32(&data[at + 20]), size = little32(&data[at + 24]);
        const size_t local = little32(&data[at + 42]);
        if (at + 46 + name_length > data.size()) return fail();
        const std::string name(reinterpret_cast<const char *>(&data[at + 46]), name_length);
        at += 46 + name_length + little16(&data[at + 30]) + little16(&data[at + 32]);
        if (name.empty() || name.back() == '/') continue; // A folder
        const bool known = credits_page(name) || !name.rfind("Sprites/", 0) || !name.rfind("credits/", 0);
        if (!known || name.find("..") != std::string::npos || name.find_first_of("\\:") != std::string::npos ||
            size > (16u << 20) || (unpacked += size) > (256u << 20) || local + 30 > data.size() ||
            little32(&data[local]) != 0x04034b50) return fail();
        const size_t start = local + 30 + little16(&data[local + 26]) + little16(&data[local + 28]);
        if (start + packed > data.size()) return fail();
        std::vector<uint8_t> file;
        if (method == 0 && packed == size) file.assign(data.data() + start, data.data() + start + packed);
        else if (method == 8) {
            file.resize(size);
            char empty_output = 0; // The decoder needs a valid pointer even for an empty buffer.
            const int output_size = static_cast<int>(size);
            const int length = stbi_zlib_decode_noheader_buffer(
                size ? reinterpret_cast<char *>(file.data()) : &empty_output, output_size,
                reinterpret_cast<const char *>(data.data() + start), static_cast<int>(packed));
            if (length != output_size) return fail();
        } else return fail();
        if (crc32(file) != crc) return fail();
        const auto path = staging / std::filesystem::u8path(name);
        std::filesystem::create_directories(path.parent_path(), error);
        FILE *output = error ? nullptr : open_file(path, true);
        const bool written = output && std::fwrite(file.data(), 1, file.size(), output) == file.size();
        if (output && std::fclose(output)) return fail();
        if (!written) return fail();
        credits |= credits_page(name);
        sprites |= !name.rfind("Sprites/", 0);
    }
    if (!credits || !sprites) return fail();
    // Only the ZIP's own entries are replaced: a source build keeps recomp-ui's fonts/ and img/ in assets/.
    std::filesystem::create_directories(destination, error);
    for (const char *entry : {"Sprites", "credits", "CREDITS.md", "CREDITOS.md"}) {
        std::filesystem::remove_all(destination / entry, error);
        if (!error && std::filesystem::exists(staging / entry, error))
            std::filesystem::rename(staging / entry, destination / entry, error);
        if (error) return fail();
    }
    std::filesystem::remove_all(staging, error);
    return true;
}

} // namespace smb3

// The launcher (src/ui_host.c) installs smb3-pc-assets.zip when there is no art beside the executable.
extern "C" bool smb3_assets_missing(void) {
    const auto base = smb3::executable_directory();
    std::error_code error;
    return !std::filesystem::is_directory(base / "assets" / "Sprites", error) &&
           (!std::filesystem::is_directory(base / "resource_packs", error) ||
            std::filesystem::is_empty(base / "resource_packs", error));
}
extern "C" bool smb3_install_assets(const char *zip) {
    return zip && *zip && smb3::install_assets_zip(std::filesystem::u8path(zip), smb3::executable_directory() / "assets");
}
