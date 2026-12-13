#include "asno.hpp"
#include <algorithm>
#include <cctype>
#include <map>
#include <numeric>
#include <set>

namespace asno {
namespace {
class Icu {
    HMODULE library_;
    template <class T> T load(const char* name) {
        auto result = GetProcAddress(library_, name);
        if (!result)
            throw Error("unicode_unavailable", std::string("ICU indisponivel: ") + name);
        return reinterpret_cast<T>(result);
    }

  public:
    const void*(__cdecl* nfc)(int32_t*);
    const void*(__cdecl* nfd)(int32_t*);
    const void*(__cdecl* nfkc)(int32_t*);
    const void*(__cdecl* nfkd)(int32_t*);
    int32_t(__cdecl* normalize)(const void*, const char16_t*, int32_t, char16_t*, int32_t, int32_t*);
    int32_t(__cdecl* lower)(char16_t*, int32_t, const char16_t*, int32_t, const char*, int32_t*);
    int32_t(__cdecl* upper)(char16_t*, int32_t, const char16_t*, int32_t, const char*, int32_t*);
    int8_t(__cdecl* category)(int32_t);
    int8_t(__cdecl* whitespace)(int32_t);
    void(__cdecl* version)(uint8_t*);
    void*(__cdecl* transliterator_open)(const char16_t*, int32_t, int32_t, const char16_t*, int32_t, void*,
                                        int32_t*);
    void(__cdecl* transliterator_apply)(const void*, char16_t*, int32_t*, int32_t, int32_t, int32_t*,
                                        int32_t*);
    void(__cdecl* transliterator_close)(void*);
    void*(__cdecl* break_open)(int32_t, const char*, const char16_t*, int32_t, int32_t*);
    int32_t(__cdecl* break_preceding)(void*, int32_t);
    int8_t(__cdecl* break_is_boundary)(void*, int32_t);
    void(__cdecl* break_close)(void*);
    Icu() {
        library_ = LoadLibraryExW(L"icu.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!library_)
            throw Error("unicode_unavailable", "Este build exige o ICU C do Windows 10 1903 ou posterior.");
        nfc = load<decltype(nfc)>("unorm2_getNFCInstance");
        nfd = load<decltype(nfd)>("unorm2_getNFDInstance");
        nfkc = load<decltype(nfkc)>("unorm2_getNFKCInstance");
        nfkd = load<decltype(nfkd)>("unorm2_getNFKDInstance");
        normalize = load<decltype(normalize)>("unorm2_normalize");
        lower = load<decltype(lower)>("u_strToLower");
        upper = load<decltype(upper)>("u_strToUpper");
        category = load<decltype(category)>("u_charType");
        whitespace = load<decltype(whitespace)>("u_isUWhiteSpace");
        version = load<decltype(version)>("u_getVersion");
        transliterator_open = load<decltype(transliterator_open)>("utrans_openU");
        transliterator_apply = load<decltype(transliterator_apply)>("utrans_transUChars");
        transliterator_close = load<decltype(transliterator_close)>("utrans_close");
        break_open = load<decltype(break_open)>("ubrk_open");
        break_preceding = load<decltype(break_preceding)>("ubrk_preceding");
        break_is_boundary = load<decltype(break_is_boundary)>("ubrk_isBoundary");
        break_close = load<decltype(break_close)>("ubrk_close");
    }
    ~Icu() {
        FreeLibrary(library_);
    }
};
Icu& icu() {
    static Icu instance;
    return instance;
}
std::wstring form(const std::wstring& value, const std::string& mode) {
    int32_t error = 0;
    auto& api = icu();
    const void* normalizer = mode == "NFD"    ? api.nfd(&error)
                             : mode == "NFKD" ? api.nfkd(&error)
                             : mode == "NFKC" ? api.nfkc(&error)
                                              : api.nfc(&error);
    if (error > 0)
        throw Error("unicode_error", "Falha ao inicializar normalizacao Unicode.");
    std::wstring output(value.size() * 4 + 64, L'\0');
    auto length = api.normalize(normalizer, reinterpret_cast<const char16_t*>(value.data()), value.size(),
                                reinterpret_cast<char16_t*>(output.data()), output.size(), &error);
    if (error > 0)
        throw Error("unicode_error", "Limite de normalizacao Unicode excedido.");
    output.resize(length);
    return output;
}
std::wstring case_map(const std::wstring& value, bool uppercase) {
    std::wstring output(value.size() * 4 + 64, L'\0');
    int32_t error = 0;
    auto fn = uppercase ? icu().upper : icu().lower;
    auto length = fn(reinterpret_cast<char16_t*>(output.data()), output.size(),
                     reinterpret_cast<const char16_t*>(value.data()), value.size(), "", &error);
    if (error > 0)
        throw Error("unicode_error", "Falha ao converter caixa.");
    output.resize(length);
    return output;
}
std::vector<char32_t> scalars(const std::wstring& value) {
    std::vector<char32_t> result;
    for (size_t i = 0; i < value.size(); ++i) {
        char32_t code = value[i];
        if (code >= 0xD800 && code <= 0xDBFF) {
            if (++i >= value.size() || value[i] < 0xDC00 || value[i] > 0xDFFF)
                throw Error("invalid_unicode", "Surrogate invalido.");
            code = 0x10000 + ((code - 0xD800) << 10) + value[i] - 0xDC00;
        } else if (code >= 0xDC00 && code <= 0xDFFF)
            throw Error("invalid_unicode", "Surrogate invalido.");
        result.push_back(code);
    }
    return result;
}
void append(std::wstring& value, char32_t scalar) {
    if (scalar <= 0xFFFF)
        value.push_back(static_cast<wchar_t>(scalar));
    else {
        scalar -= 0x10000;
        value.push_back(static_cast<wchar_t>(0xD800 + (scalar >> 10)));
        value.push_back(static_cast<wchar_t>(0xDC00 + (scalar & 0x3FF)));
    }
}
void keys(const Json& value, std::initializer_list<const char*> allowed, const std::string& where) {
    if (!value.is_object())
        throw Error("invalid_profile", where + " deve ser objeto.");
    for (const auto& [key, ignored] : value.items()) {
        if (std::find_if(allowed.begin(), allowed.end(), [&](const char* a) { return key == a; }) ==
            allowed.end())
            throw Error("invalid_profile", "Campo desconhecido: " + where + "." + key);
    }
}
void require_bool(const Json& value, const char* key) {
    if (value.contains(key) && !value[key].is_boolean())
        throw Error("invalid_profile", std::string(key) + " deve ser booleano.");
}
bool latin(char32_t code) {
    return (code >= U'A' && code <= U'z') || (code >= 0x00C0 && code <= 0x024F) ||
           (code >= 0x1E00 && code <= 0x1EFF);
}
std::wstring transform(std::wstring value, const Json& rule) {
    const auto id = rule.at("id").get<std::string>();
    const auto params = rule.value("params", Json::object());
    if (id == "transliterate") {
        auto name = params.value("mode", "latin_ascii") == "any_latin_ascii" ? u"Any-Latin; Latin-ASCII"
                                                                             : u"Latin-ASCII";
        int32_t error = 0;
        auto& api = icu();
        auto transliterator = api.transliterator_open(name, -1, 0, nullptr, 0, nullptr, &error);
        if (error > 0 || !transliterator)
            throw Error("unicode_error", "Transliteracao ICU indisponivel neste runtime.");
        auto release = std::unique_ptr<void, decltype(api.transliterator_close)>(transliterator,
                                                                                 api.transliterator_close);
        std::wstring output(32768, L'\0');
        if (value.size() >= output.size())
            throw Error("limit_exceeded", "Entrada de transliteracao excede o limite.");
        std::copy(value.begin(), value.end(), output.begin());
        int32_t length = static_cast<int32_t>(value.size()), limit = length;
        api.transliterator_apply(transliterator, reinterpret_cast<char16_t*>(output.data()), &length,
                                 static_cast<int32_t>(output.size()), 0, &limit, &error);
        if (error > 0 || length < 0 || length >= static_cast<int32_t>(output.size()))
            throw Error("limit_exceeded", "Saida de transliteracao excedeu o limite.");
        output.resize(length);
        return output;
    }
    if (id == "replace_regex")
        return wide(replace_regex(utf8(value), params));
    if (id == "unicode_normalize")
        return form(value, params.value("form", "NFC"));
    if (id == "lowercase" || id == "uppercase")
        return case_map(value, id == "uppercase");
    if (id == "strip_diacritics") {
        auto input = scalars(form(value, "NFD"));
        std::wstring output;
        bool latin_base = false;
        char32_t base = 0;
        for (auto code : input) {
            const auto category = icu().category(code);
            const bool mark = category == 6 || category == 7 || category == 8;
            if (mark && code == 0x0327 && (base == U'c' || base == U'C') &&
                params.value("preserve_cedilla", false)) {
                append(output, code);
                continue;
            }
            if (mark && (latin_base || params.value("policy", "latin") == "all"))
                continue;
            if (!mark) {
                latin_base = latin(code);
                base = code;
            }
            append(output, code);
        }
        return form(output, "NFC");
    }
    if (id == "cedilla_to_c") {
        std::wstring output;
        char32_t base = 0;
        for (auto code : scalars(form(value, "NFD"))) {
            auto type = icu().category(code);
            bool mark = type == 6 || type == 7 || type == 8;
            if (mark && code == 0x0327 && (base == U'c' || base == U'C'))
                continue;
            append(output, code);
            if (!mark)
                base = code;
        }
        return form(output, "NFC");
    }
    if (id == "underscores") {
        auto action = params.value("action", "preserve");
        std::wstring output;
        for (auto code : scalars(value)) {
            if (code != U'_' || action == "preserve")
                append(output, code);
            else if (action == "hyphen")
                output += L'-';
            else if (action == "space")
                output += L' ';
        }
        return output;
    }
    if (id == "special_characters") {
        auto action = params.value("action", "preserve");
        if (action == "preserve")
            return value;
        auto allowed_scalars = scalars(wide(params.value("preserve", "._-")));
        std::set<char32_t> allowed(allowed_scalars.begin(), allowed_scalars.end());
        auto replacement = wide(params.value("separator", "-"));
        std::wstring output;
        for (auto code : scalars(value)) {
            auto type = icu().category(code);
            bool ordinary = (type >= 1 && type <= 11) || icu().whitespace(code) || allowed.contains(code);
            if (ordinary)
                append(output, code);
            else if (action == "space")
                output += L' ';
            else if (action == "separator")
                output += replacement;
        }
        return output;
    }
    if (id == "non_ascii") {
        auto action = params.value("action", "preserve");
        std::wstring output;
        auto separator = wide(params.value("separator", "-"));
        for (auto code : scalars(value)) {
            if (code <= 0x7F || action == "preserve")
                append(output, code);
            else if (action == "separator")
                output += separator;
        }
        return output;
    }
    if (id == "remove_whitespace") {
        std::wstring output;
        for (auto code : scalars(value))
            if (!icu().whitespace(code))
                append(output, code);
        return output;
    }
    if (id == "unify_separators") {
        auto separator = wide(params.value("separator", "-"));
        for (auto& ch : value)
            if (ch == L'-' || ch == L'_')
                ch = separator[0];
        return value;
    }
    if (id == "replace_literal") {
        auto from = wide(params.at("from").get<std::string>()), to = wide(params.at("to").get<std::string>());
        size_t cursor = 0;
        while ((cursor = value.find(from, cursor)) != std::wstring::npos) {
            value.replace(cursor, from.size(), to);
            cursor += to.size();
            if (value.size() > 32767)
                throw Error("limit_exceeded", "Regra excedeu limite de saida.");
        }
        return value;
    }
    if (id == "punctuation") {
        std::wstring output;
        for (auto code : scalars(value)) {
            // pt-readable-v1: remove ! and ?, replace remaining punctuation/symbols by space,
            // preserve dots, hyphens, underscores, letters, marks, numbers and Unicode spaces.
            const auto type = icu().category(code);
            if (code == U'!' || code == U'?')
                continue;
            if (code == U'.' || code == U'-' || code == U'_' || type <= 11 || icu().whitespace(code))
                append(output, code);
            else
                output.push_back(L' ');
        }
        return output;
    }
    auto separator = wide(params.value("separator", "-"));
    if (id == "collapse_whitespace") {
        std::wstring output;
        bool space = false;
        for (auto code : scalars(value)) {
            if (icu().whitespace(code)) {
                if (!space)
                    output.push_back(L' ');
                space = true;
            } else {
                append(output, code);
                space = false;
            }
        }
        return output;
    }
    if (id == "trim_whitespace") {
        while (!value.empty() && icu().whitespace(value.front()))
            value.erase(value.begin());
        while (!value.empty() && icu().whitespace(value.back()))
            value.pop_back();
        return value;
    }
    if (id == "spaces_to_separator") {
        std::wstring output;
        for (auto code : scalars(value)) {
            if (icu().whitespace(code))
                output += separator;
            else
                append(output, code);
        }
        return output;
    }
    if (id == "collapse_separator") {
        std::wstring output;
        for (auto ch : value)
            if (output.empty() || ch != separator[0] || output.back() != ch)
                output.push_back(ch);
        return output;
    }
    if (id == "trim_separator") {
        while (!value.empty() && value.front() == separator[0])
            value.erase(value.begin());
        while (!value.empty() && value.back() == separator[0])
            value.pop_back();
        return value;
    }
    throw Error("unsupported_rule", "Regra ainda nao implementada: " + id);
}
} // namespace
Json builtin_profile() {
    return Json::parse(R"json({
      "schema_version":1,"id":"portugues-legivel","revision":1,"name":"Portugues legivel","description":"Normaliza nomes com previa e recuperacao.",
      "scope":{"files":true,"directories":true,"rename_selected_directories":false,"include_directory_contents":true,"recursive":true,"combine_selected_roots":false,"follow_reparse_points":false},
      "normalization":{"order_mode":"manual","source_preset":{"id":"pt-readable","version":1},"extension_policy":"preserve_lowercase","unknown_character_policy":"preserve","rules":[
        {"id":"strip_diacritics","params":{"policy":"latin"}}, {"id":"lowercase","params":{"locale":"invariant"}},
        {"id":"punctuation","params":{"policy":"pt-readable-v1"}}, {"id":"collapse_whitespace","params":{}},
        {"id":"trim_whitespace","params":{}},{"id":"spaces_to_separator","params":{"separator":"-"}},
        {"id":"collapse_separator","params":{"separator":"-"}},{"id":"trim_separator","params":{"separator":"-"}},
        {"id":"unicode_normalize","params":{"form":"NFC"}}]},
      "conflicts":{"same_destination":"preserve_all_with_suffix","compare_exact_on_collision":true,"same_stem_different_extensions":false,"directory_collision":"suffix_directory","suffix":{"kind":"short_hash","initial_hex_length":10,"expand_on_collision":true,"append_similarity":false}},
      "duplicates":{"enabled":false,"scope":"selected_tree","include_different_extensions":false,"verify_byte_for_byte":true,"require_metadata_compatibility":true,"action":"suggest","keeper_policy":"protected_then_preferred_root_then_stable_path"},
      "similarity":{"names":{"enabled":false,"metric":"normalized_levenshtein","threshold":0.9,"preserve_numeric_tokens":true},"content":{"enabled":false,"comparators":[]}},
      "cleanup":{"enabled":false,"match_target":"original_filename","case_sensitive":false,"comparison_normalization":"NFC","unwanted_extensions":[".tmp"],"unwanted_substrings":[],"protected_substrings":[],"protected_paths":[],"protect_from_deduplication":true,"action":"quarantine"},
      "execution":{"mode":"preview_then_confirm","permanent_delete":false,"on_error":"stop_dependent_operations","quarantine":{"enabled":true,"require_same_volume":true,"automatic_purge":false}},
      "report":{"enabled":true,"format":"txt","verbosity":"decisions","destination":"selection_locations","include_content_snippets":false}
    })json");
}
Json resolved_rules(const Json& profile) {
    const auto& settings = profile.at("normalization");
    auto rules = Json::array();
    for (const auto& rule : settings.at("rules"))
        if (rule.value("enabled", true))
            rules.push_back(rule);
    if (settings.value("order_mode", "manual") == "manual")
        return rules;
    const auto explicit_order = settings.value("explicit_order", Json::array());
    if (!explicit_order.is_array() || explicit_order.size() > 64)
        throw Error("invalid_profile", "explicit_order deve ser uma lista de ate 64 IDs.");
    std::map<std::string, size_t> positions;
    for (size_t index = 0; index < rules.size(); ++index) {
        auto id = rules[index].value("key", rules[index].at("id").get<std::string>());
        if (!positions.emplace(id, index).second)
            throw Error(
                "invalid_profile",
                "Referencias repetidas no modo assistido; defina key unica para cada instancia da regra.");
    }
    std::vector<std::set<size_t>> edges(rules.size());
    std::vector<size_t> degree(rules.size(), 0);
    for (const auto& id : explicit_order)
        if (!id.is_string() || !positions.contains(id.get<std::string>()))
            throw Error("invalid_profile", "explicit_order referencia regra desconhecida ou desativada.");
    for (size_t index = 1; index < explicit_order.size(); ++index) {
        size_t from = positions.at(explicit_order[index - 1]), to = positions.at(explicit_order[index]);
        if (edges[from].insert(to).second)
            ++degree[to];
    }
    Json output = Json::array();
    std::set<size_t> done;
    while (output.size() < rules.size()) {
        size_t selected = rules.size(), best = SIZE_MAX;
        for (size_t index = 0; index < rules.size(); ++index)
            if (!degree[index] && !done.contains(index)) {
                auto id = rules[index].at("id").get<std::string>();
                auto preference =
                    static_cast<size_t>(rule_order_rank(id) < 90 ? rule_order_rank(id) : 100 + index);
                if (preference < best) {
                    best = preference;
                    selected = index;
                }
            }
        if (selected == rules.size())
            throw Error("invalid_profile", "Ciclo na ordem explicita de regras.");
        done.insert(selected);
        output.push_back(rules[selected]);
        for (auto next : edges[selected])
            --degree[next];
    }
    return output;
}
void validate_profile(const Json& p) {
    keys(p,
         {"schema_version", "id", "revision", "name", "description", "scope", "normalization", "conflicts",
          "duplicates", "similarity", "cleanup", "execution", "report"},
         "profile");
    for (const auto* required : {"schema_version", "id", "revision", "name", "scope", "normalization",
                                 "conflicts", "duplicates", "similarity", "cleanup", "execution", "report"})
        if (!p.contains(required))
            throw Error("invalid_profile", std::string("Campo obrigatorio: ") + required);
    if (p.at("schema_version") != 1)
        throw Error("unsupported_schema", "Schema de perfil nao suportado.");
    if (!p["id"].is_string() || p["id"].get<std::string>().empty() || !p["name"].is_string() ||
        !p["revision"].is_number_integer() || p["revision"].get<int>() < 1)
        throw Error("invalid_profile", "Identificacao/revisao invalida.");
    const auto& s = p.at("scope");
    keys(s,
         {"files", "directories", "rename_selected_directories", "include_directory_contents", "recursive",
          "combine_selected_roots", "follow_reparse_points"},
         "scope");
    for (auto key : {"files", "directories", "rename_selected_directories", "include_directory_contents",
                     "recursive", "combine_selected_roots", "follow_reparse_points"})
        require_bool(s, key);
    if (s.value("follow_reparse_points", false))
        throw Error("unsupported_capability", "Seguir reparse points nao esta habilitado neste build.");
    const auto& n = p.at("normalization");
    keys(n,
         {"order_mode", "source_preset", "extension_policy", "unknown_character_policy", "rules",
          "explicit_order", "long_name_policy"},
         "normalization");
    if (n.value("order_mode", "manual") != "manual" && n.value("order_mode", "manual") != "assisted")
        throw Error("invalid_profile", "Modo de ordem invalido.");
    if (n.value("order_mode", "manual") == "manual" && n.contains("explicit_order") &&
        !n["explicit_order"].empty())
        throw Error("invalid_profile", "explicit_order so se aplica ao modo assisted.");
    if (n.contains("source_preset")) {
        keys(n["source_preset"], {"id", "version"}, "source_preset");
        if (n["source_preset"].value("id", "pt-readable") != "pt-readable" ||
            n["source_preset"].value("version", 1) != 1)
            throw Error("unsupported_profile", "Versao do preset nao suportada.");
    }
    if (n.value("unknown_character_policy", "preserve") != "preserve")
        throw Error("unsupported_capability", "Transliteracao ASCII estrita ainda nao implementada.");
    auto extension = n.value("extension_policy", "preserve_lowercase");
    if (!std::set<std::string>{"block", "truncate_graphemes"}.contains(n.value("long_name_policy", "block")))
        throw Error("invalid_profile", "Politica de nome longo invalida.");
    if (extension != "preserve" && extension != "preserve_lowercase" && extension != "preserve_uppercase")
        throw Error("invalid_profile", "Politica de extensao invalida.");
    if (!n.at("rules").is_array() || n["rules"].size() > 64)
        throw Error("invalid_profile", "Lista de regras invalida.");
    const std::set<std::string> available = {
        "strip_diacritics",    "lowercase",          "uppercase",           "punctuation",
        "collapse_whitespace", "trim_whitespace",    "spaces_to_separator", "collapse_separator",
        "trim_separator",      "unicode_normalize",  "replace_literal",     "cedilla_to_c",
        "underscores",         "special_characters", "non_ascii",           "remove_whitespace",
        "unify_separators",    "transliterate",      "replace_regex"};
    for (const auto& rule : n.at("rules")) {
        keys(rule, {"id", "params", "key", "enabled"}, "rule");
        require_bool(rule, "enabled");
        if (rule.contains("key") && (!rule["key"].is_string() || rule["key"].get<std::string>().empty() ||
                                     rule["key"].get<std::string>().size() > 128))
            throw Error("invalid_profile",
                        "key deve ser identificador de instancia nao vazio, com ate 128 bytes.");
        auto id = rule.at("id").get<std::string>();
        if (!available.contains(id))
            throw Error("unsupported_rule", "Regra ainda nao suportada: " + id);
        auto params = rule.value("params", Json::object());
        if (id == "transliterate") {
            keys(params, {"mode"}, id);
            if (!std::set<std::string>{"latin_ascii", "any_latin_ascii"}.contains(
                    params.value("mode", "latin_ascii")))
                throw Error("invalid_profile", "Modo de transliteracao invalido.");
        } else if (id == "replace_regex") {
            keys(params, {"pattern", "replacement", "case_sensitive", "replace_all", "max_replacements"}, id);
            require_bool(params, "case_sensitive");
            require_bool(params, "replace_all");
            validate_regex_rule(params);
        } else if (id == "unicode_normalize") {
            keys(params, {"form"}, id);
            if (!std::set<std::string>{"NFC", "NFD", "NFKC", "NFKD"}.contains(params.value("form", "NFC")))
                throw Error("invalid_profile", "Forma Unicode invalida.");
        } else if (id == "strip_diacritics" || id == "punctuation") {
            if (id == "strip_diacritics") {
                keys(params, {"policy", "preserve_cedilla"}, id);
                require_bool(params, "preserve_cedilla");
            } else
                keys(params, {"policy"}, id);
            auto policy = params.value("policy", id == "punctuation" ? "pt-readable-v1" : "latin");
            if ((id == "punctuation" && policy != "pt-readable-v1") ||
                (id == "strip_diacritics" && policy != "latin" && policy != "all"))
                throw Error("invalid_profile", "Politica de regra invalida.");
        } else if (id == "underscores") {
            keys(params, {"action"}, id);
            if (!std::set<std::string>{"preserve", "hyphen", "space", "remove"}.contains(
                    params.value("action", "preserve")))
                throw Error("invalid_profile", "Politica de underscore invalida.");
        } else if (id == "special_characters" || id == "non_ascii") {
            if (id == "special_characters")
                keys(params, {"action", "preserve", "separator"}, id);
            else
                keys(params, {"action", "separator"}, id);
            auto action = params.value("action", "preserve");
            if (!std::set<std::string>{"preserve", "remove", "separator", "space"}.contains(action) ||
                (id == "non_ascii" && action == "space"))
                throw Error("invalid_profile", "Acao de caracteres invalida.");
            auto allowed = params.value("preserve", "._-");
            if (allowed.size() > 1024 || allowed.find_first_of("<>:\"/\\|?*") != std::string::npos ||
                std::any_of(allowed.begin(), allowed.end(), [](unsigned char ch) { return ch < 32; }))
                throw Error("invalid_profile", "Lista de caracteres preservados invalida.");
            auto separator = params.value("separator", "-");
            if (separator != "-" && separator != "_")
                throw Error("invalid_profile", "Separador deve ser - ou _.");
        } else if (id == "lowercase" || id == "uppercase") {
            keys(params, {"locale"}, id);
            if (params.value("locale", "invariant") != "invariant")
                throw Error("unsupported_capability", "Apenas caixa invariavel suportada.");
        } else if (id == "replace_literal") {
            keys(params, {"from", "to"}, id);
            auto from = params.at("from").get<std::string>(), to = params.at("to").get<std::string>();
            if (from.empty() || from.size() > 1024 || to.size() > 1024 ||
                to.find_first_of("\\/:") != std::string::npos)
                throw Error("invalid_profile", "Substituicao literal insegura ou vazia.");
        } else if (id.find("separator") != std::string::npos) {
            keys(params, {"separator"}, id);
            auto separator = params.value("separator", "-");
            if (separator != "-" && separator != "_")
                throw Error("invalid_profile", "Separador deve ser - ou _ neste build.");
        } else
            keys(params, {}, id);
    }
    const auto& c = p.at("conflicts");
    keys(c,
         {"same_destination", "compare_exact_on_collision", "same_stem_different_extensions",
          "directory_collision", "suffix"},
         "conflicts");
    if (c.value("same_destination", "preserve_all_with_suffix") != "preserve_all_with_suffix" ||
        c.value("directory_collision", "suffix_directory") != "suffix_directory")
        throw Error("unsupported_capability", "Politica de colisao nao implementada.");
    require_bool(c, "compare_exact_on_collision");
    require_bool(c, "same_stem_different_extensions");
    keys(c.at("suffix"), {"kind", "initial_hex_length", "expand_on_collision", "append_similarity"},
         "suffix");
    auto length = c["suffix"].value("initial_hex_length", 10);
    if (length < 6 || length > 64 || c["suffix"].value("kind", "short_hash") != "short_hash" ||
        !c["suffix"].value("expand_on_collision", true))
        throw Error("invalid_profile", "Sufixo invalido.");
    if (c["suffix"].value("append_similarity", false) &&
        !p["similarity"].at("content").value("enabled", false))
        throw Error("invalid_profile",
                    "Para incluir percentual no nome, ative explicitamente a comparacao de conteudo de "
                    "texto. Arquivos sem comparador nao recebem percentual.");
    const auto& d = p.at("duplicates");
    keys(d,
         {"enabled", "scope", "include_different_extensions", "verify_byte_for_byte",
          "require_metadata_compatibility", "action", "keeper_policy", "preferred_paths"},
         "duplicates");
    for (auto key : {"enabled", "include_different_extensions", "verify_byte_for_byte",
                     "require_metadata_compatibility"})
        require_bool(d, key);
    if (!d.value("verify_byte_for_byte", true) || !d.value("require_metadata_compatibility", true))
        throw Error("unsafe_profile", "Verificacao integral e metadados sao obrigatorios.");
    if (!std::set<std::string>{"selected_tree", "same_directory"}.contains(
            d.value("scope", "selected_tree")) ||
        !std::set<std::string>{"protected_then_preferred_root_then_stable_path", "oldest_modified",
                               "newest_modified", "shortest_path"}
             .contains(d.value("keeper_policy", "protected_then_preferred_root_then_stable_path")))
        throw Error("unsupported_capability", "Politica de duplicatas nao implementada.");
    if (d.contains("preferred_paths")) {
        if (!d["preferred_paths"].is_array() || d["preferred_paths"].size() > 100)
            throw Error("invalid_profile", "Caminhos preferidos invalidos.");
        for (const auto& path : d["preferred_paths"]) {
            if (!path.is_string() || path.get<std::string>().empty() ||
                !native_path(path.get<std::string>()).is_absolute())
                throw Error("invalid_profile", "Caminhos preferidos devem ser absolutos.");
            (void)absolute_path(native_path(path.get<std::string>()));
        }
    }
    if (d.value("action", "suggest") != "suggest" && d.value("action", "suggest") != "quarantine")
        throw Error("unsafe_profile", "Duplicatas aceitam apenas suggest ou quarantine.");
    keys(p.at("similarity"), {"names", "content"}, "similarity");
    const auto& names = p["similarity"].at("names");
    keys(names, {"enabled", "metric", "threshold", "preserve_numeric_tokens", "comparison_target"},
         "similarity.names");
    if (!std::set<std::string>{"filename", "stem", "relative_path"}.contains(
            names.value("comparison_target", "filename")))
        throw Error("invalid_profile", "Alvo de similaridade de nomes invalido.");
    require_bool(names, "enabled");
    require_bool(names, "preserve_numeric_tokens");
    if (names.value("metric", "normalized_levenshtein") != "normalized_levenshtein" ||
        names.value("threshold", 0.9) < 0 || names.value("threshold", 0.9) > 1)
        throw Error("invalid_profile", "Metrica/limiar invalido.");
    keys(p["similarity"].at("content"), {"enabled", "comparators", "threshold"}, "similarity.content");
    const auto& content = p["similarity"]["content"];
    require_bool(content, "enabled");
    if (!content.at("comparators").is_array() || content.at("comparators").size() > 1)
        throw Error("invalid_profile", "Comparadores de texto invalidos.");
    for (const auto& comparator : content.at("comparators"))
        if (comparator != "utf8_line_jaccard_v1")
            throw Error("unsupported_capability", "Comparador ainda nao implementado.");
    if (content.value("enabled", false) && content.at("comparators").empty())
        throw Error("invalid_profile", "Escolha utf8_line_jaccard_v1 para comparar texto.");
    if (content.value("threshold", 0.8) < 0 || content.value("threshold", 0.8) > 1)
        throw Error("invalid_profile", "Limiar de conteudo invalido.");
    const auto& clean = p.at("cleanup");
    keys(clean,
         {"enabled", "match_target", "case_sensitive", "comparison_normalization", "unwanted_extensions",
          "unwanted_substrings", "protected_substrings", "protected_paths", "protect_from_deduplication",
          "action"},
         "cleanup");
    for (auto key : {"enabled", "case_sensitive", "protect_from_deduplication"})
        require_bool(clean, key);
    if (clean.value("match_target", "original_filename") != "original_filename" ||
        clean.value("comparison_normalization", "NFC") != "NFC" ||
        clean.value("action", "quarantine") != "quarantine")
        throw Error("unsupported_capability", "Politica de limpeza nao suportada.");
    for (auto key :
         {"unwanted_extensions", "unwanted_substrings", "protected_substrings", "protected_paths"}) {
        if (clean.contains(key) && (!clean[key].is_array() || clean[key].size() > 1000))
            throw Error("invalid_profile", "Lista invalida.");
        for (const auto& value : clean.value(key, Json::array()))
            if (!value.is_string() || value.get<std::string>().empty() ||
                value.get<std::string>().size() > 4096)
                throw Error("invalid_profile", "Elemento de lista invalido.");
    }
    const auto& execution = p.at("execution");
    keys(execution, {"mode", "permanent_delete", "on_error", "quarantine"}, "execution");
    if (execution.value("mode", "preview_then_confirm") != "preview_then_confirm" ||
        execution.value("permanent_delete", false))
        throw Error("unsafe_profile", "Este build exige previa e nao permite exclusao permanente.");
    if (execution.value("on_error", "stop_dependent_operations") != "stop_dependent_operations")
        throw Error("unsupported_capability", "Politica de falha nao implementada.");
    keys(execution.at("quarantine"), {"enabled", "require_same_volume", "automatic_purge"}, "quarantine");
    if (!execution["quarantine"].value("require_same_volume", true) ||
        execution["quarantine"].value("automatic_purge", false))
        throw Error("unsafe_profile", "Quarentena exige mesmo volume, sem purga automatica.");
    if ((d.value("action", "suggest") == "quarantine" || clean.value("enabled", false)) &&
        !execution["quarantine"].value("enabled", true))
        throw Error("invalid_profile", "Habilite quarentena para regras de descarte.");
    const auto& report = p.at("report");
    keys(report, {"enabled", "format", "verbosity", "destination", "include_content_snippets"}, "report");
    require_bool(report, "enabled");
    if (report.value("format", "txt") != "txt" ||
        report.value("destination", "selection_locations") != "selection_locations" ||
        report.value("include_content_snippets", false))
        throw Error("unsupported_capability", "Relatorio aceita TXT local sem trechos de conteudo.");
    if (!std::set<std::string>{"summary", "decisions", "trace", "diagnostic"}.contains(
            report.value("verbosity", "decisions")))
        throw Error("invalid_profile", "Verbosidade invalida.");
    (void)resolved_rules(p);
}
NameResult normalize(const std::string& name, bool directory, const Json& profile) {
    NameResult result;
    auto original = wide(name);
    if (original.size() > 32767)
        throw Error("limit_exceeded", "Nome de entrada excede 32767 unidades UTF-16.");
    auto base = original;
    std::wstring extension;
    if (!directory) {
        auto dot = base.find_last_of(L'.');
        if (dot != std::wstring::npos && dot > 0) {
            extension = base.substr(dot);
            base.resize(dot);
        }
        auto lower = case_map(original, false);
        for (const auto& compound :
             {std::wstring(L".tar.gz"), std::wstring(L".tar.bz2"), std::wstring(L".tar.xz")})
            if (lower.size() > compound.size() && lower.ends_with(compound)) {
                base = original.substr(0, original.size() - compound.size());
                extension = original.substr(base.size());
                break;
            }
    }
    for (const auto& rule : resolved_rules(profile)) {
        auto next = transform(base, rule);
        result.trace.push_back({rule.at("id"), utf8(base), utf8(next)});
        base = std::move(next);
    }
    if (profile["normalization"].value("extension_policy", "preserve_lowercase") == "preserve_lowercase")
        extension = case_map(extension, false);
    else if (profile["normalization"].value("extension_policy", "preserve_lowercase") == "preserve_uppercase")
        extension = case_map(extension, true);
    auto output = base + extension;
    auto valid = output;
    for (auto& ch : valid)
        if (ch < 32 || std::wstring(L"<>:\"/\\|?*").find(ch) != std::wstring::npos)
            ch = L'-';
    while (!valid.empty() && (valid.back() == L'.' || valid.back() == L' '))
        valid.pop_back();
    auto stem = case_map(valid.substr(0, valid.find(L'.')), true);
    static const std::set<std::wstring> reserved = {
        L"CON",  L"PRN",  L"AUX",  L"NUL",  L"COM1", L"COM2", L"COM3", L"COM4", L"COM5", L"COM6",
        L"COM7", L"COM8", L"COM9", L"LPT1", L"LPT2", L"LPT3", L"LPT4", L"LPT5", L"LPT6", L"LPT7",
        L"LPT8", L"LPT9", L"COM¹", L"COM²", L"COM³", L"LPT¹", L"LPT²", L"LPT³"};
    if (reserved.contains(stem))
        valid = L"arquivo-" + valid;
    if (valid.empty() || valid == L"." || valid == L"..")
        valid = L"arquivo-" + wide(sha256(name).substr(0, 10));
    if (valid.size() > 255) {
        if (profile["normalization"].value("long_name_policy", "block") != "truncate_graphemes")
            throw Error("name_too_long", "Nome excede 255 unidades UTF-16; requer revisao.");
        auto repaired_extension = directory ? std::wstring() : extension;
        for (auto& ch : repaired_extension)
            if (ch < 32 || std::wstring(L"<>:\"/\\|?*").find(ch) != std::wstring::npos)
                ch = L'-';
        if (!valid.ends_with(repaired_extension))
            repaired_extension.clear();
        auto short_name = fit_component(utf8(valid.substr(0, valid.size() - repaired_extension.size())),
                                        utf8(repaired_extension), "-n-" + sha256(utf8(valid)).substr(0, 10));
        result.trace.push_back({"truncate_graphemes", utf8(valid), short_name});
        result.warnings.push_back(
            "Nome reduzido em limite de grafema; extensao preservada e identificador acrescentado.");
        valid = wide(short_name);
    }
    if (valid != output) {
        result.trace.push_back({"windows_safety_repair", utf8(output), utf8(valid)});
        result.warnings.push_back("Reparo de validade Windows apresentado na previa.");
    }
    result.name = utf8(valid);
    // No hidden cosmetic cleanup: detect non-idempotence separately at the planner boundary.
    return result;
}
double name_similarity(const std::string& a, const std::string& b) {
    auto left = scalars(form(case_map(wide(a), false), "NFC")),
         right = scalars(form(case_map(wide(b), false), "NFC"));
    if (left.empty() && right.empty())
        return 1;
    std::vector<size_t> row(right.size() + 1), next(right.size() + 1);
    std::iota(row.begin(), row.end(), 0);
    for (size_t i = 0; i < left.size(); ++i) {
        next[0] = i + 1;
        for (size_t j = 0; j < right.size(); ++j)
            next[j + 1] = std::min({next[j] + 1, row[j + 1] + 1, row[j] + (left[i] != right[j])});
        row.swap(next);
    }
    return 1.0 - static_cast<double>(row.back()) / std::max(left.size(), right.size());
}
bool different_numeric_tokens(const std::string& a, const std::string& b) {
    auto tokens = [](const std::string& value) {
        std::vector<std::string> output;
        std::string token;
        for (unsigned char ch : value) {
            if (std::isdigit(ch))
                token += ch;
            else if (!token.empty()) {
                output.push_back(token);
                token.clear();
            }
        }
        if (!token.empty())
            output.push_back(token);
        return output;
    };
    return tokens(a) != tokens(b);
}
std::string unicode_version() {
    uint8_t version[4]{};
    icu().version(version);
    return std::to_string(version[0]) + "." + std::to_string(version[1]) + "." + std::to_string(version[2]) +
           "." + std::to_string(version[3]);
}
std::wstring grapheme_prefix(const std::wstring& value, size_t maximum_units) {
    if (value.size() <= maximum_units)
        return value;
    if (value.size() > 32767)
        throw Error("limit_exceeded", "Texto excede o limite de segmentacao Unicode.");
    auto& api = icu();
    int32_t error = 0;
    auto iterator =
        api.break_open(0, "", reinterpret_cast<const char16_t*>(value.data()), value.size(), &error);
    if (error > 0 || !iterator)
        throw Error("unicode_error", "Falha ao segmentar grafemas.");
    auto release = std::unique_ptr<void, decltype(api.break_close)>(iterator, api.break_close);
    int32_t boundary = static_cast<int32_t>(maximum_units);
    if (!api.break_is_boundary(iterator, boundary))
        boundary = api.break_preceding(iterator, boundary);
    return boundary > 0 ? value.substr(0, boundary) : std::wstring();
}
std::string fit_component(const std::string& base, const std::string& extension,
                          const std::string& distinguishing_suffix, size_t maximum_units) {
    auto tail = wide(distinguishing_suffix + extension);
    if (maximum_units > 255 || tail.size() >= maximum_units)
        throw Error("name_too_long", "Extensao e identificador nao cabem no componente.");
    auto prefix = grapheme_prefix(wide(base), maximum_units - tail.size());
    if (prefix.empty())
        throw Error("name_too_long", "Nenhum grafema completo cabe antes da extensao e do identificador.");
    while (!prefix.empty() && (prefix.back() == L' ' || prefix.back() == L'.'))
        prefix.pop_back();
    if (prefix.empty())
        throw Error("name_too_long", "Nome-base vazio apos reducao segura.");
    return utf8(prefix + tail);
}
std::string comparison_text(const std::string& text, bool sensitive) {
    return utf8(form(sensitive ? wide(text) : case_map(wide(text), false), "NFC"));
}
} // namespace asno
