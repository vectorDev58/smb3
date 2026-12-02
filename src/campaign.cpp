#include "campaign.h"
#include "cyc_core.h"
#include "cyc_mod.h"
#include "sha256.h"

#include <algorithm>
#include <cstddef>
#include <fstream>

namespace smb3 {
namespace {

constexpr uint16_t CurrentPlayer = 0x726, World = 0x727, Lives = 0x736, MapSuits = 0x746;
constexpr uint16_t MapFlags = 0x796f, MapCompletions = 0x7d00, Inventory = 0x7d80, MapObjects = 0x7f15;
constexpr size_t InventoryItems = 28, InventoryCards = 3;
static_assert(sizeof(CampaignProgress) == 287);

using Digest = std::array<uint8_t, 32>;

Digest digest(const void *data, size_t size) {
    Digest result{};
    if (data) recompui_sha256_compute(static_cast<const uint8_t *>(data), size, result.data());
    return result;
}

Digest progress_digest(const CampaignProgress &progress) {
    return digest(&progress, offsetof(CampaignProgress, progress_hash));
}

}

CampaignProgress capture_campaign_progress(int players, const uint8_t *checkpoint, size_t size) {
    const auto *ram = cyc_cpu_ram();
    CampaignProgress progress;
    progress.world = ram[World];
    progress.players = static_cast<uint8_t>(players);
    progress.turn = ram[CurrentPlayer];
    std::copy_n(ram + Lives, progress.lives.size(), progress.lives.begin());
    std::copy_n(ram + MapSuits, progress.suits.size(), progress.suits.begin());
    for (size_t i = 0; i < progress.completions.size(); ++i)
        progress.completions[i] = cyc_mod_peek(MapCompletions + i);
    for (size_t player = 0; player < progress.inventories.size(); ++player) {
        auto &inventory = progress.inventories[player];
        for (size_t i = 0; i < inventory.size(); ++i)
            inventory[i] = cyc_mod_peek(Inventory + player * inventory.size() + i);
    }
    for (size_t i = 0; i < progress.removed_objects.size(); ++i)
        progress.removed_objects[i] = cyc_mod_peek(MapObjects + i) == 0;
    for (size_t i = 0; i < progress.map_flags.size(); ++i)
        progress.map_flags[i] = cyc_mod_peek(MapFlags + i) != 0;
    progress.checkpoint_hash = digest(checkpoint, size);
    progress.progress_hash = progress_digest(progress);
    return progress;
}

void restore_campaign_progress(const CampaignProgress &progress) {
    cyc_mod_poke(CurrentPlayer, progress.turn);
    for (size_t player = 0; player < progress.lives.size(); ++player) {
        cyc_mod_poke(Lives + player, progress.lives[player]);
        cyc_mod_poke(MapSuits + player, progress.suits[player]);
        const auto &inventory = progress.inventories[player];
        for (size_t i = 0; i < inventory.size(); ++i)
            cyc_mod_poke(Inventory + player * inventory.size() + i, inventory[i]);
    }
    for (size_t i = 0; i < progress.completions.size(); ++i)
        cyc_mod_poke(MapCompletions + i, progress.completions[i]);
    for (size_t i = 0; i < progress.removed_objects.size(); ++i)
        if (progress.removed_objects[i]) cyc_mod_poke(MapObjects + i, 0);
    for (size_t i = 0; i < progress.map_flags.size(); ++i)
        cyc_mod_poke(MapFlags + i, progress.map_flags[i]);
}

std::optional<CampaignProgress> read_campaign_progress(const std::filesystem::path &path) {
    CampaignProgress progress;
    std::ifstream file(path, std::ios::binary);
    if (!file.read(reinterpret_cast<char *>(&progress), sizeof progress) ||
        file.peek() != std::ifstream::traits_type::eof() || file.bad() ||
        progress.magic != CampaignProgress{}.magic || progress.version != 1 || progress.world > 7 ||
        progress.players < 1 || progress.players > 3 || progress.turn > (progress.players == 2) ||
        progress.progress_hash != progress_digest(progress)) return std::nullopt;
    for (const auto &inventory : progress.inventories) {
        const auto cards = inventory.begin() + InventoryItems;
        if (std::any_of(inventory.begin(), cards, [](uint8_t item) { return item > 13; }) ||
            std::any_of(cards, cards + InventoryCards, [](uint8_t card) { return card > 3; }))
            return std::nullopt;
    }
    if (std::any_of(progress.suits.begin(), progress.suits.end(), [](uint8_t suit) { return suit > 9; }))
        return std::nullopt;
    return progress;
}

bool campaign_checkpoint_matches(const CampaignProgress &progress, const uint8_t *checkpoint, size_t size) {
    return size != 0 && progress.checkpoint_hash == digest(checkpoint, size);
}

bool write_campaign_file(const std::filesystem::path &path, const void *data, size_t size) {
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    if (error) return false;
    auto temporary = path;
    temporary += ".tmp";
    std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
    file.write(static_cast<const char *>(data), static_cast<std::streamsize>(size));
    file.close();
    if (file) {
        std::filesystem::rename(temporary, path, error);
        if (!error) return true;
    }
    std::filesystem::remove(temporary, error);
    return false;
}

}
