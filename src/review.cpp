#include "asno.hpp"
#include <map>
#include <set>

namespace asno {
Json build_review_groups(Json& entries, const Json& profile, const Callbacks& callbacks) {
    Json groups = Json::array();
    std::map<std::string, std::vector<Json*>> sizes, names, stems, hashes;
    const bool combine = profile["scope"].value("combine_selected_roots", false);
    for (auto& entry : entries) {
        if (entry.at("directory").get<bool>() || entry.at("action") == "skip")
            continue;
        auto path = native_path(entry.at("source"));
        auto scope = combine ? std::string("all") : entry.at("analysis_root").get<std::string>();
        auto key = scope + "\n";
        names[key + comparison_text(path_text(path.filename()), false)].push_back(&entry);
        stems[key + comparison_text(path_text(path.stem()), false)].push_back(&entry);
        sizes[key + std::to_string(entry["identity"]["size"].get<uint64_t>())].push_back(&entry);
    }
    uint64_t budget = 0;
    constexpr uint64_t limit = 8ULL * 1024 * 1024 * 1024;
    for (auto& [key, items] : sizes) {
        if (items.size() < 2)
            continue;
        for (auto* entry : items) {
            check_cancel(callbacks);
            const auto size = entry->at("identity").at("size").get<uint64_t>();
            if (size > limit - budget) {
                (*entry)["review_warning"] = "Limite de leitura de 8 GiB; igualdade nao analisada.";
                continue;
            }
            try {
                auto file = lock_path(native_path(entry->at("source")));
                auto identity = identify(file.item.value);
                if (identity.key != entry->at("identity").at("key").get<std::string>() ||
                    identity.size != size ||
                    identity.modified != entry->at("identity").at("modified").get<uint64_t>())
                    throw Error("stale_plan", "Arquivo mudou durante a revisao.");
                auto hash = entry->contains("content_sha256")
                                ? entry->at("content_sha256").get<std::string>()
                                : hash_file(file.item.value, [&] { check_cancel(callbacks); });
                budget += size;
                (*entry)["content_sha256"] = hash;
                auto scope = combine ? std::string("all") : entry->at("analysis_root").get<std::string>();
                hashes[scope + "\n" + hash].push_back(entry);
            } catch (const Error& error) {
                if (error.code == "cancelled")
                    throw;
                (*entry)["review_warning"] = error.what();
            }
        }
    }
    auto append = [&](const std::string& kind, const std::string& key, const std::vector<Json*>& items) {
        auto id = sha256(kind + "\n" + key).substr(0, 16);
        Json group = {{"id", id}, {"kind", kind}, {"members", Json::array()}};
        for (const auto* entry : items) {
            auto path = native_path(entry->at("source"));
            group["members"].push_back(
                {{"source", entry->at("source")},
                 {"name", path_text(path.filename())},
                 {"extension", path_text(path.extension())},
                 {"size", entry->at("identity").at("size")},
                 {"protected", entry->at("protected")},
                 {"can_isolate", !entry->at("protected").get<bool>() &&
                                     entry->at("identity").at("links").get<uint64_t>() == 1 &&
                                     !(entry->at("identity").at("attributes").get<DWORD>() &
                                       (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN |
                                        FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_ENCRYPTED))},
                 {"sha256", entry->value("content_sha256", "")},
                 {"warning", entry->value("review_warning", "")}});
        }
        groups.push_back(std::move(group));
    };
    // A matching digest is only a candidate: compare bytes before calling a group exact.
    for (auto& [key, items] : hashes) {
        std::vector<std::vector<Json*>> partitions;
        for (auto* item : items) {
            bool matched = false;
            for (auto& partition : partitions) {
                check_cancel(callbacks);
                auto left = lock_path(native_path(item->at("source")));
                auto right = lock_path(native_path(partition.front()->at("source")));
                if (bytes_equal(left.item.value, right.item.value)) {
                    partition.push_back(item);
                    matched = true;
                    break;
                }
            }
            if (!matched)
                partitions.push_back({item});
        }
        for (auto& partition : partitions) {
            if (partition.size() < 2)
                continue;
            // Prefer an existing deduplication survivor, then a protected file, then stable scan order.
            for (size_t i = 0; i < partition.size(); ++i)
                if (partition[i]->at("protected").get<bool>()) {
                    std::swap(partition.front(), partition[i]);
                    break;
                }
            for (auto* entry : partition)
                if (entry->contains("keeper"))
                    for (size_t i = 0; i < partition.size(); ++i)
                        if (partition[i]->at("source") == entry->at("keeper"))
                            std::swap(partition.front(), partition[i]);
            append("exact", key + partition.front()->at("source").get<std::string>(), partition);
            auto& group = groups.back();
            group["keeper"] = partition.front()->at("source");
            for (auto& member : group["members"]) {
                std::string reason;
                member["compatible"] =
                    member["source"] == group["keeper"] ||
                    duplicate_compatible(native_path(group["keeper"]), native_path(member["source"]), reason);
                member["evidence"] = reason;
            }
        }
    }
    for (const auto& [key, items] : names) {
        if (items.size() < 2)
            continue;
        std::set<uint64_t> lengths;
        std::set<std::string> digests;
        bool complete = true;
        for (const auto* item : items) {
            lengths.insert(item->at("identity").at("size").get<uint64_t>());
            complete &= item->contains("content_sha256");
            if (item->contains("content_sha256"))
                digests.insert(item->at("content_sha256"));
        }
        if (lengths.size() > 1 || (complete && digests.size() > 1))
            append("same_name_different_content", key, items);
        else if (!complete)
            append("same_name_unverified", key, items);
    }
    for (const auto& [key, items] : stems) {
        std::set<std::string> extensions;
        for (const auto* item : items)
            extensions.insert(comparison_text(path_text(native_path(item->at("source")).extension()), false));
        if (extensions.size() > 1)
            append("different_formats", key, items);
    }
    return groups;
}
} // namespace asno
