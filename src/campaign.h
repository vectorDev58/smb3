#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>

namespace smb3 {

// Version 1 uses fixed-width byte fields in this order.
struct CampaignProgress {
    std::array<uint8_t, 4> magic{'S', 'M', 'B', '3'};
    uint8_t version = 1;
    uint8_t world = 0, players = 1, turn = 0;
    std::array<uint8_t, 2> lives{}, suits{};
    std::array<uint8_t, 128> completions{};
    std::array<std::array<uint8_t, 35>, 2> inventories{};
    std::array<uint8_t, 9> removed_objects{};
    std::array<uint8_t, 4> map_flags{};
    std::array<uint8_t, 32> checkpoint_hash{}, progress_hash{};
};

CampaignProgress capture_campaign_progress(int players, const uint8_t *checkpoint, size_t size);
void restore_campaign_progress(const CampaignProgress &progress);
std::optional<CampaignProgress> read_campaign_progress(const std::filesystem::path &path);
bool campaign_checkpoint_matches(const CampaignProgress &progress, const uint8_t *checkpoint, size_t size);
bool write_campaign_file(const std::filesystem::path &path, const void *data, size_t size);

}
