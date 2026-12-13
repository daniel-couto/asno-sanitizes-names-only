#include "asno.hpp"
#include <algorithm>
#include <set>
#include <sstream>

namespace asno {
namespace {
struct Document {
    std::string path, root;
    std::set<std::string> lines;
};
std::set<std::string> lines(std::string text) {
    if (text.find('\0') != std::string::npos)
        throw Error("unsupported_content", "Conteudo binario, nao texto UTF-8.");
    if (text.rfind("\xEF\xBB\xBF", 0) == 0)
        text.erase(0, 3);
    text = comparison_text(text, true);
    std::set<std::string> result;
    std::istringstream input(text);
    std::string line;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (!line.empty())
            result.insert(line);
    }
    return result;
}
} // namespace
void analyze_content_similarity(Json& plan, const Callbacks& callbacks) {
    plan["content_similarities"] = Json::array();
    plan["content_scores"] = Json::array();
    const auto& settings = plan["profile"]["similarity"]["content"];
    if (!settings.value("enabled", false))
        return;
    const std::set<std::string> extensions = {".txt", ".md", ".csv", ".tsv", ".json", ".log"};
    std::vector<Document> documents;
    size_t budget = 0;
    for (const auto& entry : plan.at("entries")) {
        check_cancel(callbacks);
        if (entry.at("directory").get<bool>() || entry.at("action") == "skip" ||
            entry.at("action") == "quarantine")
            continue;
        auto path = native_path(entry.at("source"));
        if (!extensions.contains(comparison_text(path_text(path.extension()), false)))
            continue;
        try {
            auto file = lock_path(path);
            auto identity = identify(file.item.value);
            if (identity.key != entry["identity"].at("key").get<std::string>() ||
                identity.modified != entry["identity"].at("modified").get<uint64_t>())
                throw Error("stale_item", "Arquivo mudou durante a analise aproximada.");
            if (identity.size > 1024 * 1024)
                throw Error("limit_exceeded", "Comparacao de texto limitada a 1 MiB por arquivo.");
            if (documents.size() >= 200 || budget + identity.size > 32 * 1024 * 1024) {
                plan["warnings"].push_back(
                    {{"reason", "Orcamento de texto atingido (200 documentos/32 MiB); cobertura parcial."}});
                break;
            }
            std::string content(identity.size, '\0');
            DWORD count = 0;
            if (!ReadFile(file.item.value, content.data(), content.size(), &count, nullptr) ||
                count != content.size())
                win_error("Ler texto para similaridade");
            budget += content.size();
            documents.push_back(
                {entry.at("source"), entry.value("analysis_root", entry.at("root")), lines(content)});
        } catch (const Error& error) {
            plan["warnings"].push_back(
                {{"path", entry.at("source")}, {"reason", error.what()}, {"analysis", "content_similarity"}});
        }
    }
    size_t pairs = 0;
    bool exhausted = false;
    for (size_t i = 0; i < documents.size() && !exhausted; ++i)
        for (size_t j = i + 1; j < documents.size(); ++j) {
            check_cancel(callbacks);
            const auto& a = documents[i];
            const auto& b = documents[j];
            if (!plan["profile"]["scope"].value("combine_selected_roots", false) && a.root != b.root)
                continue;
            if (++pairs > 1000) {
                exhausted = true;
                break;
            }
            size_t intersection = 0;
            auto left = a.lines.begin(), right = b.lines.begin();
            while (left != a.lines.end() && right != b.lines.end()) {
                if (*left == *right) {
                    ++intersection;
                    ++left;
                    ++right;
                } else if (*left < *right)
                    ++left;
                else
                    ++right;
            }
            auto union_size = a.lines.size() + b.lines.size() - intersection;
            double score = union_size ? double(intersection) / union_size : 1.0;
            if (plan["profile"]["conflicts"]["suffix"].value("append_similarity", false))
                plan["content_scores"].push_back({{"left", a.path},
                                                  {"right", b.path},
                                                  {"metric", "utf8_line_jaccard_v1"},
                                                  {"score", score}});
            if (score >= settings.value("threshold", 0.8))
                plan["content_similarities"].push_back(
                    {{"left", a.path},
                     {"right", b.path},
                     {"metric", "utf8_line_jaccard_v1"},
                     {"representation", "NFC; conjunto de linhas nao vazias; CRLF/LF equivalentes; ordem e "
                                        "repeticoes ignoradas"},
                     {"score", score},
                     {"action", "review_only"},
                     {"proves_exact_bytes", false}});
        }
    if (exhausted)
        plan["warnings"].push_back(
            {{"reason", "Comparacao aproximada de texto limitada a 1000 pares; cobertura parcial."}});
}
} // namespace asno
