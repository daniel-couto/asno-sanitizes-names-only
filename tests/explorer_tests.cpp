#include "explorer_integration.hpp"
#include <gtest/gtest.h>

namespace {
struct Laboratory {
    asno::fs::path root;
    std::wstring registry_root;
    Laboratory() {
        auto build = asno::application_directory().parent_path();
        if (build.filename() != L"build")
            throw std::runtime_error("Tests must run below build");
        auto id = asno::uuid();
        root = build / L"test-fixtures" / asno::wide(id);
        asno::private_directory(root);
        asno::write_new(root / L"ASNO_TEST_FIXTURE", "Disposable ASNO integration fixture");
        registry_root = L"Software\\ASNO\\Tests\\" + asno::wide(id);
    }
    ~Laboratory() {
        const std::wstring prefix = L"Software\\ASNO\\Tests\\";
        if (registry_root.starts_with(prefix) && registry_root.size() == prefix.size() + 36)
            RegDeleteTreeW(HKEY_CURRENT_USER, registry_root.c_str());
    }
};
} // namespace
TEST(ExplorerIntegration, RegistrationIsPerUserAndDoesNotReplaceAnotherInstallation) {
    Laboratory lab;
    asno::Journal journal(lab.root / L"state");
    asno::ExplorerRegistry registry{lab.registry_root + L"\\Classes", lab.registry_root + L"\\Explorer"};
    auto directory = asno::application_directory();
    EXPECT_FALSE(asno::explorer_status(directory, registry).at("enabled").get<bool>());
    asno::register_explorer(directory, journal.directory(), true, registry);
    EXPECT_TRUE(asno::explorer_status(directory, registry).at("enabled").get<bool>());
    EXPECT_THROW(asno::register_explorer(lab.root, journal.directory(), true, registry), asno::Error);
    asno::register_explorer(directory, journal.directory(), false, registry);
    EXPECT_FALSE(asno::explorer_status(directory, registry).at("enabled").get<bool>());
}
TEST(ExplorerIntegration, FavoriteCacheContainsReferencesInsteadOfExecutableProfiles) {
    Laboratory lab;
    asno::Journal journal(lab.root / L"state");
    auto p = asno::builtin_profile();
    p["id"] = "meu-perfil";
    p["name"] = "Meu perfil & teste";
    journal.save_profile(p);
    asno::Json ref = {{"id", "meu-perfil"}, {"revision", 1}, {"builtin", false}};
    asno::set_menu_favorites(journal, asno::Json::array({ref}));
    asno::write_menu_cache(journal);
    auto cache = asno::read_json(journal.directory() / L"explorer-menu.json");
    ASSERT_EQ(cache["profiles"].size(), 1);
    EXPECT_EQ(cache["profiles"][0]["id"], "meu-perfil");
    EXPECT_FALSE(cache["profiles"][0].contains("rules"));
    EXPECT_EQ(asno::menu_profile(journal, ref), p);
    asno::set_menu_favorites(journal, asno::Json::array());
    asno::write_menu_cache(journal);
    EXPECT_TRUE(asno::read_json(journal.directory() / L"explorer-menu.json")["profiles"].empty());
}
TEST(ExplorerIntegration, BuiltinAndImportedSameRevisionCannotBeConfused) {
    Laboratory lab;
    asno::Journal journal(lab.root / L"state");
    auto p = asno::builtin_profile();
    p["name"] = "Personalizado com mesmo ID";
    journal.save_profile(p);
    EXPECT_EQ(
        asno::menu_profile(journal, {{"id", p.at("id")}, {"revision", 1}, {"builtin", false}}).at("name"),
        p.at("name"));
    EXPECT_EQ(asno::menu_profile(journal, {{"id", p.at("id")}, {"revision", 1}, {"builtin", true}}),
              asno::builtin_profile());
}
TEST(ExplorerIntegration, EveryBuiltinPresetCanBeReferencedWithoutImport) {
    Laboratory lab;
    asno::Journal journal(lab.root / L"state");
    for (const auto& preset : asno::builtin_profiles()) {
        asno::Json ref = {{"id", preset.at("id")}, {"revision", preset.at("revision")}, {"builtin", true}};
        EXPECT_EQ(asno::menu_profile(journal, ref), preset);
        asno::set_menu_favorites(journal, asno::Json::array({ref}));
        asno::write_menu_cache(journal);
        EXPECT_EQ(asno::read_json(journal.directory() / L"explorer-menu.json")["profiles"][0]["id"], preset.at("id"));
    }
}
