#include "asno.hpp"
#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <sstream>

namespace asno {
namespace {
struct CaseLess {
    bool operator()(const std::wstring& a, const std::wstring& b) const {
        return CompareStringOrdinal(a.data(), a.size(), b.data(), b.size(), TRUE) == CSTR_LESS_THAN;
    }
};
std::wstring comparison_key(const fs::path& path) {
    return absolute_path(path).native();
}
size_t depth(const fs::path& path) {
    return std::distance(path.begin(), path.end());
}
std::string fold(const std::string& value, bool sensitive = false) {
    return comparison_text(value, sensitive);
}
bool contains_any(const std::string& value, const Json& patterns, bool sensitive) {
    const auto text = fold(value, sensitive);
    for (const auto& pattern : patterns)
        if (text.find(fold(pattern.get<std::string>(), sensitive)) != std::string::npos)
            return true;
    return false;
}
bool is_protected(const fs::path& path, const Json& cleanup) {
    if (contains_any(path_text(path.filename()), cleanup.value("protected_substrings", Json::array()),
                     cleanup.value("case_sensitive", false)))
        return true;
    for (const auto& pattern : cleanup.value("protected_paths", Json::array()))
        if (below(path, native_path(pattern.get<std::string>())))
            return true;
    return false;
}
bool discard_rule(const fs::path& path, const Json& cleanup) {
    if (!cleanup.value("enabled", false))
        return false;
    if (contains_any(path_text(path.filename()), cleanup.value("unwanted_substrings", Json::array()),
                     cleanup.value("case_sensitive", false)))
        return true;
    auto extension = fold(path_text(path.extension()), cleanup.value("case_sensitive", false));
    for (const auto& pattern : cleanup.value("unwanted_extensions", Json::array()))
        if (extension == fold(pattern.get<std::string>(), cleanup.value("case_sensitive", false)))
            return true;
    return false;
}
void emit(const Callbacks& callbacks, const Json& event) {
    if (callbacks.progress)
        callbacks.progress(event);
}
std::string digest_plan(const Json& plan) {
    auto content = plan;
    content.erase("digest");
    return sha256(content.dump());
}
bool exists_as(const fs::path& path, const std::string& identity) {
    try {
        auto item = lock_path(path);
        return identify(item.item.value).key == identity;
    } catch (const Error&) {
        return false;
    }
}
std::string suffix_name(const std::string& name, bool directory, const std::string& hash, size_t length,
                        size_t tie = 0, const std::string& extra = "", bool truncate = false) {
    auto path = native_path(name);
    std::string extension = directory ? "" : path_text(path.extension());
    auto base = directory ? name : path_text(path.stem());
    auto suffix = "-h-" + hash.substr(0, length) + (tie ? "-" + std::to_string(tie) : "");
    auto result = base + suffix + extra + extension;
    if (wide(result).size() > 255) {
        if (!truncate)
            throw Error("name_too_long", "Sufixo nao cabe no componente; requer revisao.");
        return fit_component(base, extension, suffix + extra);
    }
    return result;
}
class ExecutionLock {
    Handle handle_;

