#pragma once
#include "version.hpp"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <atomic>
#include <filesystem>
#include <functional>
#include <memory>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string>
#include <vector>
#include <windows.h>

namespace asno {
using Json = nlohmann::ordered_json;
namespace fs = std::filesystem;

struct Error : std::runtime_error {
    std::string code;
    Error(std::string code, const std::string& message);
};
[[noreturn]] void win_error(const std::string& operation);
std::wstring wide(const std::string& text);
std::string utf8(const std::wstring& text);
std::string path_text(const fs::path& path);
fs::path native_path(const std::string& text);
fs::path absolute_path(const fs::path& path);
std::wstring extended(const fs::path& path);
std::string uuid();
std::string timestamp();
std::string sha256(const std::string& data);
Json read_json(const fs::path& path);
void write_new(const fs::path& path, const std::string& text);
void private_directory(const fs::path& path);
fs::path default_state_directory();

struct Handle {
    HANDLE value = INVALID_HANDLE_VALUE;
    Handle() = default;
    explicit Handle(HANDLE value) : value(value) {}
    ~Handle();
    Handle(Handle&& other) noexcept;
    Handle& operator=(Handle&& other) noexcept;
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    explicit operator bool() const {
        return value != INVALID_HANDLE_VALUE && value != nullptr;
    }
};

struct Identity {
    std::string key;
    uint64_t size = 0;
    uint64_t modified = 0;
    DWORD attributes = 0;
    DWORD links = 0;
    Json json() const;
};
Identity identify(HANDLE handle);
struct LockedPath {
    fs::path path;
    std::vector<Handle> ancestors;
    Handle item;
};
LockedPath lock_path(const fs::path& path, bool mutation = false);
void require_local_ntfs(const fs::path& path);
bool protected_path(const fs::path& path);
bool below(const fs::path& path, const fs::path& root);
void rename_locked(LockedPath& source, const fs::path& destination);
std::string hash_file(HANDLE handle, const std::function<void()>& poll = {});
bool bytes_equal(HANDLE left, HANDLE right);
bool duplicate_compatible(const fs::path& left, const fs::path& right, std::string& reason);
bool duplicate_compatible_locked(LockedPath& left, LockedPath& right, std::string& reason);

struct RuleTrace {
    std::string rule;
    std::string before;
    std::string after;
};
struct NameResult {
    std::string name;
    std::vector<RuleTrace> trace;
    std::vector<std::string> warnings;
};
Json builtin_profile();
Json builtin_profiles();
Json profile_diagnostics(const Json& profile);
Json resolved_rules(const Json& profile);
Json normalization_options(const Json& profile);
Json with_normalization_options(const Json& profile, const Json& options);
void validate_regex_rule(const Json& params);
std::string replace_regex(const std::string& input, const Json& params);
std::wstring grapheme_prefix(const std::wstring& value, size_t maximum_units);
std::string fit_component(const std::string& base, const std::string& extension,
                          const std::string& distinguishing_suffix = "", size_t maximum_units = 255);
int rule_order_rank(const std::string& id);
std::string rule_label(const Json& rule);
void validate_profile(const Json& profile);
NameResult normalize(const std::string& name, bool directory, const Json& profile);
double name_similarity(const std::string& left, const std::string& right);
bool different_numeric_tokens(const std::string& left, const std::string& right);
std::string unicode_version();
std::string comparison_text(const std::string& text, bool case_sensitive);

struct Callbacks {
    std::function<void(const Json&)> progress;
    std::atomic_bool* cancelled = nullptr;
    // An injected observer is used by the recovery integration harness, not by profiles or IPC.
    std::function<void()> after_mutation;
};
void analyze_content_similarity(Json& plan, const Callbacks& callbacks);

class Journal {
  public:
    explicit Journal(fs::path directory);
    ~Journal();
    Journal(const Journal&) = delete;
    Journal& operator=(const Journal&) = delete;
    fs::path directory() const;
    void store_plan(const Json& plan);
    Json trusted_plan(const std::string& id, const std::string& digest);
    Json registered_plan(const std::string& id);
    std::string plan_state(const std::string& id);
    void state(const std::string& id, const std::string& state);
    void event(const std::string& id, const Json& event);
    int64_t intention(const std::string& id, const fs::path& from, const fs::path& to,
                      const Identity& identity, const std::string& kind);
    void step_state(int64_t sequence, const std::string& state);
    Json steps(const std::string& id);
    Json history();
    Json events(const std::string& id);
    void artifact(const fs::path& path);
    bool is_artifact(const std::string& identity);
    void save_profile(const Json& profile);
    Json profiles();
    bool unresolved(const std::string& excluding = "");
    Json preference(const std::string& key, const Json& fallback = nullptr);
    void set_preference(const std::string& key, const Json& value);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

Json make_plan(const std::vector<fs::path>& selection, const Json& profile, Journal& journal,
               Callbacks callbacks = {}, const std::vector<fs::path>& disabled_entries = {},
               bool review_analysis = false, const std::vector<fs::path>& review_entries = {});
Json build_review_groups(Json& entries, const Json& profile, const Callbacks& callbacks);
Json apply_plan(const Json& supplied_plan, const std::string& approval, Journal& journal,
                Callbacks callbacks = {});
Json recover(const std::string& id, bool apply, Journal& journal, Callbacks callbacks = {});
std::string report_text(const std::string& id, Journal& journal);
void check_cancel(const Callbacks& callbacks);
} // namespace asno
