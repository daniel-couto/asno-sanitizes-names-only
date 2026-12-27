#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <atomic>
#include <filesystem>
#include <nlohmann/json.hpp>
#include <sddl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <string>
#include <vector>

namespace {
// ASNO's identity, independent of PowerToys. Keep in sync with packaging manifests.
const CLSID class_id = {0x8d8b99b7, 0xe86f, 0x4c2d, {0x97, 0xe4, 0x91, 0x2f, 0xd7, 0x5d, 0x68, 0x06}};
HMODULE module = nullptr;
std::atomic<long> objects = 0;
constexpr wchar_t menu_caption[] = L"Asno - Sanitize Names Only";
using Json = nlohmann::ordered_json;
std::wstring wide(const std::string& value) {
    if (value.empty())
        return L"";
    int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), value.size(), nullptr, 0);
    if (!count)
        throw std::runtime_error("UTF-8 invalido");
    std::wstring result(count, L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), value.size(), result.data(), count);
    return result;
}
std::filesystem::path state_folder() {
    wchar_t configured[32768]{};
    DWORD bytes = sizeof(configured);
    auto status = RegGetValueW(HKEY_CURRENT_USER, L"Software\\ASNO\\Explorer", L"StateDirectory",
                               RRF_RT_REG_SZ, nullptr, configured, &bytes);
    if (status == ERROR_SUCCESS) {
        std::wstring value(configured);
        std::filesystem::path path(value);
        if (value.size() > 3 && value[1] == L':' && value[2] == L'\\' &&
            value.find(L'"') == std::wstring::npos && value.find(L':', 2) == std::wstring::npos &&
            GetDriveTypeW(path.root_path().c_str()) == DRIVE_FIXED)
            return path;
    }
    PWSTR local = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local)))
        throw std::runtime_error("LocalAppData indisponivel");
    std::filesystem::path result(local);
    CoTaskMemFree(local);
    return result / L"ASNO";
}
Json cached_profiles() {
    try {
        auto path = state_folder() / L"explorer-menu.json";
        HANDLE file =
            CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                        nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (file == INVALID_HANDLE_VALUE)
            return Json::array();
        BY_HANDLE_FILE_INFORMATION info{};
        bool valid = GetFileInformationByHandle(file, &info) &&
                     !(info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && info.nFileSizeHigh == 0 &&
                     info.nFileSizeLow <= 16384;
        std::string data(valid ? info.nFileSizeLow : 0, '\0');
        DWORD count = 0;
        valid = valid && ReadFile(file, data.data(), data.size(), &count, nullptr) && count == data.size();
        CloseHandle(file);
        if (!valid)
            return Json::array();
        auto document = Json::parse(data, [](int depth, Json::parse_event_t, Json&) {
            if (depth > 8)
                throw std::runtime_error("Cache excessivo");
            return true;
        });
        if (!document.is_object() || document.value("schema_version", 0) != 1 ||
            !document.contains("profiles") || !document["profiles"].is_array() ||
            document["profiles"].size() > 8)
            return Json::array();
        Json result = Json::array();
        for (const auto& item : document["profiles"]) {
            if (!item.is_object() || !item.contains("id") || !item["id"].is_string() ||
                item["id"].get<std::string>().size() > 256 || !item.contains("revision") ||
                !item["revision"].is_number_integer() || item["revision"].get<int>() < 1 ||
                !item.contains("name") || !item["name"].is_string() ||
                item["name"].get<std::string>().size() > 512)
                continue;
            if (item.contains("builtin") && !item["builtin"].is_boolean())
                continue;
            result.push_back(item);
        }
        return result;
    } catch (...) {
        return Json::array();
    }
}
bool portuguese_ui() {
    // Read presentation preference only; never read profiles or selected files here.
    try {
        const auto path = state_folder() / L"language.txt";
        HANDLE file = CreateFileW(path.c_str(), GENERIC_READ,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
            OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (file != INVALID_HANDLE_VALUE) {
            BY_HANDLE_FILE_INFORMATION info{};
            char data[33]{}; DWORD count = 0;
            bool valid = GetFileInformationByHandle(file, &info) &&
                !(info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
                info.nFileSizeHigh == 0 && info.nFileSizeLow <= 32 &&
                ReadFile(file, data, 32, &count, nullptr);
            CloseHandle(file);
            if (valid) {
                std::string choice(data, count);
                if (choice == "pt-BR") return true;
                if (choice == "en") return false;
            }
        }
    } catch (...) { }
    return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_PORTUGUESE;
}
std::wstring menu_title(const Json& profile) {
    if (profile.empty())
        return portuguese_ui() ? L"Escolher perfil…" : L"Choose profile…";
    auto name = wide(profile.at("name"));
    if (!portuguese_ui() && profile.value("builtin", false)) {
        const auto id = profile.at("id").get<std::string>();
        if (id == "portugues-legivel") name = L"Readable Portuguese";
        else if (id == "conservar-nomes") name = L"Keep names";
        else if (id == "ascii-hifen") name = L"ASCII with hyphens";
        else if (id == "underscore-tecnico") name = L"Technical underscore";
        else if (id == "investigar-duplicatas") name = L"Investigate duplicates";
    }
    if (name.size() > 64)
        name.resize(64);
    if (!name.empty() && name.back() >= 0xD800 && name.back() <= 0xDBFF)
        name.pop_back();
    std::wstring safe;
    for (auto ch : name) {
        if (ch == L'&')
            safe += L"&&";
        else if (ch < 32 || (ch >= 0x202A && ch <= 0x202E) || (ch >= 0x2066 && ch <= 0x2069))
            safe += L'?';
        else
            safe += ch;
    }
    return (portuguese_ui() ? L"Visualizar — " : L"Preview — ") + safe + L" (r" + std::to_wstring(profile.at("revision").get<int>()) + L")";
}
std::string utf8(const std::wstring& text) {
    int count = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), text.size(), nullptr, 0,
                                    nullptr, nullptr);
    if (!count)
        throw std::runtime_error("UTF-16 invalido");
    std::string result(count, '\0');
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), text.size(), result.data(), count,
                        nullptr, nullptr);
    return result;
}
std::wstring quote_argument(const std::wstring& value) {
    std::wstring result = L"\"";
    size_t slashes = 0;
    for (wchar_t ch : value) {
        if (ch == L'\\') {
            ++slashes;
            continue;
        }
        result.append(slashes * (ch == L'"' ? 2 : 1), L'\\');
        slashes = 0;
        if (ch == L'"')
            result += L'\\';
        result += ch;
    }
    result.append(slashes * 2, L'\\');
    return result + L'"';
}
HRESULT launch(const std::vector<std::wstring>& paths, const Json& profile = Json::object()) {
    try {
        if (paths.empty() || paths.size() > 10000)
            return E_INVALIDARG;
        const auto state = state_folder();
        auto directory = state;
        // Directory inherits LocalAppData's per-user ACL. The application hardens its state
        // directory separately. No files are overwritten and the file is never executable.
        if (!CreateDirectoryW(directory.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS)
            return HRESULT_FROM_WIN32(GetLastError());
        if (GetFileAttributesW(directory.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT)
            return E_ACCESSDENIED;
        directory /= L"requests";
        if (!CreateDirectoryW(directory.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS)
            return HRESULT_FROM_WIN32(GetLastError());
        if (GetFileAttributesW(directory.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT)
            return E_ACCESSDENIED;
        GUID id{};
        if (FAILED(CoCreateGuid(&id)))
            return E_FAIL;
        wchar_t guid[40]{};
        StringFromGUID2(id, guid, 40);
        auto request = directory / (std::wstring(guid) + L".json");
        nlohmann::ordered_json json = {{"paths", nlohmann::ordered_json::array()}};
        for (const auto& path : paths)
            json["paths"].push_back(utf8(path));
        if (!profile.empty())
            json["profile"] = {{"id", profile.at("id")},
                               {"revision", profile.at("revision")},
                               {"builtin", profile.value("builtin", false)}};
        auto payload = json.dump();
        if (payload.size() > 16 * 1024 * 1024)
            return E_INVALIDARG;
        HANDLE file = CreateFileW(request.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                  FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE)
            return HRESULT_FROM_WIN32(GetLastError());
        DWORD written = 0;
        BOOL saved = WriteFile(file, payload.data(), payload.size(), &written, nullptr) &&
                     written == payload.size() && FlushFileBuffers(file);
        CloseHandle(file);
        if (!saved)
            return E_FAIL;
        wchar_t dll_path[32768]{};
        DWORD count = GetModuleFileNameW(module, dll_path, 32768);
        if (!count || count >= 32768)
            return E_FAIL;
        auto executable = std::filesystem::path(dll_path).parent_path() / L"ASNO.Desktop.exe";
        std::wstring command = quote_argument(executable.native()) + L" --selection-file " +
                               quote_argument(request.native()) + L" --state " +
                               quote_argument(state.native());
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION process{};
        if (!CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr,
                            executable.parent_path().c_str(), &startup, &process))
            return HRESULT_FROM_WIN32(GetLastError());
        CloseHandle(process.hProcess);
        CloseHandle(process.hThread);
        return S_OK;
    } catch (...) {
        return E_FAIL;
    }
}
class Command final : public IExplorerCommand, public IShellExtInit, public IContextMenu {
    std::atomic<ULONG> references_{1};
    std::vector<std::wstring> paths_;
    Json profile_;
    bool child_ = false;
    std::vector<Json> classic_actions_;
    HBITMAP menu_bitmap_ = nullptr;

    HBITMAP menu_bitmap() {
        if (menu_bitmap_)
            return menu_bitmap_;
        const UINT dpi = GetDpiForSystem();
        auto icon = static_cast<HICON>(LoadImageW(module, MAKEINTRESOURCEW(101), IMAGE_ICON,
                                                GetSystemMetricsForDpi(SM_CXSMICON, dpi),
                                                GetSystemMetricsForDpi(SM_CYSMICON, dpi), 0));
        if (!icon)
            return nullptr;
        ICONINFO info{};
        if (GetIconInfo(icon, &info)) {
            menu_bitmap_ = info.hbmColor;
            if (info.hbmMask)
                DeleteObject(info.hbmMask);
        }
        DestroyIcon(icon);
        return menu_bitmap_;
    }

  public:
    explicit Command(Json profile = Json::object(), bool child = false)
        : profile_(std::move(profile)), child_(child) {
        ++objects;
    }
    ~Command() {
        if (menu_bitmap_)
            DeleteObject(menu_bitmap_);
        --objects;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** result) override {
        if (!result)
            return E_POINTER;
        *result = nullptr;
        if (iid == IID_IUnknown || iid == IID_IExplorerCommand)
            *result = static_cast<IExplorerCommand*>(this);
        else if (iid == IID_IShellExtInit)
            *result = static_cast<IShellExtInit*>(this);
        else if (iid == IID_IContextMenu)
            *result = static_cast<IContextMenu*>(this);
        else
            return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override {
        return ++references_;
    }
    ULONG STDMETHODCALLTYPE Release() override {
        auto count = --references_;
        if (!count)
            delete this;
        return count;
    }
    HRESULT STDMETHODCALLTYPE GetTitle(IShellItemArray*, LPWSTR* title) override {
        try {
            return SHStrDupW(child_ ? menu_title(profile_).c_str() : menu_caption, title);
        } catch (...) {
            return E_FAIL;
        }
    }
    HRESULT STDMETHODCALLTYPE GetIcon(IShellItemArray*, LPWSTR* icon) override {
        if (!icon)
            return E_POINTER;
        *icon = nullptr;
        try {
            wchar_t path[32768]{};
            DWORD count = GetModuleFileNameW(module, path, 32768);
            if (!count || count >= 32768)
                return E_FAIL;
            auto resource = std::wstring(path, count) + L",-101";
            return SHStrDupW(resource.c_str(), icon);
        } catch (...) {
            return E_FAIL;
        }
    }
    HRESULT STDMETHODCALLTYPE GetToolTip(IShellItemArray*, LPWSTR* text) override {
        return SHStrDupW(portuguese_ui() ? L"Escolher perfil e revisar alterações antes de aplicar" : L"Choose a profile and review changes before applying", text);
    }
    HRESULT STDMETHODCALLTYPE GetCanonicalName(GUID* value) override {
        if (!value)
            return E_POINTER;
        *value = class_id;
        if (child_) {
            uint64_t hash = 1469598103934665603ULL;
            auto key = profile_.value("id", std::string("choose")) + "@" +
                       std::to_string(profile_.value("revision", 0));
            for (unsigned char ch : key) {
                hash ^= ch;
                hash *= 1099511628211ULL;
            }
            value->Data1 ^= static_cast<DWORD>(hash);
            value->Data2 ^= static_cast<WORD>(hash >> 32);
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetState(IShellItemArray* selection, BOOL, EXPCMDSTATE* state) override {
        if (!state)
            return E_POINTER;
        DWORD count = 0;
        if (selection)
            selection->GetCount(&count);
        *state = count > 0 && count <= 10000 ? ECS_ENABLED : ECS_HIDDEN;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Invoke(IShellItemArray* selection, IBindCtx*) override {
        try {
            if (!selection)
                return E_INVALIDARG;
            DWORD count = 0;
            selection->GetCount(&count);
            if (!count || count > 10000)
                return E_INVALIDARG;
            std::vector<std::wstring> paths;
            for (DWORD index = 0; index < count; ++index) {
                IShellItem* item = nullptr;
                if (FAILED(selection->GetItemAt(index, &item)))
                    return E_FAIL;
                PWSTR path = nullptr;
                auto result = item->GetDisplayName(SIGDN_FILESYSPATH, &path);
                item->Release();
                if (FAILED(result))
                    return result;
                paths.emplace_back(path);
                CoTaskMemFree(path);
            }
            return launch(paths, profile_);
        } catch (...) {
            return E_FAIL;
        }
    }
    HRESULT STDMETHODCALLTYPE GetFlags(EXPCMDFLAGS* flags) override {
        if (!flags)
            return E_POINTER;
        *flags = child_ ? ECF_DEFAULT : ECF_HASSUBCOMMANDS;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE EnumSubCommands(IEnumExplorerCommand** commands) override;
    HRESULT STDMETHODCALLTYPE Initialize(PCIDLIST_ABSOLUTE, IDataObject* data, HKEY) override {
        try {
            paths_.clear();
            if (!data)
                return E_INVALIDARG;
            FORMATETC format{CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
            STGMEDIUM medium{};
            if (FAILED(data->GetData(&format, &medium)))
                return E_FAIL;
            auto drop = static_cast<HDROP>(medium.hGlobal);
            auto count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
            if (count > 10000) {
                ReleaseStgMedium(&medium);
                return E_INVALIDARG;
            }
            size_t total = 0;
            for (UINT index = 0; index < count; ++index) {
                auto size = DragQueryFileW(drop, index, nullptr, 0);
                total += size;
                if (total > 4 * 1024 * 1024) {
                    ReleaseStgMedium(&medium);
                    return E_INVALIDARG;
                }
                std::wstring path(size + 1, L'\0');
                DragQueryFileW(drop, index, path.data(), size + 1);
                path.resize(size);
                paths_.push_back(path);
            }
            ReleaseStgMedium(&medium);
            return S_OK;
        } catch (...) {
            return E_FAIL;
        }
    }
    HRESULT STDMETHODCALLTYPE QueryContextMenu(HMENU menu, UINT position, UINT first, UINT last,
                                               UINT flags) override {
        if ((flags & CMF_DEFAULTONLY) || paths_.empty())
            return MAKE_HRESULT(SEVERITY_SUCCESS, 0, 0);
        HMENU popup = nullptr;
        bool inserted = false;
        try {
            if (last < first)
                return E_INVALIDARG;
            popup = CreatePopupMenu();
            if (!popup)
                return E_OUTOFMEMORY;
            classic_actions_.clear();
            classic_actions_.push_back(Json::object());
            if (!AppendMenuW(popup, MF_STRING, first, portuguese_ui() ? L"Escolher perfil…" : L"Choose profile…")) {
                DestroyMenu(popup);
                return E_FAIL;
            }
            for (const auto& profile : cached_profiles()) {
                if (classic_actions_.size() > static_cast<size_t>(last - first))
                    break;
                auto title = menu_title(profile);
                if (!AppendMenuW(popup, MF_STRING, first + classic_actions_.size(), title.c_str()))
                    throw std::runtime_error("Menu indisponivel");
                classic_actions_.push_back(profile);
            }
            MENUITEMINFOW entry{};
            entry.cbSize = sizeof(entry);
            entry.fMask = MIIM_STRING | MIIM_SUBMENU | MIIM_BITMAP;
            entry.dwTypeData = const_cast<wchar_t*>(menu_caption);
            entry.hSubMenu = popup;
            entry.hbmpItem = menu_bitmap();
            if (!InsertMenuItemW(menu, position, TRUE, &entry))
                throw std::runtime_error("Menu indisponivel");
            inserted = true;
            return MAKE_HRESULT(SEVERITY_SUCCESS, 0, static_cast<USHORT>(classic_actions_.size()));
        } catch (...) {
            if (popup && !inserted)
                DestroyMenu(popup);
            return E_FAIL;
        }
    }
    HRESULT STDMETHODCALLTYPE InvokeCommand(CMINVOKECOMMANDINFO* info) override {
        if (!info || HIWORD(info->lpVerb) || LOWORD(info->lpVerb) >= classic_actions_.size())
            return E_INVALIDARG;
        return launch(paths_, classic_actions_[LOWORD(info->lpVerb)]);
    }
    HRESULT STDMETHODCALLTYPE GetCommandString(UINT_PTR, UINT, UINT*, LPSTR, UINT) override {
        return E_NOTIMPL;
    }
};
class Enumerator final : public IEnumExplorerCommand {
    std::atomic<ULONG> references_{1};
    std::vector<Json> choices_;
    size_t position_ = 0;

  public:
    explicit Enumerator(std::vector<Json> choices, size_t position = 0)
        : choices_(std::move(choices)), position_(position) {
        ++objects;
    }
    ~Enumerator() {
        --objects;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** result) override {
        if (!result)
            return E_POINTER;
        *result = nullptr;
        if (iid != IID_IUnknown && iid != IID_IEnumExplorerCommand)
            return E_NOINTERFACE;
        *result = this;
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override {
        return ++references_;
    }
    ULONG STDMETHODCALLTYPE Release() override {
        auto value = --references_;
        if (!value)
            delete this;
        return value;
    }
    HRESULT STDMETHODCALLTYPE Next(ULONG count, IExplorerCommand** values, ULONG* fetched) override {
        if (!values || (!fetched && count != 1))
            return E_POINTER;
        ULONG number = 0;
        try {
            while (number < count && position_ < choices_.size()) {
                values[number] = new Command(choices_[position_], true);
                ++number;
                ++position_;
            }
            if (fetched)
                *fetched = number;
            return number == count ? S_OK : S_FALSE;
        } catch (...) {
            for (ULONG i = 0; i < number; ++i)
                values[i]->Release();
            if (fetched)
                *fetched = 0;
            return E_OUTOFMEMORY;
        }
    }
    HRESULT STDMETHODCALLTYPE Skip(ULONG count) override {
        auto amount = std::min<size_t>(count, choices_.size() - position_);
        position_ += amount;
        return amount == count ? S_OK : S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE Reset() override {
        position_ = 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Clone(IEnumExplorerCommand** result) override {
        if (!result)
            return E_POINTER;
        *result = nullptr;
        try {
            *result = new Enumerator(choices_, position_);
            return S_OK;
        } catch (...) {
            return E_OUTOFMEMORY;
        }
    }
};
HRESULT Command::EnumSubCommands(IEnumExplorerCommand** commands) {
    if (!commands)
        return E_POINTER;
    *commands = nullptr;
    if (child_)
        return E_NOTIMPL;
    try {
        std::vector<Json> choices = {Json::object()};
        for (const auto& profile : cached_profiles())
            choices.push_back(profile);
        *commands = new Enumerator(std::move(choices));
        return S_OK;
    } catch (...) {
        return E_OUTOFMEMORY;
    }
}
class Factory final : public IClassFactory {
    std::atomic<ULONG> references_{1};

  public:
    Factory() {
        ++objects;
    }
    ~Factory() {
        --objects;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** result) override {
        if (!result)
            return E_POINTER;
        *result = nullptr;
        if (iid != IID_IUnknown && iid != IID_IClassFactory)
            return E_NOINTERFACE;
        *result = this;
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override {
        return ++references_;
    }
    ULONG STDMETHODCALLTYPE Release() override {
        auto count = --references_;
        if (!count)
            delete this;
        return count;
    }
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer, REFIID iid, void** result) override {
        if (outer)
            return CLASS_E_NOAGGREGATION;
        try {
            auto* command = new Command;
            auto status = command->QueryInterface(iid, result);
            command->Release();
            return status;
        } catch (...) {
            return E_OUTOFMEMORY;
        }
    }
    HRESULT STDMETHODCALLTYPE LockServer(BOOL locked) override {
        if (locked)
            ++objects;
        else
            --objects;
        return S_OK;
    }
};
} // namespace
extern "C" HRESULT WINAPI DllGetClassObject(REFCLSID clsid, REFIID iid, void** result) {
    if (clsid != class_id)
        return CLASS_E_CLASSNOTAVAILABLE;
    auto* factory = new (std::nothrow) Factory;
    if (!factory)
        return E_OUTOFMEMORY;
    auto status = factory->QueryInterface(iid, result);
    factory->Release();
    return status;
}
extern "C" HRESULT WINAPI DllCanUnloadNow() {
    return objects == 0 ? S_OK : S_FALSE;
}
BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        module = instance;
        DisableThreadLibraryCalls(instance);
    }
    return TRUE;
}