  public:
    ExecutionLock() {
        handle_ = Handle(CreateMutexW(nullptr, FALSE, L"Local\\ASNO.Mutations.v1"));
        if (!handle_)
            win_error("CreateMutex");
        auto result = WaitForSingleObject(handle_.value, 0);
        if (result != WAIT_OBJECT_0 && result != WAIT_ABANDONED)
            throw Error("busy", "Outra execucao ASNO esta ativa nesta sessao.");
    }
    ~ExecutionLock() {
        if (handle_)
            ReleaseMutex(handle_.value);
    }
};
void verify_identity(const Json& expected, const Identity& actual, bool directory) {
    if (expected.at("key") != actual.key)
        throw Error("stale_plan", "Identidade do item mudou desde a previa.");
    if (!directory && (expected.at("size") != actual.size || expected.at("modified") != actual.modified))
        throw Error("stale_plan", "Conteudo/metadados do arquivo mudaram desde a previa.");
    if (expected.at("attributes") != actual.attributes)
        throw Error("stale_plan", "Atributos mudaram desde a previa.");
}
void execute_step(const Json& step, const std::string& id, Journal& journal, const Callbacks& callbacks) {
    check_cancel(callbacks);
    auto source = native_path(step.at("source")), destination = native_path(step.at("destination"));
    auto locked = lock_path(source, true);
    auto identity = identify(locked.item.value);
    verify_identity(step.at("identity"), identity, (identity.attributes & FILE_ATTRIBUTE_DIRECTORY) != 0);
    if (step.contains("keeper")) {
        auto keeper = lock_path(native_path(step.at("keeper")));
        std::string reason;
        if (identify(keeper.item.value).key != step.at("keeper_identity").get<std::string>() ||
            !duplicate_compatible_locked(locked, keeper, reason))
            throw Error("stale_plan", "Sobrevivente ou metadados mudaram; descarte suspenso: " + reason);
        // Keep the survivor pinned throughout the mutation, including after revalidation.
        auto sequence = journal.intention(id, source, destination, identity, step.at("kind"));
        rename_locked(locked, destination);
        if (callbacks.after_mutation)
            callbacks.after_mutation();
        journal.step_state(sequence, "done");
    } else {
        auto sequence = journal.intention(id, source, destination, identity, step.at("kind"));
        rename_locked(locked, destination);
        if (callbacks.after_mutation)
            callbacks.after_mutation();
        journal.step_state(sequence, "done");
    }
    Json event = {
        {"type", "mutation"},      {"source", path_text(source)}, {"destination", path_text(destination)},
        {"kind", step.at("kind")}, {"identity", identity.key},    {"status", "done"}};
    journal.event(id, event);
    emit(callbacks, event);
}
} // namespace
Json make_plan(const std::vector<fs::path>& selection, const Json& profile, Journal& journal,
               Callbacks callbacks, const std::vector<fs::path>& disabled_entries, bool review_analysis,
               const std::vector<fs::path>& review_entries) {
    validate_profile(profile);
    if (journal.unresolved())
        throw Error(
            "recovery_required",
            "Ha operacao interrompida neste diario. Reconcilie-a no historico antes de gerar outro plano.");
    if (selection.empty())
        throw Error("empty_selection", "Selecione pelo menos um arquivo ou pasta.");
    Json plan = {{"schema_version", 1},
                 {"id", uuid()},
                 {"created", timestamp()},
                 {"engine_version", version},
                 {"icu_version", unicode_version()},
                 {"profile", profile},
                 {"roots", Json::array()},
                 {"entries", Json::array()},
                 {"steps", Json::array()},
                 {"duplicates", Json::array()},
                 {"similarities", Json::array()},
                 {"warnings", Json::array()},
                 {"report_locations", Json::array()}};
    const auto scope = profile.at("scope"), cleanup = profile.at("cleanup");
    std::set<std::wstring, CaseLess> disabled;
    plan["disabled_entries"] = Json::array();
    for (const auto& item : disabled_entries) {
        disabled.insert(comparison_key(item));
        plan["disabled_entries"].push_back(path_text(absolute_path(item)));
    }
    std::set<std::wstring, CaseLess> discovered;
    std::map<std::wstring, Json, CaseLess> entries;
    std::vector<fs::path> roots;
    std::map<std::wstring, bool, CaseLess> root_directories;
    for (const auto& selected : selection) {
        auto root = absolute_path(selected);
        if (root == root.root_path() || protected_path(root) || below(root, journal.directory()))
            throw Error("unsafe_scope", "Raiz protegida ou estado do ASNO nao pode ser selecionado.");
        require_local_ntfs(root);
        auto locked = lock_path(root);
        auto identity = identify(locked.item.value);
        if (std::find(roots.begin(), roots.end(), root) != roots.end())
            continue;
        roots.push_back(root);
        root_directories[comparison_key(root)] = bool(identity.attributes & FILE_ATTRIBUTE_DIRECTORY);
        plan["roots"].push_back({{"path", path_text(root)},
                                 {"identity", identity.json()},
                                 {"directory", bool(identity.attributes & FILE_ATTRIBUTE_DIRECTORY)}});
    }
    std::function<void(const fs::path&, bool, bool, size_t, const fs::path&)> visit;
    visit = [&](const fs::path& path, bool, bool include, size_t level, const fs::path& root) {
        check_cancel(callbacks);
        if (entries.size() >= 10000)
            throw Error("limit_exceeded",
                        "Este build limita o inventario a 10 mil entradas; selecione escopo menor.");
        const auto key = comparison_key(path);
        bool first = discovered.insert(key).second;
        try {
            if (protected_path(path) || below(path, journal.directory())) {
                if (first)
                    plan["warnings"].push_back(
                        {{"path", path_text(path)}, {"reason", "Area protegida ignorada."}});
                return;
            }
            auto locked = lock_path(path);
            auto identity = identify(locked.item.value);
            bool directory = (identity.attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            if (journal.is_artifact(identity.key)) {
                if (first)
                    plan["warnings"].push_back(
                        {{"path", path_text(path)}, {"reason", "Artefato interno registrado; ignorado."}});
                return;
            }
            if (directory && (identity.attributes &
                              (FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_READONLY))) {
                plan["warnings"].push_back(
                    {{"path", path_text(path)},
                     {"reason", "Diretorio com atributos protegidos; arvore ignorada."}});
                return;
            }
            if (first && include && !disabled.contains(key) &&
                ((directory && scope.value("directories", false)) ||
                 (!directory && scope.value("files", true)))) {
                Json entry = {
                    {"source", path_text(path)},
                    {"identity", identity.json()},
                    {"directory", directory},
                    {"root", path_text(root)},
                    {"analysis_root",
                     path_text(root_directories.at(comparison_key(root)) ? root : root.parent_path())},
                    {"name", path_text(path.filename())},
                    {"action", "keep"},
                    {"reason", "Nome ja atende ao perfil."},
                    {"protected", is_protected(path, cleanup)},
                    {"trace", Json::array()}};
                if (identity.attributes &
                    (FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_READONLY)) {
                    entry["action"] = "skip";
                    entry["reason"] = "Atributos protegidos; nenhuma alteracao.";
                } else if (!directory && discard_rule(path, cleanup) && !entry["protected"].get<bool>()) {
                    entry["action"] = "quarantine";
                    entry["reason"] = "Regra explicita de descarte no nome/extensao original.";
                } else {
                    auto normalized = normalize(path_text(path.filename()), directory, profile);
                    entry["name"] = normalized.name;
                    for (const auto& trace : normalized.trace)
                        entry["trace"].push_back(
                            {{"rule", trace.rule}, {"before", trace.before}, {"after", trace.after}});
                    for (const auto& warning : normalized.warnings)
                        plan["warnings"].push_back({{"path", path_text(path)}, {"reason", warning}});
                    if (normalized.name != path_text(path.filename())) {
                        entry["action"] = "rename";
                        entry["reason"] = "Pipeline de normalizacao do perfil.";
                    }
                    if (normalize(normalized.name, directory, profile).name != normalized.name)
                        plan["warnings"].push_back(
                            {{"path", path_text(path)},
                             {"reason", "Perfil personalizado nao idempotente neste exemplo."}});
                }
                entries.emplace(key, std::move(entry));
            }
            if (directory && scope.value("include_directory_contents", true) &&
                (level == 0 || scope.value("recursive", false))) {
                if (!first && level > 0)
                    return;
                std::error_code error;
                fs::directory_iterator iterator(path, error);
                if (error) {
                    plan["warnings"].push_back({{"path", path_text(path)}, {"reason", error.message()}});
                    return;
                }
                std::vector<fs::path> children;
                for (; iterator != fs::directory_iterator(); iterator.increment(error)) {
                    if (error)
                        break;
                    children.push_back(iterator->path());
                }
                if (error)
                    plan["warnings"].push_back({{"path", path_text(path)}, {"reason", error.message()}});
                std::sort(children.begin(), children.end());
                for (const auto& child : children)
                    visit(child, false, true, level + 1, root);
            }
        } catch (const Error& error) {
            if (error.code == "cancelled" || error.code == "limit_exceeded")
                throw;
            plan["warnings"].push_back(
                {{"path", path_text(path)}, {"reason", error.what()}, {"code", error.code}});
        }
        if (first)
            emit(callbacks, {{"type", "scan"}, {"count", entries.size()}, {"path", path_text(path)}});
    };
    std::stable_sort(roots.begin(), roots.end(),
                     [](const fs::path& a, const fs::path& b) { return depth(a) < depth(b); });
    for (const auto& root : roots) {
        auto locked = lock_path(root);
        bool directory = (identify(locked.item.value).attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        visit(root, true, !directory || scope.value("rename_selected_directories", false), 0, root);
    }
    std::map<std::wstring, std::vector<Json*>, CaseLess> desired;
    std::map<std::wstring, size_t, CaseLess> stems;
    for (auto& [key, entry] : entries) {
        auto source = native_path(entry.at("source"));
        desired[comparison_key(source.parent_path() / native_path(entry.at("name")))].push_back(&entry);
    }
    for (auto& [key, entry] : entries)
        if (!entry.at("directory").get<bool>()) {
            auto source = native_path(entry.at("source"));
            ++stems[comparison_key(source.parent_path() / native_path(entry.at("name")).stem())];
        }
    const auto duplicate_options = profile.at("duplicates");
    std::map<std::string, std::vector<Json*>> candidates;
    for (auto& [key, entry] : entries) {
        if (entry["directory"].get<bool>() || entry["action"] == "skip" || entry["action"] == "quarantine")
            continue;
        auto source = native_path(entry.at("source"));
        const auto collision =
            desired[comparison_key(source.parent_path() / native_path(entry.at("name")))].size() > 1;
        const auto same_stem =
            profile["conflicts"].value("same_stem_different_extensions", false) &&
            stems[comparison_key(source.parent_path() / native_path(entry.at("name")).stem())] > 1;
        const bool exact = duplicate_options.value("enabled", false) ||
                           (collision && profile["conflicts"].value("compare_exact_on_collision", false)) ||
                           same_stem;
        if (!exact)
            continue;
        std::string scope_key = scope.value("combine_selected_roots", false)
                                    ? "all"
                                    : entry.at("analysis_root").get<std::string>();
        if (duplicate_options.value("scope", "selected_tree") == "same_directory")
            scope_key = fold(path_text(source.parent_path()));
        auto extension = (duplicate_options.value("include_different_extensions", false) || same_stem)
                             ? ""
                             : fold(path_text(source.extension()));
        auto group =
            scope_key + ":" + extension + ":" + std::to_string(entry["identity"]["size"].get<uint64_t>());
        if (!duplicate_options.value("enabled", false))
            group += ":" + fold(path_text(source.parent_path() / native_path(entry.at("name")).stem()));
        candidates[group].push_back(&entry);
    }
    for (auto& [group, items] : candidates) {
        if (items.size() < 2)
            continue;
        std::map<std::string, std::vector<Json*>> hashes;
        for (auto* entry : items) {
            check_cancel(callbacks);
            try {
                auto locked = lock_path(native_path(entry->at("source")));
                verify_identity(entry->at("identity"), identify(locked.item.value), false);
                (*entry)["content_sha256"] = hash_file(locked.item.value);
                hashes[entry->at("content_sha256")].push_back(entry);
            } catch (const Error& error) {
                plan["warnings"].push_back({{"path", entry->at("source")}, {"reason", error.what()}});
            }
        }
        for (auto& [hash, equal] : hashes) {
            if (equal.size() < 2)
                continue;
            std::stable_sort(equal.begin(), equal.end(), [&](const Json* a, const Json* b) {
                auto ap = a->at("protected").get<bool>(), bp = b->at("protected").get<bool>();
                if (ap != bp)
                    return ap;
                auto preferred = [&](const Json* item) {
                    size_t rank = 0;
                    for (const auto& path : duplicate_options.value("preferred_paths", Json::array())) {
                        if (below(native_path(item->at("source")), native_path(path)))
                            return rank;
                        ++rank;
                    }
                    return SIZE_MAX;
                };
                auto ar = preferred(a), br = preferred(b);
                if (ar != br)
                    return ar < br;
                const auto policy = duplicate_options.value("keeper_policy",
                                                            "protected_then_preferred_root_then_stable_path");
                if (policy == "oldest_modified")
                    return a->at("identity").at("modified").get<uint64_t>() <
                           b->at("identity").at("modified").get<uint64_t>();
                if (policy == "newest_modified")
                    return a->at("identity").at("modified").get<uint64_t>() >
                           b->at("identity").at("modified").get<uint64_t>();
                if (policy == "shortest_path")
                    return native_path(a->at("source")).native().size() <
                           native_path(b->at("source")).native().size();
                return false;
            });
            auto* keeper = equal.front();
            for (size_t index = 1; index < equal.size(); ++index) {
                auto* duplicate = equal[index];
                std::string reason;
                bool compatible = duplicate_compatible(native_path(keeper->at("source")),
                                                       native_path(duplicate->at("source")), reason);
                plan["duplicates"].push_back({{"keeper", keeper->at("source")},
                                              {"candidate", duplicate->at("source")},
                                              {"compatible", compatible},
                                              {"evidence", reason},
                                              {"sha256", hash}});
                bool protect = duplicate->at("protected").get<bool>() &&
                               cleanup.value("protect_from_deduplication", true);
                bool same_extension = fold(path_text(native_path(keeper->at("source")).extension())) ==
                                      fold(path_text(native_path(duplicate->at("source")).extension()));
                if (compatible && !protect &&
                    (same_extension || duplicate_options.value("include_different_extensions", false)) &&
                    duplicate_options.value("enabled", false) &&
                    duplicate_options.value("action", "suggest") == "quarantine") {
                    (*duplicate)["action"] = "quarantine";
                    (*duplicate)["reason"] = "Duplicata exata verificada; sobrevivente preservado.";
                    (*duplicate)["keeper"] = keeper->at("source");
                    (*duplicate)["keeper_identity"] = keeper->at("identity").at("key");
                    (*duplicate)["name"] = path_text(native_path(duplicate->at("source")).filename());
                }
            }
        }
    }
    for (const auto& [key, entry] : entries)
        plan["entries"].push_back(entry);
    plan["review_groups"] =
        review_analysis ? build_review_groups(plan["entries"], profile, callbacks) : Json::array();
    plan["review_analysis"] = review_analysis;
    // Hash evidence generated during review must participate in the trusted plan and stale checks.
    for (const auto& entry : plan["entries"]) {
        auto& original = entries.at(comparison_key(native_path(entry.at("source"))));
        if (entry.contains("content_sha256"))
            original["content_sha256"] = entry["content_sha256"];
        if (entry.contains("review_warning")) {
            original["review_warning"] = entry["review_warning"];
            plan["warnings"].push_back({{"path", entry["source"]}, {"reason", entry["review_warning"]}});
        }
    }
    if (!review_entries.empty() && !review_analysis)
        throw Error("invalid_arguments", "Isolamento exige analise de grupos.");
    std::set<std::wstring, CaseLess> review_requested;
    for (const auto& source : review_entries)
        review_requested.insert(comparison_key(source));
    for (auto& group : plan["review_groups"]) {
        if (group["kind"] != "exact")
            continue;
        bool requested = false;
        for (const auto& member : group["members"])
            requested |= review_requested.contains(comparison_key(native_path(member["source"])));
        if (!requested)
            continue;
        std::string keeper;
        for (const auto& member : group["members"])
            if (!review_requested.contains(comparison_key(native_path(member["source"]))) &&
                entries.at(comparison_key(native_path(member["source"])))["action"] != "quarantine") {
                keeper = member["source"].get<std::string>();
                if (member["source"] == group["keeper"])
                    break;
            }
        if (keeper.empty())
            throw Error("protected_item", "Mantenha ao menos uma copia exata fora do isolamento.");
        group["keeper"] = keeper;
        for (auto& member : group["members"]) {
            std::string reason;
            member["compatible"] =
                member["source"] == group["keeper"] ||
                duplicate_compatible(native_path(keeper), native_path(member["source"]), reason);
            member["evidence"] = reason;
        }
    }
    for (const auto& source : review_entries) {
        auto found = entries.find(comparison_key(source));
        if (found == entries.end())
            throw Error("invalid_arguments", "Item de revisao fora da selecao.");
        auto& entry = found->second;
        if (entry.at("protected").get<bool>() || entry.at("action") == "skip" ||
            entry.at("directory").get<bool>() || entry.at("identity").at("links").get<uint64_t>() > 1 ||
            (entry.at("identity").at("attributes").get<DWORD>() &
             (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM |
              FILE_ATTRIBUTE_ENCRYPTED)))
            throw Error("protected_item", "Item protegido ou hard link nao pode ser isolado.");
        const Json* chosen = nullptr;
        for (const auto& group : plan["review_groups"]) {
            for (const auto& member : group["members"]) {
                if (member["source"] != entry["source"])
                    continue;
                if (group["kind"] == "exact") {
                    if (group["keeper"] == entry["source"] || !member.value("compatible", false))
                        throw Error("protected_item",
                                    "Preserve o sobrevivente e revise metadados da duplicata.");
                    chosen = &group;
                } else if (!chosen)
                    chosen = &group;
            }
        }
        if (!chosen)
            throw Error("invalid_arguments", "Item nao pertence a grupo de revisao.");
        if (entry["action"] == "quarantine")
            throw Error("invalid_arguments", "Item ja destinado a quarentena; nao sobrepor decisoes.");
        entry["action"] = "quarantine";
        entry["review_group"] = chosen->at("id");
        entry["review_kind"] = chosen->at("kind");
        entry["reason"] = "Isolar para revisao por escolha explicita; nao e autorizacao para apagar.";
        if (chosen->at("kind") == "exact") {
            entry["keeper"] = chosen->at("keeper");
            entry["keeper_identity"] =
                entries.at(comparison_key(native_path(chosen->at("keeper")))).at("identity").at("key");
        }
    }
    for (const auto& [key, entry] : entries)
        if (entry.contains("keeper") && entry.contains("review_group")) {
            const auto& keeper = entries.at(comparison_key(native_path(entry.at("keeper"))));
            if (keeper["action"] == "quarantine")
                throw Error("protected_item", "Sobrevivente nao pode ser isolado.");
        }
    analyze_content_similarity(plan, callbacks);
    plan["entries"] = Json::array();
    std::map<std::wstring, std::vector<Json*>, CaseLess> by_parent;
    for (auto& [key, entry] : entries)
        by_parent[comparison_key(native_path(entry.at("source")).parent_path())].push_back(&entry);
    for (auto& [parent, items] : by_parent) {
        std::set<std::wstring, CaseLess> occupied;
        std::set<std::wstring, CaseLess> moving;
        for (const auto* item : items)
            if (item->at("action") == "rename")
                moving.insert(native_path(item->at("source")).filename().native());
        auto parent_locked = lock_path(fs::path(parent));
        for (const auto& item : fs::directory_iterator(fs::path(parent)))
            if (!moving.contains(item.path().filename().native()))
                occupied.insert(item.path().filename().native());
        for (auto* item : items) {
            if (item->at("action") != "rename")
                continue;
            auto name = item->at("name").get<std::string>();
            if (occupied.contains(wide(name))) {
                std::string extra;
                if (profile["conflicts"]["suffix"].value("append_similarity", false) &&
                    !item->at("directory").get<bool>()) {
                    auto group = desired.find(comparison_key(fs::path(parent) / native_path(name)));
                    if (group != desired.end())
                        for (const auto* reference : group->second) {
                            if (reference == item || reference->at("directory").get<bool>() ||
                                reference->at("action") == "quarantine")
                                continue;
                            for (const auto& score : plan["content_scores"]) {
                                bool pair = (score.at("left") == item->at("source") &&
                                             score.at("right") == reference->at("source")) ||
                                            (score.at("right") == item->at("source") &&
                                             score.at("left") == reference->at("source"));
                                if (pair) {
                                    extra = "-sim-" +
                                            std::to_string(static_cast<int>(
                                                std::lround(score.at("score").get<double>() * 100))) +
                                            "p";
                                    (*item)["similarity_suffix_evidence"] = {
                                        {"reference", reference->at("source")},
                                        {"metric", score.at("metric")},
                                        {"score", score.at("score")}};
                                    break;
                                }
                            }
                            if (!extra.empty())
                                break;
                        }
                    if (extra.empty())
                        plan["warnings"].push_back(
                            {{"path", item->at("source")},
                             {"reason", "Percentual no nome omitido: comparador de texto ou referencia "
                                        "indisponivel; nunca foi usado zero no lugar de desconhecido."}});
                }
                auto hash =
                    item->value("content_sha256", sha256(item->at("identity").at("key").get<std::string>() +
                                                         item->at("source").get<std::string>()));
                (*item)["suffix_evidence"] =
                    item->contains("content_sha256") ? "content_sha256" : "stable_item_identifier";
                size_t length = profile["conflicts"]["suffix"].value("initial_hex_length", 10);
                size_t tie = 0;
                size_t attempts = 0;
                do {
                    if (++attempts > 256)
                        throw Error("name_collision", "As regras nao permitem gerar um sufixo unico apos 256 "
                                                      "propostas; revise o perfil.");
                    name = suffix_name(item->at("name"), item->at("directory"), hash, length, tie, extra,
                                       profile["normalization"].value("long_name_policy", "block") ==
                                           "truncate_graphemes");
                    if (normalize(item->at("name"), item->at("directory"), profile).name ==
                        item->at("name").get<std::string>())
                        name = normalize(name, item->at("directory"), profile).name;
                    if (length < 64)
                        length = std::min<size_t>(64, length + 2);
                    else
                        ++tie;
                } while (occupied.contains(wide(name)));
                (*item)["name"] = name;
                (*item)["reason"] = "Colisao de destino; todos os conteudos foram preservados com sufixo.";
            }
            occupied.insert(wide(name));
        }
    }
    auto final_path = [&](const fs::path& source) {
        fs::path output = source.root_path(), cursor = source.root_path();
        for (const auto& part : source.relative_path()) {
            cursor /= part;
            auto found = entries.find(comparison_key(cursor));
            if (found != entries.end() && found->second["action"] == "rename")
                output /= native_path(found->second.at("name"));
            else
                output /= part;
        }
        return output;
    };
    std::vector<std::wstring> parents;
    for (const auto& [parent, ignored] : by_parent)
        parents.push_back(parent);
    std::stable_sort(parents.begin(), parents.end(),
                     [](const auto& a, const auto& b) { return depth(fs::path(a)) > depth(fs::path(b)); });
    for (const auto& parent : parents) {
        std::vector<std::pair<Json*, fs::path>> temporary;
        for (auto* item : by_parent[parent])
            if (item->at("action") == "rename") {
                auto path = fs::path(parent) / wide(".asno-tmp-" + plan.at("id").get<std::string>() + "-" +
                                                    std::to_string(plan["steps"].size()));
                plan["steps"].push_back({{"source", item->at("source")},
                                         {"destination", path_text(path)},
                                         {"identity", item->at("identity")},
                                         {"kind", "temporary"}});
                temporary.emplace_back(item, path);
            }
        for (const auto& [item, temp] : temporary)
            plan["steps"].push_back(
                {{"source", path_text(temp)},
                 {"destination", path_text(fs::path(parent) / native_path(item->at("name")))},
                 {"identity", item->at("identity")},
                 {"kind", "rename"}});
    }
    for (auto& [key, entry] : entries) {
        auto source = native_path(entry.at("source"));
        auto destination = entry["action"] == "quarantine"
                               ? final_path(source.parent_path()) / source.filename()
                               : final_path(source);
        entry["final_path"] = path_text(destination);
        if (entry["action"] == "quarantine") {
            auto root = native_path(entry.at("root"));
            auto root_entry =
                std::find_if(plan["roots"].begin(), plan["roots"].end(),
                             [&](const Json& value) { return value.at("path") == entry.at("root"); });
            auto qbase =
                root_entry->at("directory").get<bool>() ? final_path(root) : final_path(root.parent_path());
            auto qdir = qbase / L".asno-quarantine" / wide(plan.at("id").get<std::string>());
            if (entry.contains("review_group"))
                qdir /= fs::path(L"revisao") / wide(entry.at("review_kind").get<std::string>()) /
                        wide(entry.at("review_group").get<std::string>());
            auto qpath = qdir / wide(sha256(entry.at("source").get<std::string>()).substr(0, 16) + "-" +
                                     path_text(source.filename()));
            if (qpath.filename().native().size() > 255)
                throw Error("name_too_long", "Nome de quarentena excede limite; requer revisao.");
            Json step = {{"source", path_text(destination)},
                         {"destination", path_text(qpath)},
                         {"identity", entry.at("identity")},
                         {"kind", "quarantine"}};
            if (entry.contains("keeper")) {
                step["keeper"] = path_text(final_path(native_path(entry.at("keeper"))));
                step["keeper_identity"] = entry.at("keeper_identity");
            }
            entry["quarantine_path"] = path_text(qpath);
            plan["steps"].push_back(step);
        }
        plan["entries"].push_back(entry);
    }
    if (profile["similarity"]["names"].value("enabled", false)) {
        std::vector<const Json*> files;
        for (const auto& entry : plan["entries"])
            if (!entry.at("directory").get<bool>() && entry.at("action") != "skip")
                files.push_back(&entry);
        size_t pairs = 0;
        bool truncated = false;
        for (size_t i = 0; i < files.size() && !truncated; ++i)
            for (size_t j = i + 1; j < files.size(); ++j) {
                check_cancel(callbacks);
                if (++pairs > 5000) {
                    truncated = true;
                    break;
                }
                if (!scope.value("combine_selected_roots", false) &&
                    files[i]->at("analysis_root") != files[j]->at("analysis_root"))
                    continue;
                auto text = [&](const Json* item) {
                    auto source = native_path(item->at("source"));
                    auto mode = profile["similarity"]["names"].value("comparison_target", "filename");
                    if (mode == "stem")
                        return path_text(source.stem());
                    if (mode == "relative_path") {
                        auto root = native_path(item->at("root"));
                        if (source == root)
                            return path_text(source.filename());
                        return path_text(source.lexically_relative(root));
                    }
                    return path_text(source.filename());
                };
                auto a = text(files[i]), b = text(files[j]);
                auto score = name_similarity(a, b);
                if (score >= profile["similarity"]["names"].value("threshold", 0.9))
                    plan["similarities"].push_back(
                        {{"left", files[i]->at("source")},
                         {"right", files[j]->at("source")},
                         {"metric", "normalized_levenshtein_unicode_scalars"},
                         {"score", score},
                         {"possible_sequence",
                          profile["similarity"]["names"].value("preserve_numeric_tokens", true) &&
                              different_numeric_tokens(a, b)},
                         {"action", "review_only"}});
            }
        if (truncated)
            plan["warnings"].push_back(
                {{"reason", "Busca aproximada limitada a 5000 pares; cobertura parcial."}});
    }
    plan["effective_rules"] = resolved_rules(profile);
    for (auto& entry : plan["entries"]) {
        entry["duplicate_evidence"] = Json::array();
        entry["similarity_evidence"] = Json::array();
        for (const auto& group : plan["duplicates"])
            if (group.at("keeper") == entry.at("source") || group.at("candidate") == entry.at("source"))
                entry["duplicate_evidence"].push_back(group);
        for (const auto* groups : {&plan["similarities"], &plan["content_similarities"]})
            for (const auto& group : *groups)
                if (group.at("left") == entry.at("source") || group.at("right") == entry.at("source"))
                    entry["similarity_evidence"].push_back(group);
        if (!entry["duplicate_evidence"].empty() || !entry["similarity_evidence"].empty())
            entry["reason"] =
                entry.at("reason").get<std::string>() + " Analises relacionadas disponiveis nos detalhes.";
    }
    std::set<std::wstring, CaseLess> report_places;
    for (auto& root : plan["roots"]) {
        auto original = native_path(root.at("path"));
        auto final = final_path(original);
        root["final_path"] = path_text(final);
        auto place = root.at("directory").get<bool>() ? final : final.parent_path();
        if (report_places.insert(place.native()).second)
            plan["report_locations"].push_back(path_text(place));
    }
    FILETIME now{};
    GetSystemTimeAsFileTime(&now);
    uint64_t ticks = (uint64_t(now.dwHighDateTime) << 32) | now.dwLowDateTime;
    plan["expires_at_filetime"] = ticks + uint64_t(24) * 60 * 60 * 10000000;
    plan["digest"] = digest_plan(plan);
    if (plan.dump().size() > 32 * 1024 * 1024)
        throw Error("limit_exceeded", "Plano excedeu 32 MiB; reduza a selecao.");
    journal.store_plan(plan);
    return plan;
}
Json apply_plan(const Json& supplied, const std::string& approval, Journal& journal, Callbacks callbacks) {
    ExecutionLock execution_lock;
    if (!supplied.contains("id") || !supplied.contains("digest") ||
        approval != supplied.at("digest").get<std::string>() || digest_plan(supplied) != approval)
        throw Error("untrusted_plan", "Aprovacao nao corresponde ao plano fornecido.");
    auto plan = journal.trusted_plan(supplied.at("id"), approval);
    if (plan != supplied)
        throw Error("untrusted_plan", "Plano externo diverge do registro local.");
    if (plan.value("engine_version", std::string()) != version)
        throw Error("stale_plan", "Versao do motor mudou; gere uma nova previa. A recuperacao de operacoes "
                                  "antigas continua disponivel.");
    const auto id = plan.at("id").get<std::string>();
    if (journal.unresolved(id))
        throw Error("recovery_required",
                    "Outra operacao deste diario precisa de recuperacao antes de aplicar o plano.");
    if (journal.plan_state(id) != "planned")
        throw Error("invalid_state", "Plano ja executado ou pendente de recuperacao; gere nova previa.");
    FILETIME now{};
    GetSystemTimeAsFileTime(&now);
    uint64_t ticks = (uint64_t(now.dwHighDateTime) << 32) | now.dwLowDateTime;
    if (ticks > plan.at("expires_at_filetime").get<uint64_t>())
        throw Error("stale_plan", "Plano expirou (24 horas); gere nova previa.");
    if (plan.at("icu_version") != unicode_version())
        throw Error("stale_plan", "ICU mudou; gere nova previa.");
    for (const auto& root : plan["roots"]) {
        auto locked = lock_path(native_path(root.at("path")));
        if (identify(locked.item.value).key != root["identity"]["key"].get<std::string>())
            throw Error("stale_plan", "Raiz selecionada mudou.");
    }
    for (const auto& entry : plan["entries"]) {
        check_cancel(callbacks);
        if (entry.at("action") == "skip")
            continue;
        auto locked = lock_path(native_path(entry.at("source")));
        auto actual = identify(locked.item.value);
        verify_identity(entry.at("identity"), actual, entry.at("directory"));
        if (entry.contains("content_sha256") &&
            hash_file(locked.item.value) != entry.at("content_sha256").get<std::string>())
            throw Error("stale_plan", "Hash mudou; descarte/renomeacao suspensos.");
    }
    std::map<std::wstring, Json, CaseLess> changing;
    for (const auto& entry : plan["entries"])
        if (entry.at("action") == "rename")
            changing.emplace(comparison_key(native_path(entry.at("source"))), entry.at("identity"));
    for (const auto& step : plan["steps"]) {
        auto destination = native_path(step.at("destination"));
        if (fs::exists(destination)) {
            auto found = changing.find(comparison_key(destination));
            if (step.at("kind") == "temporary" || step.at("kind") == "quarantine" || found == changing.end())
                throw Error("stale_plan",
                            "Destino aprovado foi ocupado apos a previa; nenhuma mutacao iniciada.");
            auto locked = lock_path(destination);
            if (identify(locked.item.value).key != found->second.at("key").get<std::string>())
                throw Error("stale_plan", "Identidade do ocupante mudou; gere nova previa.");
        }
    }
    // Recheck metadata/ADS before any mutation; all items still have their original names here.
    for (const auto& entry : plan["entries"])
        if (entry.contains("keeper") && entry.at("action") == "quarantine") {
            std::string reason;
            if (!duplicate_compatible(native_path(entry.at("source")), native_path(entry.at("keeper")),
                                      reason))
                throw Error("stale_plan", "Duplicata deixou de ser elegivel: " + reason);
        }
    journal.state(id, "executing");
    journal.event(id, {{"type", "execution_started"}, {"digest", approval}});
    try {
        for (const auto& step : plan["steps"]) {
            check_cancel(callbacks);
            if (step.at("kind") == "quarantine") {
                auto destination = native_path(step.at("destination"));
                private_directory(destination.parent_path());
                // Preserve an independently readable manifest, without making it an execution authority.
                auto manifest = destination.parent_path() / L"manifest.json";
                if (!fs::exists(manifest))
                    write_new(manifest, Json({{"operation_id", id},
                                              {"journal", path_text(journal.directory())},
                                              {"plan_digest", approval}})
                                            .dump(2));
            }
            execute_step(step, id, journal, callbacks);
        }
        journal.state(id, "completed");
        journal.event(id, {{"type", "execution_completed"}, {"mutations", plan["steps"].size()}});
    } catch (const std::exception& error) {
        journal.state(id, "recovery_required");
        journal.event(id, {{"type", "execution_interrupted"}, {"message", error.what()}});
        throw;
    }
    Json result = {{"id", id},
                   {"state", "completed"},
                   {"mutations", plan["steps"].size()},
                   {"reports", Json::array()},
                   {"warnings", Json::array()}};
    auto text = report_text(id, journal);
    try {
        auto local = journal.directory() / wide("relatorio-" + id + ".txt");
        write_new(local, text);
        journal.artifact(local);
        result["reports"].push_back(path_text(local));
    } catch (const Error& error) {
        result["warnings"].push_back(error.what());
    }
    if (plan["profile"]["report"].value("enabled", true))
        for (const auto& place : plan["report_locations"]) {
            try {
                auto output = native_path(place) / wide("asno-relatorio-" + id + ".txt");
                write_new(output, text);
                journal.artifact(output);
                result["reports"].push_back(path_text(output));
                journal.event(id, {{"type", "report_written"}, {"path", path_text(output)}});
            } catch (const Error& error) {
                result["warnings"].push_back(error.what());
                journal.event(id, {{"type", "report_failed"}, {"message", error.what()}});
            }
        }
    return result;
}
Json recover(const std::string& id, bool apply, Journal& journal, Callbacks callbacks) {
    auto state = journal.plan_state(id);
    if (state == "planned")
        throw Error("invalid_state", "Plano ainda nao executado; nao ha mutacoes a recuperar.");
    auto steps = journal.steps(id);
    Json result = {{"id", id}, {"preview", !apply}, {"steps", Json::array()}, {"conflicts", Json::array()}};
    std::set<std::string> affected;
    for (const auto& step : steps)
        if (step.at("state") != "reverted")
            affected.insert(step["identity"].at("key").get<std::string>());
    for (const auto& step : steps)
        if (step.at("state") != "reverted") {
            result["steps"].push_back({{"source", step.at("destination")},
                                       {"destination", step.at("source")},
                                       {"identity", step.at("identity")},
                                       {"preconditions", "revalidated_at_apply"}});
            auto physical = native_path(step.at("source"));
            for (auto iterator = steps.rbegin(); iterator != steps.rend(); ++iterator) {
                const auto& move = *iterator;
                if (move.at("state") == "reverted" ||
                    !(move["identity"].at("attributes").get<DWORD>() & FILE_ATTRIBUTE_DIRECTORY))
                    continue;
                if (move.at("state") != "done" &&
                    !exists_as(native_path(move.at("destination")), move["identity"].at("key")))
                    continue;
                auto from = native_path(move.at("source"));
                if (below(physical, from)) {
                    auto suffix = physical.native().substr(from.native().size());
                    while (!suffix.empty() && suffix.front() == L'\\')
                        suffix.erase(suffix.begin());
                    physical = native_path(move.at("destination")) / fs::path(suffix);
                }
            }
            try {
                auto present = lock_path(physical);
                auto identity = identify(present.item.value);
                if (!affected.contains(identity.key))
                    result["conflicts"].push_back(
                        {{"path", path_text(physical)},
                         {"reason", "Destino de restauracao ocupado por item externo."}});
            } catch (const Error& error) {
                if (fs::exists(physical))
                    result["conflicts"].push_back({{"path", path_text(physical)}, {"reason", error.what()}});
            }
        }
    if (!apply)
        return result;
    if (!result["conflicts"].empty())
        throw Error("manual_review",
                    "Restauracao bloqueada antes de alterar nomes: destino ocupado por arquivo externo.");
    ExecutionLock execution_lock;
    journal.state(id, "reconciling");
    try {
        for (const auto& step : steps) {
            check_cancel(callbacks);
            if (step.at("state") == "reverted")
                continue;
            auto source = native_path(step.at("source")), destination = native_path(step.at("destination"));
            auto key = step["identity"].at("key").get<std::string>();
            if (exists_as(source, key)) {
                journal.step_state(step.at("seq"), "reverted");
                continue;
            }
            if (!exists_as(destination, key))
                throw Error("manual_review",
                            "Identidade nao encontrada em origem/destino; nenhuma substituicao foi feita.");
            auto locked = lock_path(destination, true);
            auto actual = identify(locked.item.value);
            verify_identity(step.at("identity"), actual, (actual.attributes & FILE_ATTRIBUTE_DIRECTORY) != 0);
            journal.step_state(step.at("seq"), "revert_intended");
            rename_locked(locked, source);
            if (callbacks.after_mutation)
                callbacks.after_mutation();
            journal.step_state(step.at("seq"), "reverted");
            journal.event(id, {{"type", "restored"},
                               {"source", path_text(destination)},
                               {"destination", path_text(source)}});
        }
        journal.state(id, "recovered");
        result["state"] = "recovered";
        return result;
    } catch (const std::exception& error) {
        journal.state(id, "partially_recovered");
        journal.event(id, {{"type", "recovery_blocked"}, {"message", error.what()}});
        throw;
    }
}
std::string report_text(const std::string& id, Journal& journal) {
    auto plan = journal.registered_plan(id);
    auto digest = plan.at("digest").get<std::string>();
    auto profile = plan.at("profile");
    std::ostringstream output;
    output << "ASNO " << plan.at("engine_version").get<std::string>()
           << " — Relatorio local\r\nOperacao: " << id << "\r\nGerado: " << timestamp()
           << "\r\nEstado: " << journal.plan_state(id) << "\r\nPerfil: " << profile.at("name").dump()
           << "\r\nDigest: " << digest << "\r\nICU: " << plan.at("icu_version").dump() << "\r\n";
    std::map<std::string, size_t> counts;
    for (const auto& entry : plan["entries"])
        ++counts[entry.at("action")];
    output << "\r\nPLANEJADO (nao confundir com resultado):\r\n";
    for (const auto& [action, count] : counts)
        output << action << ": " << count << "\r\n";
    if (profile["report"].value("verbosity", "decisions") != "summary")
        for (auto entry : plan["entries"]) {
            if (profile["report"].value("verbosity", "decisions") != "trace" &&
                profile["report"].value("verbosity", "decisions") != "diagnostic")
                entry.erase("trace");
            output << entry.dump() << "\r\n";
        }
    output << "\r\nEVENTOS EFETIVAMENTE REGISTRADOS:\r\n";
    for (const auto& event : journal.events(id))
        output << event.dump() << "\r\n";
    output << "\r\nALERTAS DA ANALISE:\r\n" << plan["warnings"].dump(2) << "\r\n";
    output << "\r\nQuarentena preserva bytes no mesmo volume e nao libera espaco. Historico nao substitui "
              "backup.\r\n";
    return output.str();
}
} // namespace asno
