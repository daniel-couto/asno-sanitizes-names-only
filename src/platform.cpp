#include "asno.hpp"
#include <aclapi.h>
#include <algorithm>
#include <array>
#include <bcrypt.h>
#include <chrono>
#include <fstream>
#include <iomanip>
#include <objbase.h>
#include <sddl.h>
#include <shlobj.h>
#include <sstream>

namespace asno {
Error::Error(std::string category, const std::string& message)
    : std::runtime_error(message), code(std::move(category)) {}
[[noreturn]] void win_error(const std::string& operation) {
    const DWORD code = GetLastError();
    throw Error("io_error", operation + " (Windows " + std::to_string(code) + ")");
}
std::wstring wide(const std::string& text) {
    if (text.empty())
        return {};
    int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()),
                                   nullptr, 0);
    if (!size)
        throw Error("invalid_unicode", "UTF-8 invalido; o nome nao foi substituido silenciosamente.");
    std::wstring result(size, L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()),
                        result.data(), size);
    return result;
}
std::string utf8(const std::wstring& text) {
    if (text.empty())
        return {};
    int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()),
                                   nullptr, 0, nullptr, nullptr);
    if (!size)
        throw Error("invalid_unicode", "Nome UTF-16 nao representavel no contrato UTF-8; item ignorado.");
    std::string result(size, '\0');
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()),
                        result.data(), size, nullptr, nullptr);
    return result;
}
std::string path_text(const fs::path& path) {
    return utf8(path.native());
}
fs::path native_path(const std::string& text) {
    return fs::path(wide(text));
}
fs::path absolute_path(const fs::path& path) {
    auto result = fs::absolute(path).lexically_normal();
    auto s = result.native();
    if (s.find(L'\0') != std::wstring::npos)
        throw Error("unsafe_path", "Caminho contem NUL; interpretacao ambigua bloqueada.");
    if (s.size() < 3 || s[1] != L':' || s[2] != L'\\' || s.rfind(L"\\\\", 0) == 0)
        throw Error("unsupported_path",
                    "A versao atual aceita apenas caminhos absolutos em unidades locais.");
    if (s.find(L':', 2) != std::wstring::npos)
        throw Error("unsafe_path", "Streams e caminhos de dispositivo nao sao aceitos.");
    while (result != result.root_path() && result.filename().empty())
        result = result.parent_path();
    return result;
}
std::wstring extended(const fs::path& path) {
    return L"\\\\?\\" + absolute_path(path).native();
}
std::string uuid() {
    GUID id{};
    if (FAILED(CoCreateGuid(&id)))
        throw Error("system_error", "Nao foi possivel gerar identificador.");
    wchar_t buffer[40]{};
    StringFromGUID2(id, buffer, 40);
    auto result = utf8(buffer);
    return result.substr(1, result.size() - 2);
}
std::string timestamp() {
    SYSTEMTIME now{};
    GetSystemTime(&now);
    char buffer[40];
    snprintf(buffer, sizeof(buffer), "%04u-%02u-%02uT%02u:%02u:%02u.%03uZ", now.wYear, now.wMonth, now.wDay,
             now.wHour, now.wMinute, now.wSecond, now.wMilliseconds);
    return buffer;
}
Handle::~Handle() {
    if (*this)
        CloseHandle(value);
}
Handle::Handle(Handle&& other) noexcept : value(other.value) {
    other.value = INVALID_HANDLE_VALUE;
}
Handle& Handle::operator=(Handle&& other) noexcept {
    if (this != &other) {
        if (*this)
            CloseHandle(value);
        value = other.value;
        other.value = INVALID_HANDLE_VALUE;
    }
    return *this;
}
namespace {
class Hash {
    BCRYPT_ALG_HANDLE algorithm_ = nullptr;
    BCRYPT_HASH_HANDLE hash_ = nullptr;

