#pragma once
#include "asno.hpp"
namespace asno {
struct ExplorerRegistry {
    std::wstring classes = L"Software\\Classes";
    std::wstring settings = L"Software\\ASNO\\Explorer";
};
fs::path application_directory();
Json explorer_status(const fs::path& directory, const ExplorerRegistry& registry = {});
void register_explorer(const fs::path& directory, const fs::path& state, bool enabled,
                       const ExplorerRegistry& registry = {});
Json menu_favorites(Journal& journal);
Json menu_profile(Journal& journal, const Json& reference);
void set_menu_favorites(Journal& journal, const Json& favorites);
void write_menu_cache(Journal& journal);
void configure_explorer(HWND owner, const fs::path& state);
} // namespace asno
