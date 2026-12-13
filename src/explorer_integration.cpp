#include "explorer_integration.hpp"
#include <algorithm>
#include <appmodel.h>
#include <shlobj.h>

namespace asno {
namespace {
const std::wstring clsid = L"{8D8B99B7-E86F-4C2D-97E4-912FD75D6806}";
bool packaged_process() {
    UINT32 length = 0;
    return GetCurrentPackageFullName(&length, nullptr) == ERROR_INSUFFICIENT_BUFFER;
}
std::wstring registry_text(const std::wstring& key, const wchar_t* name = nullptr) {
    DWORD type = 0, size = 0;
    auto code = RegGetValueW(HKEY_CURRENT_USER, key.c_str(), name, RRF_RT_REG_SZ, &type, nullptr, &size);
    if (code == ERROR_FILE_NOT_FOUND)
        return L"";
    if (code != ERROR_SUCCESS || size > 65536)
        throw Error("registry_error", "Nao foi possivel ler configuracao do Explorer.");
    std::wstring value(size / sizeof(wchar_t), L'\0');
    code = RegGetValueW(HKEY_CURRENT_USER, key.c_str(), name, RRF_RT_REG_SZ, nullptr, value.data(), &size);
    if (code != ERROR_SUCCESS)
        throw Error("registry_error", "Nao foi possivel ler registro.");
    while (!value.empty() && value.back() == L'\0')
        value.pop_back();
    return value;
}
void registry_write(const std::wstring& key, const wchar_t* name, const std::wstring& value) {
    HKEY handle = nullptr;
    auto code = RegCreateKeyExW(HKEY_CURRENT_USER, key.c_str(), 0, nullptr, 0, KEY_SET_VALUE, nullptr,
                                &handle, nullptr);
    if (code == ERROR_SUCCESS) {
        code = RegSetValueExW(handle, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(value.c_str()),
                              static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
        RegCloseKey(handle);
    }
    if (code != ERROR_SUCCESS)
        throw Error("registry_error", "Nao foi possivel registrar o menu para este usuario (Windows " +
                                          std::to_string(code) + ").");
}
void registry_remove(const std::wstring& key) {
    auto code = RegDeleteTreeW(HKEY_CURRENT_USER, key.c_str());
    if (code != ERROR_SUCCESS && code != ERROR_FILE_NOT_FOUND)
        throw Error("registry_error", "Nao foi possivel remover a chave propria do ASNO.");
}
Json lookup_profile(Journal& journal, const Json& key) {
    auto builtin = builtin_profile();
    if (key.value("builtin", false)) {
        for (const auto& preset : builtin_profiles())
            if (key.at("id") == preset.at("id") && key.at("revision") == preset.at("revision"))
                return preset;
        throw Error("profile_not_found", "Preset nao encontrado.");
    }
    for (const auto& profile : journal.profiles())
        if (profile.at("id") == key.at("id") && profile.at("revision") == key.at("revision"))
            return profile;
    if (!key.contains("builtin") && key.at("id") == builtin.at("id") &&
        key.at("revision") == builtin.at("revision"))
        return builtin;
    throw Error("profile_not_found", "Perfil favorito nao encontrado no catalogo local.");
}
fs::path shell_path(const fs::path& directory) {
    return absolute_path(directory) / L"ASNO.Shell.dll";
}
} // namespace
fs::path application_directory() {
    wchar_t path[32768]{};
    auto count = GetModuleFileNameW(nullptr, path, 32768);
    if (!count || count >= 32768)
        win_error("Localizar aplicativo");
    return fs::path(path).parent_path();
}
Json explorer_status(const fs::path& directory, const ExplorerRegistry& registry) {
    auto dll = shell_path(directory);
    auto class_path = registry.classes + L"\\CLSID\\" + clsid + L"\\InprocServer32";
    auto registered = registry_text(class_path);
    bool ours = !registered.empty() &&
                CompareStringOrdinal(registered.c_str(), -1, dll.c_str(), -1, TRUE) == CSTR_EQUAL;
    bool handlers = true;
    for (const auto& type : {L"*", L"Directory"})
        handlers &=
            registry_text(registry.classes + L"\\" + type + L"\\shellex\\ContextMenuHandlers\\ASNO") == clsid;
    return {{"enabled", ours && handlers},
            {"other_installation", !registered.empty() && !ours},
            {"dll_path", utf8(registered)},
            {"state_directory", utf8(registry_text(registry.settings, L"StateDirectory"))},
            {"packaged", packaged_process()},
            {"modern_menu", packaged_process() ? "managed_by_package" : "requires_signed_package"}};
}
void register_explorer(const fs::path& directory, const fs::path& state, bool enabled,
                       const ExplorerRegistry& registry) {
    if (packaged_process())
        throw Error("package_managed_integration",
                    "Nesta instalacao o menu e gerenciado pelo pacote do Windows, sem registro classico manual.");
    auto status = explorer_status(directory, registry);
    if (status.at("other_installation").get<bool>())
        throw Error(
            "integration_conflict",
            "Outra pasta do ASNO ja possui esta integracao. Desative-a na outra instalacao antes de trocar.");
    const auto class_path = registry.classes + L"\\CLSID\\" + clsid;
    if (enabled) {
        auto dll = shell_path(directory);
        auto exe = absolute_path(directory) / L"ASNO.Desktop.exe";
        auto dll_handle = lock_path(dll);
        auto exe_handle = lock_path(exe);
        auto state_handle = lock_path(state);
        auto registered_before = registry_text(class_path + L"\\InprocServer32");
        try {
            registry_write(class_path + L"\\InprocServer32", nullptr, dll.native());
            registry_write(class_path + L"\\InprocServer32", L"ThreadingModel", L"Apartment");
            for (const auto& type : {L"*", L"Directory"})
                registry_write(registry.classes + L"\\" + type + L"\\shellex\\ContextMenuHandlers\\ASNO",
                               nullptr, clsid);
            registry_write(registry.settings, L"StateDirectory", absolute_path(state).native());
        } catch (...) {
            if (registered_before.empty()) {
                for (const auto& type : {L"*", L"Directory"}) {
                    auto path = registry.classes + L"\\" + type + L"\\shellex\\ContextMenuHandlers\\ASNO";
                    if (registry_text(path) == clsid)
                        RegDeleteTreeW(HKEY_CURRENT_USER, path.c_str());
                }
                RegDeleteTreeW(HKEY_CURRENT_USER, class_path.c_str());
            }
            throw;
        }
    } else {
        for (const auto& type : {L"*", L"Directory"}) {
            auto path = registry.classes + L"\\" + type + L"\\shellex\\ContextMenuHandlers\\ASNO";
            if (registry_text(path) == clsid)
                registry_remove(path);
        }
        registry_remove(class_path);
        registry_remove(registry.settings);
    }
    // No Explorer restart, certificate installation, PowerShell or machine-wide registration.
    if (registry.classes == L"Software\\Classes")
        SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
}
Json menu_favorites(Journal& journal) {
    auto builtin = builtin_profile();
    return journal.preference(
        "explorer_favorites",
        Json::array({{{"id", builtin.at("id")}, {"revision", builtin.at("revision")}, {"builtin", true}}}));
}
Json menu_profile(Journal& journal, const Json& reference) {
    if (!reference.is_object() || reference.size() < 2 || reference.size() > 3 || !reference.contains("id") ||
        !reference.contains("revision"))
        throw Error("invalid_profile", "Referencia de menu invalida.");
    for (const auto& [key, value] : reference.items())
        if (key != "id" && key != "revision" && key != "builtin")
            throw Error("invalid_profile", "Campo desconhecido na referencia de menu.");
    return lookup_profile(journal, reference);
}
void set_menu_favorites(Journal& journal, const Json& favorites) {
    if (!favorites.is_array() || favorites.size() > 8)
        throw Error("invalid_favorites", "Escolha no maximo oito perfis para o menu.");
    Json checked = Json::array();
    for (const auto& item : favorites) {
        auto profile = menu_profile(journal, item);
        if (profile.at("id").get<std::string>().size() > 256)
            throw Error("invalid_favorites", "Identificador do perfil muito longo para o menu.");
        if (std::find(checked.begin(), checked.end(), item) == checked.end())
            checked.push_back(item);
    }
    journal.set_preference("explorer_favorites", checked);
}
void write_menu_cache(Journal& journal) {
    Json cache = {{"schema_version", 1}, {"profiles", Json::array()}};
    for (const auto& key : menu_favorites(journal)) {
        auto p = lookup_profile(journal, key);
        auto name = wide(p.at("name"));
        if (name.size() > 64) {
            name.resize(64);
            if (name.back() >= 0xD800 && name.back() <= 0xDBFF)
                name.pop_back();
        }
        cache["profiles"].push_back({{"id", p.at("id")},
                                     {"revision", p.at("revision")},
                                     {"name", utf8(name)},
                                     {"builtin", key.value("builtin", false)}});
    }
    auto payload = cache.dump();
    if (payload.size() > 16384)
        throw Error("invalid_favorites", "Cache do menu excedeu limite.");
    auto destination = journal.directory() / L"explorer-menu.json";
    auto temporary = journal.directory() / wide("menu-cache-" + uuid() + ".json");
    write_new(temporary, payload);
    auto parent = lock_path(journal.directory());
    if (fs::exists(destination)) {
        auto attributes = GetFileAttributesW(extended(destination).c_str());
        if (attributes & FILE_ATTRIBUTE_REPARSE_POINT)
            throw Error("unsafe_path", "Cache do menu nao pode ser um link.");
    }
    if (!MoveFileExW(extended(temporary).c_str(), extended(destination).c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        win_error("Atualizar cache privado do menu");
    journal.artifact(destination);
}
} // namespace asno
