#include "asno.hpp"
#include <array>
#include <re2/re2.h>

namespace asno {
namespace {
re2::RE2::Options regex_options(const Json& params) {
    re2::RE2::Options options;
    options.set_log_errors(false);
    options.set_case_sensitive(params.value("case_sensitive", true));
    options.set_max_mem(8 * 1024 * 1024);
    return options;
}
void check_regex(const re2::RE2& expression, const std::string& rewrite) {
    if (!expression.ok())
        throw Error("invalid_regex", "RE2: " + expression.error());
    if (expression.NumberOfCapturingGroups() > 16)
        throw Error("invalid_regex", "Regex limitada a 16 grupos de captura.");
    std::string error;
    if (!expression.CheckRewriteString(rewrite, &error))
        throw Error("invalid_regex", "Substituicao RE2 invalida: " + error);
}
} // namespace
void validate_regex_rule(const Json& params) {
    auto pattern = params.at("pattern").get<std::string>();
    auto rewrite = params.value("replacement", "");
    if (pattern.empty() || pattern.size() > 4096 || rewrite.size() > 4096)
        throw Error("invalid_regex", "Padrao e substituicao devem ter ate 4096 bytes; padrao nao vazio.");
    (void)wide(pattern);
    (void)wide(rewrite);
    auto limit = params.value("max_replacements", 256);
    if (limit < 1 || limit > 1024)
        throw Error("invalid_regex", "Limite de substituicoes deve estar entre 1 e 1024.");
    re2::RE2 expression(pattern, regex_options(params));
    check_regex(expression, rewrite);
}
std::string replace_regex(const std::string& input, const Json& params) {
    validate_regex_rule(params);
    auto rewrite = params.value("replacement", "");
    re2::RE2 expression(params.at("pattern").get<std::string>(), regex_options(params));
    std::array<absl::string_view, 17> matches;
    std::string output;
    size_t cursor = 0, search = 0;
    int count = 0;
    const auto limit = params.value("max_replacements", 256);
    while (search <= input.size() &&
           expression.Match(input, search, input.size(), re2::RE2::UNANCHORED, matches.data(),
                            expression.NumberOfCapturingGroups() + 1)) {
        if (++count > limit)
            throw Error("limit_exceeded", "Regex excedeu o numero autorizado de substituicoes.");
        auto begin = static_cast<size_t>(matches[0].data() - input.data());
        auto end = begin + matches[0].size();
        output.append(input, cursor, begin - cursor);
        std::string replacement;
        if (!expression.Rewrite(&replacement, rewrite, matches.data(),
                                expression.NumberOfCapturingGroups() + 1))
            throw Error("invalid_regex", "Falha na substituicao RE2.");
        output += replacement;
        if (output.size() > 131068)
            throw Error("limit_exceeded", "Regex excedeu o limite de saida.");
        cursor = end;
        if (!params.value("replace_all", true))
            break;
        search = end;
        if (begin == end) {
            if (search == input.size())
                break;
            ++search;
            while (search < input.size() && (static_cast<unsigned char>(input[search]) & 0xC0) == 0x80)
                ++search;
        }
    }
    output.append(input, cursor, input.size() - cursor);
    if (output.size() > 131068 || wide(output).size() > 32767)
        throw Error("limit_exceeded", "Regex excedeu o limite de saida.");
    return output;
}
} // namespace asno