  public:
    Hash() {
        if (BCryptOpenAlgorithmProvider(&algorithm_, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0)
            throw Error("hash_error", "BCryptOpenAlgorithmProvider falhou.");
        if (BCryptCreateHash(algorithm_, &hash_, nullptr, 0, nullptr, 0, 0) < 0) {
            BCryptCloseAlgorithmProvider(algorithm_, 0);
            throw Error("hash_error", "BCryptCreateHash falhou.");
        }
    }
    ~Hash() {
        if (hash_)
            BCryptDestroyHash(hash_);
        if (algorithm_)
            BCryptCloseAlgorithmProvider(algorithm_, 0);
    }
    void add(const void* data, size_t size) {
        if (BCryptHashData(hash_, reinterpret_cast<PUCHAR>(const_cast<void*>(data)), static_cast<ULONG>(size),
                           0) < 0)
            throw Error("hash_error", "BCryptHashData falhou.");
    }
    std::string finish() {
        std::array<unsigned char, 32> bytes{};
        if (BCryptFinishHash(hash_, bytes.data(), bytes.size(), 0) < 0)
            throw Error("hash_error", "BCryptFinishHash falhou.");
        std::ostringstream result;
        for (auto byte : bytes)
            result << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(byte);
        return result.str();
    }
};
uint64_t time_value(FILETIME time) {
    return (uint64_t(time.dwHighDateTime) << 32) | time.dwLowDateTime;
}
void rewind(HANDLE handle) {
    LARGE_INTEGER zero{};
    if (!SetFilePointerEx(handle, zero, nullptr, FILE_BEGIN))
        win_error("SetFilePointerEx");
}
bool equal_component(const fs::path& a, const fs::path& b) {
    return CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE) == CSTR_EQUAL;
}
} // namespace
std::string sha256(const std::string& data) {
    Hash hash;
    hash.add(data.data(), data.size());
    return hash.finish();
}
Json Identity::json() const {
    return {
        {"key", key}, {"size", size}, {"modified", modified}, {"attributes", attributes}, {"links", links}};
}
Identity identify(HANDLE handle) {
    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(handle, &info))
        win_error("GetFileInformationByHandle");
    return {std::to_string(info.dwVolumeSerialNumber) + ":" + std::to_string(info.nFileIndexHigh) + ":" +
                std::to_string(info.nFileIndexLow),
            (uint64_t(info.nFileSizeHigh) << 32) | info.nFileSizeLow, time_value(info.ftLastWriteTime),
            info.dwFileAttributes, info.nNumberOfLinks};
}
bool below(const fs::path& path, const fs::path& root) {
    auto a = absolute_path(path), b = absolute_path(root);
    auto i = a.begin();
    for (const auto& part : b) {
        if (i == a.end() || !equal_component(*i, part))
            return false;
        ++i;
    }
    return true;
}
bool protected_path(const fs::path& path) {
    static const std::vector<std::wstring> names = {L".git",
                                                    L".agents",
                                                    L".codex",
                                                    L".aws",
                                                    L".asno-quarantine",
                                                    L"$recycle.bin",
                                                    L"system volume information"};
    for (const auto& component : absolute_path(path)) {
        for (const auto& name : names)
            if (CompareStringOrdinal(component.c_str(), -1, name.c_str(), -1, TRUE) == CSTR_EQUAL)
                return true;
    }
    wchar_t windows[MAX_PATH]{};
    GetWindowsDirectoryW(windows, MAX_PATH);
    if (below(path, fs::path(windows)))
        return true;
    for (auto variable : {L"ProgramFiles", L"ProgramFiles(x86)", L"ProgramData"}) {
        wchar_t buffer[32768]{};
        if (GetEnvironmentVariableW(variable, buffer, 32768) && below(path, fs::path(buffer)))
            return true;
    }
    return false;
}
void require_local_ntfs(const fs::path& path) {
    const auto root = absolute_path(path).root_path();
    if (GetDriveTypeW(root.c_str()) != DRIVE_FIXED)
        throw Error("unsupported_filesystem", "Alteracoes exigem unidade local fixa NTFS.");
    wchar_t name[64]{};
    if (!GetVolumeInformationW(root.c_str(), nullptr, 0, nullptr, nullptr, nullptr, name, 64))
        win_error("GetVolumeInformationW");
    if (std::wstring(name) != L"NTFS")
        throw Error("unsupported_filesystem", "Filesystem ainda nao validado para alteracoes: " + utf8(name));
}
LockedPath lock_path(const fs::path& input, bool mutation) {
    LockedPath result;
    result.path = absolute_path(input);
    auto current = result.path.root_path();
    auto open = [&](const fs::path& value, bool last) {
        DWORD access = FILE_READ_ATTRIBUTES | READ_CONTROL;
        if (last && mutation)
            access |= DELETE;
        DWORD attrs = GetFileAttributesW(extended(value).c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES)
            win_error("GetFileAttributesW");
        if (last && !(attrs & FILE_ATTRIBUTE_DIRECTORY))
            access |= GENERIC_READ;
        Handle handle(CreateFileW(
            extended(value).c_str(), access, last ? FILE_SHARE_READ : FILE_SHARE_READ | FILE_SHARE_WRITE,
            nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
        if (!handle)
            win_error("Abrir item protegido contra mudancas concorrentes");
        auto info = identify(handle.value);
        if (info.attributes &
            (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_OFFLINE | 0x00400000 | 0x00040000))
            throw Error("unsafe_path",
                        "Reparse point, placeholder ou arquivo offline ignorado: " + path_text(value));
        if (info.attributes & FILE_ATTRIBUTE_DIRECTORY) {
            struct CaseInfo {
                ULONG flags;
            } case_info{};
            if (GetFileInformationByHandleEx(handle.value, static_cast<FILE_INFO_BY_HANDLE_CLASS>(23),
                                             &case_info, sizeof(case_info)) &&
                (case_info.flags & 1))
                throw Error("unsupported_filesystem",
                            "Diretorio case-sensitive requer adaptador especifico.");
        }
        return handle;
    };
    if (result.path == current)
        result.item = open(current, true);
    else
        result.ancestors.push_back(open(current, false));
    for (const auto& component : result.path.relative_path()) {
        current /= component;
        const bool last = current == result.path;
        auto handle = open(current, last);
        if (last)
            result.item = std::move(handle);
        else
            result.ancestors.push_back(std::move(handle));
    }
    return result;
}
void rename_locked(LockedPath& source, const fs::path& target) {
    auto destination = absolute_path(target);
    require_local_ntfs(destination);
    auto parent = lock_path(destination.parent_path());
    auto source_id = identify(source.item.value);
    auto destination_id = identify(parent.item.value);
    if (source_id.key.substr(0, source_id.key.find(':')) !=
        destination_id.key.substr(0, destination_id.key.find(':')))
        throw Error("cross_volume", "A operacao deve permanecer no mesmo volume.");
    const auto name = destination.filename().native();
    if (name.empty() || name.find_first_of(L"\\/:\0") != std::wstring::npos || name == L"." || name == L"..")
        throw Error("unsafe_name", "Nome de destino invalido.");
    // All destination ancestors are pinned without FILE_SHARE_DELETE above. Resolve the
    // absolute destination through that immutable chain: some Win32 builds reject a
    // non-null RootDirectory in FileRenameInfo even for a valid directory handle.
    const auto target_name = extended(destination);
    const auto bytes = target_name.size() * sizeof(wchar_t);
    std::vector<unsigned char> buffer(sizeof(FILE_RENAME_INFO) + bytes, 0);
    auto info = reinterpret_cast<FILE_RENAME_INFO*>(buffer.data());
    info->ReplaceIfExists = FALSE;
    info->RootDirectory = nullptr;
    info->FileNameLength = static_cast<DWORD>(bytes);
    memcpy(info->FileName, target_name.data(), bytes);
    if (!SetFileInformationByHandle(source.item.value, FileRenameInfo, info,
                                    static_cast<DWORD>(buffer.size())))
        win_error("Renomear sem sobrescrever");
    if (identify(source.item.value).key != source_id.key)
        throw Error("identity_changed", "Identidade mudou durante renomeacao.");
    source.path = destination;
}
std::string hash_file(HANDLE handle, const std::function<void()>& poll) {
    rewind(handle);
    Hash hash;
    std::array<char, 1024 * 256> buffer;
    DWORD read = 0;
    for (;;) {
        if (poll)
            poll();
        if (!ReadFile(handle, buffer.data(), buffer.size(), &read, nullptr))
            win_error("Ler para hash");
        if (!read)
            break;
        hash.add(buffer.data(), read);
    }
    return hash.finish();
}
bool bytes_equal(HANDLE left, HANDLE right) {
    rewind(left);
    rewind(right);
    std::array<char, 65536> a{}, b{};
    DWORD an = 0, bn = 0;
    do {
        if (!ReadFile(left, a.data(), a.size(), &an, nullptr) ||
            !ReadFile(right, b.data(), b.size(), &bn, nullptr))
            win_error("Comparar bytes");
        if (an != bn || memcmp(a.data(), b.data(), an) != 0)
            return false;
    } while (an);
    return true;
}
bool duplicate_compatible(const fs::path& left, const fs::path& right, std::string& reason) {
    auto a = lock_path(left), b = lock_path(right);
    return duplicate_compatible_locked(a, b, reason);
}
bool duplicate_compatible_locked(LockedPath& a, LockedPath& b, std::string& reason) {
    const auto& left = a.path;
    const auto& right = b.path;
    for (const auto& path : {left, right}) {
        WIN32_FIND_STREAM_DATA data{};
        HANDLE search = FindFirstStreamW(extended(path).c_str(), FindStreamInfoStandard, &data, 0);
        if (search == INVALID_HANDLE_VALUE) {
            reason = "Nao foi possivel verificar streams alternativos.";
            return false;
        }
        bool alternate = std::wstring(data.cStreamName) != L"::$DATA";
        while (FindNextStreamW(search, &data))
            alternate |= std::wstring(data.cStreamName) != L"::$DATA";
        auto error = GetLastError();
        FindClose(search);
        if (alternate || error != ERROR_HANDLE_EOF) {
            reason = "ADS presente ou verificacao incompleta.";
            return false;
        }
    }
    auto ai = identify(a.item.value), bi = identify(b.item.value);
    if (ai.key == bi.key || ai.links > 1 || bi.links > 1) {
        reason = "Hard links preservados.";
        return false;
    }
    if ((ai.attributes | bi.attributes) & (FILE_ATTRIBUTE_ENCRYPTED | FILE_ATTRIBUTE_SYSTEM |
                                           FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN)) {
        reason = "Atributos protegidos ou EFS.";
        return false;
    }
    if ((ai.attributes & ~FILE_ATTRIBUTE_ARCHIVE) != (bi.attributes & ~FILE_ATTRIBUTE_ARCHIVE)) {
        reason = "Atributos diferentes.";
        return false;
    }
    std::vector<unsigned char> descriptors[2];
    HANDLE handles[] = {a.item.value, b.item.value};
    for (size_t i = 0; i < 2; ++i) {
        DWORD needed = 0;
        GetKernelObjectSecurity(
            handles[i], OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
            nullptr, 0, &needed);
        if (!needed) {
            reason = "Descritor de seguranca indisponivel.";
            return false;
        }
        descriptors[i].resize(needed);
        if (!GetKernelObjectSecurity(
                handles[i],
                OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
                reinterpret_cast<PSECURITY_DESCRIPTOR>(descriptors[i].data()), needed, &needed)) {
            reason = "ACL indisponivel.";
            return false;
        }
    }
    if (descriptors[0] != descriptors[1]) {
        reason = "ACL/proprietario diferentes.";
        return false;
    }
    if (ai.size != bi.size || !bytes_equal(a.item.value, b.item.value)) {
        reason = "Conteudo diferente.";
        return false;
    }
    reason = "Igualdade byte a byte; sem ADS e com seguranca compativel.";
    return true;
}
Json read_json(const fs::path& path) {
    auto locked = lock_path(path);
    auto info = identify(locked.item.value);
    if (info.size > 32 * 1024 * 1024)
        throw Error("limit_exceeded", "JSON excede 32 MiB.");
    std::string text(static_cast<size_t>(info.size), '\0');
    DWORD read = 0;
    if (!ReadFile(locked.item.value, text.data(), static_cast<DWORD>(text.size()), &read, nullptr) ||
        read != text.size())
        win_error("Ler JSON");
    if (text.rfind("\xEF\xBB\xBF", 0) == 0)
        text.erase(0, 3);
    try {
        return Json::parse(text, [](int depth, Json::parse_event_t, Json&) {
            if (depth > 64)
                throw Error("invalid_json", "JSON excede profundidade maxima de 64.");
            return true;
        });
    } catch (const std::exception& error) {
        throw Error("invalid_json", error.what());
    }
}
void write_new(const fs::path& path, const std::string& text) {
    auto parent = lock_path(absolute_path(path).parent_path());
    Handle file(CreateFileW(extended(path).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH, nullptr));
    if (!file)
        win_error("Criar arquivo sem sobrescrita");
    DWORD written = 0;
    if (!WriteFile(file.value, text.data(), static_cast<DWORD>(text.size()), &written, nullptr) ||
        written != text.size() || !FlushFileBuffers(file.value))
        win_error("Persistir arquivo");
}
void private_directory(const fs::path& input) {
    auto path = absolute_path(input);
    if (fs::exists(path)) {
        auto checked = lock_path(path);
        return;
    }
    if (!fs::exists(path.parent_path()))
        private_directory(path.parent_path());
    auto parent = lock_path(path.parent_path());
    Handle token;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token.value))
        win_error("OpenProcessToken");
    DWORD needed = 0;
    GetTokenInformation(token.value, TokenUser, nullptr, 0, &needed);
    std::vector<unsigned char> buffer(needed);
    if (!GetTokenInformation(token.value, TokenUser, buffer.data(), needed, &needed))
        win_error("GetTokenInformation");
    LPWSTR sid = nullptr;
    if (!ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(buffer.data())->User.Sid, &sid))
        win_error("ConvertSidToStringSidW");
    std::wstring sddl = L"D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;" + std::wstring(sid) + L")";
    LocalFree(sid);
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1, &descriptor,
                                                              nullptr))
        win_error("Criar ACL privada");
    SECURITY_ATTRIBUTES attributes{sizeof(SECURITY_ATTRIBUTES), descriptor, FALSE};
    auto ok = CreateDirectoryW(extended(path).c_str(), &attributes);
    auto error = GetLastError();
    LocalFree(descriptor);
    if (!ok && error != ERROR_ALREADY_EXISTS) {
        SetLastError(error);
        win_error("Criar pasta privada");
    }
    auto checked = lock_path(path);
}
fs::path default_state_directory() {
    PWSTR value = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &value)))
        throw Error("system_error", "LocalAppData indisponivel.");
    fs::path path(value);
    CoTaskMemFree(value);
    return path / L"ASNO";
}
void check_cancel(const Callbacks& callbacks) {
    if (callbacks.cancelled && callbacks.cancelled->load())
        throw Error("cancelled", "Operacao cancelada em ponto seguro.");
}
} // namespace asno
