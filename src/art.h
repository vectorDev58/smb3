#pragma once

#include "characters.h"
#include <filesystem>
#include <string>
#include <vector>

namespace smb3 {

inline constexpr const char *Characters[] = {"Mario", "Luigi", "Toad", "Toadette"};

std::filesystem::path executable_directory();
std::vector<uint8_t> read_file(const std::filesystem::path &path, size_t limit);
void load_local_art();
bool art_available();
int available_characters();
const Image &image(const std::string &name);
const Image &player_sheet(int index, const char *filename);
Sprite player_sprite(int index, unsigned form, unsigned cell);
bool export_assets(const char *directory);

} // namespace smb3
