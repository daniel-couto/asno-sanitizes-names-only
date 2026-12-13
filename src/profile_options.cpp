#include "asno.hpp"
#include <algorithm>
#include <map>
#include <set>

namespace asno {
int rule_order_rank(const std::string& id) {
    static const std::vector<std::string> order = {
        "strip_diacritics",    "cedilla_to_c",        "transliterate",      "lowercase",
        "uppercase",           "punctuation",         "special_characters", "non_ascii",
        "underscores",         "collapse_whitespace", "trim_whitespace",    "remove_whitespace",
        "spaces_to_separator", "unify_separators",    "collapse_separator", "trim_separator",
        "unicode_normalize"};
    auto found = std::find(order.begin(), order.end(), id);
    return found == order.end() ? 90 : static_cast<int>(found - order.begin());
}
std::string rule_label(const Json& rule) {
    static const std::map<std::string, std::string> labels = {
        {"strip_diacritics", "Remover acentos"},
        {"cedilla_to_c", "Converter cedilha em c"},
        {"lowercase", "Minusculas"},
        {"uppercase", "Maiusculas"},
        {"punctuation", "Pontuacao: preset original"},
        {"special_characters", "Simbolos e pontuacao"},
        {"non_ascii", "Caracteres fora de ASCII"},
        {"underscores", "Tratar underscore (_)"},
        {"collapse_whitespace", "Reduzir espacos repetidos"},
        {"trim_whitespace", "Aparar espacos"},
        {"remove_whitespace", "Remover espacos"},
        {"spaces_to_separator", "Trocar espacos por separador"},
        {"unify_separators", "Unificar hifens e underscores"},
        {"collapse_separator", "Reduzir separador repetido"},
        {"trim_separator", "Aparar separador"},
        {"unicode_normalize", "Normalizar Unicode"},
        {"replace_literal", "Substituicao literal"},
        {"replace_regex", "Substituicao RE2"},
        {"transliterate", "Transliteracao ICU"}};
    const auto id = rule.at("id").get<std::string>();
    auto found = labels.find(id);
    std::string text = found == labels.end() ? id : found->second;
    if (rule.contains("key"))
        text += " [" + rule.at("key").get<std::string>() + "]";
    if (rule.contains("params") && !rule["params"].empty())
        text += " " + rule["params"].dump();
    return text;
}
Json normalization_options(const Json& profile) {
    Json out = {{"case", "preserve"},
                {"accents", "preserve"},
                {"cedilla", "preserve"},
                {"spaces", "preserve"},
                {"underscores", "preserve"},
                {"special", "preserve"},
                {"whitelist", "._-"},
                {"non_ascii", "preserve"},
                {"separator", "-"},
                {"collapse_spaces", false},
                {"trim_spaces", false},
                {"collapse_hyphens", false},
                {"collapse_underscores", false},
                {"trim_separators", false},
                {"unify_separators", false},
                {"extension", profile["normalization"].value("extension_policy", "preserve_lowercase")},
                {"unicode", "preserve"}};
    out["transliteration"] = "preserve";
    out["long_names"] = profile["normalization"].value("long_name_policy", "block");
    const auto rules = resolved_rules(profile);
    for (const auto& rule : rules) {
        auto id = rule.at("id").get<std::string>();
        auto p = rule.value("params", Json::object());
        if (id == "transliterate")
            out["transliteration"] = p.value("mode", "latin_ascii");
        else if (id == "lowercase")
            out["case"] = "lowercase";
        else if (id == "uppercase")
            out["case"] = "uppercase";
        else if (id == "strip_diacritics") {
            out["accents"] = p.value("policy", "latin");
            out["cedilla"] = p.value("preserve_cedilla", false) ? "preserve" : "convert";
        } else if (id == "cedilla_to_c")
            out["cedilla"] = "convert";
        else if (id == "punctuation")
            out["special"] = "legacy";
        else if (id == "special_characters") {
            out["special"] = p.value("action", "preserve");
            out["whitelist"] = p.value("preserve", "._-");
        } else if (id == "non_ascii")
            out["non_ascii"] = p.value("action", "preserve");
        else if (id == "underscores")
            out["underscores"] = p.value("action", "preserve");
        else if (id == "collapse_whitespace")
            out["collapse_spaces"] = true;
        else if (id == "trim_whitespace")
            out["trim_spaces"] = true;
        else if (id == "remove_whitespace")
            out["spaces"] = "remove";
        else if (id == "spaces_to_separator") {
            out["spaces"] = p.value("separator", "-") == "_" ? "underscore" : "hyphen";
            out["separator"] = p.value("separator", "-");
        } else if (id == "collapse_separator")
            out[p.value("separator", "-") == "_" ? "collapse_underscores" : "collapse_hyphens"] = true;
        else if (id == "trim_separator")
            out["trim_separators"] = true;
        else if (id == "unify_separators") {
            out["unify_separators"] = true;
            out["separator"] = p.value("separator", "-");
        } else if (id == "unicode_normalize")
            out["unicode"] = p.value("form", "NFC");
    }
    return out;
}
Json with_normalization_options(const Json& profile, const Json& options) {
    auto before = normalization_options(profile);
    auto result = profile;
    if (!options.is_object())
        throw Error("invalid_options", "Opcoes de nomes devem ser um objeto.");
    for (const auto& [key, value] : options.items())
        if (!before.contains(key))
            throw Error("invalid_options", "Opcao de nomes desconhecida: " + key);
    auto value = [&](const char* key) -> Json {
        return options.contains(key) ? options.at(key) : before.at(key);
    };
    auto changed = [&](std::initializer_list<const char*> keys) {
        for (auto key : keys)
            if (value(key) != before.at(key))
                return true;
        return false;
    };
    bool any_change = false;
    for (const auto& [key, item] : options.items())
        if (item != before.at(key))
            any_change = true;
    if (!any_change)
        return profile;
    if (result["normalization"].value("order_mode", "manual") == "assisted") {
        result["normalization"]["rules"] = resolved_rules(profile);
        for (const auto& rule : profile["normalization"]["rules"])
            if (!rule.value("enabled", true))
                result["normalization"]["rules"].push_back(rule);
        result["normalization"]["order_mode"] = "manual";
        result["normalization"].erase("explicit_order");
    }
    auto update = [&](std::initializer_list<const char*> ids, const Json& replacement) {
        auto& original = result["normalization"]["rules"];
        Json filtered = Json::array();
        size_t insertion = SIZE_MAX;
        for (const auto& rule : original) {
            bool match = false;
            for (auto id : ids)
                if (rule.at("id") == id)
                    match = true;
            if (match) {
                if (insertion == SIZE_MAX)
                    insertion = filtered.size();
            } else
                filtered.push_back(rule);
        }
        if (insertion == SIZE_MAX && !replacement.empty()) {
            auto rank = rule_order_rank(replacement.front().at("id"));
            insertion = filtered.size();
            for (size_t i = 0; i < filtered.size(); ++i)
                if (rule_order_rank(filtered[i].at("id")) > rank) {
                    insertion = i;
                    break;
                }
        }
        if (insertion != SIZE_MAX)
            for (const auto& rule : replacement)
                filtered.insert(filtered.begin() + static_cast<ptrdiff_t>(insertion++), rule);
        original = filtered;
    };
    auto rule = [](const char* id, Json params = Json::object(), const std::string& key = "") {
        Json r = {{"id", id}, {"params", params}};
        if (!key.empty())
            r["key"] = key;
        return r;
    };
    auto singleton = [](const Json& r) { return Json::array({r}); };
    if (changed({"case"})) {
        auto mode = value("case").get<std::string>();
        if (!std::set<std::string>{"preserve", "lowercase", "uppercase"}.contains(mode))
            throw Error("invalid_options", "Caixa invalida.");
        update({"lowercase", "uppercase"},
               mode == "preserve" ? Json::array() : singleton(rule(mode.c_str(), {{"locale", "invariant"}})));
    }
    if (changed({"transliteration"})) {
        auto mode = value("transliteration").get<std::string>();
        if (!std::set<std::string>{"preserve", "latin_ascii", "any_latin_ascii"}.contains(mode))
            throw Error("invalid_options", "Transliteracao invalida.");
        update({"transliterate"},
               mode == "preserve" ? Json::array() : singleton(rule("transliterate", {{"mode", mode}})));
    }
    if (changed({"accents", "cedilla"})) {
        auto mode = value("accents").get<std::string>(), cedilla = value("cedilla").get<std::string>();
        if (!std::set<std::string>{"preserve", "latin", "all"}.contains(mode) ||
            !std::set<std::string>{"preserve", "convert"}.contains(cedilla))
            throw Error("invalid_options", "Politica de acentos/cedilha invalida.");
        update({"strip_diacritics"},
               mode == "preserve"
                   ? Json::array()
                   : singleton(rule("strip_diacritics",
                                    {{"policy", mode}, {"preserve_cedilla", cedilla == "preserve"}})));
        update({"cedilla_to_c"},
               mode == "preserve" && cedilla == "convert" ? singleton(rule("cedilla_to_c")) : Json::array());
    }
    if (changed({"special", "whitelist", "separator"})) {
        auto action = value("special").get<std::string>();
        if (!std::set<std::string>{"legacy", "preserve", "remove", "separator", "space"}.contains(action))
            throw Error("invalid_options", "Politica de simbolos invalida.");
        Json rules = Json::array();
        if (action == "legacy")
            rules.push_back(rule("punctuation", {{"policy", "pt-readable-v1"}}));
        else if (action != "preserve")
            rules.push_back(rule(
                "special_characters",
                {{"action", action}, {"preserve", value("whitelist")}, {"separator", value("separator")}}));
        update({"punctuation", "special_characters"}, rules);
    }
    if (changed({"underscores"}))
        update({"underscores"}, value("underscores") == "preserve"
                                    ? Json::array()
                                    : singleton(rule("underscores", {{"action", value("underscores")}})));
    if (changed({"non_ascii", "separator"}))
        update({"non_ascii"}, value("non_ascii") == "preserve"
                                  ? Json::array()
                                  : singleton(rule("non_ascii", {{"action", value("non_ascii")},
                                                                 {"separator", value("separator")}})));
    if (changed({"collapse_spaces"}))
        update({"collapse_whitespace"},
               value("collapse_spaces").get<bool>() ? singleton(rule("collapse_whitespace")) : Json::array());
    if (changed({"trim_spaces"}))
        update({"trim_whitespace"},
               value("trim_spaces").get<bool>() ? singleton(rule("trim_whitespace")) : Json::array());
    if (changed({"spaces"})) {
        auto mode = value("spaces").get<std::string>();
        if (!std::set<std::string>{"preserve", "hyphen", "underscore", "remove"}.contains(mode))
            throw Error("invalid_options", "Politica de espacos invalida.");
        update({"spaces_to_separator", "remove_whitespace"},
               mode == "preserve" ? Json::array()
               : mode == "remove"
                   ? singleton(rule("remove_whitespace"))
                   : singleton(rule("spaces_to_separator", {{"separator", mode == "hyphen" ? "-" : "_"}})));
    }
    if (changed({"unify_separators", "separator"}))
        update({"unify_separators"},
               value("unify_separators").get<bool>()
                   ? singleton(rule("unify_separators", {{"separator", value("separator")}}))
                   : Json::array());
    if (changed({"collapse_hyphens", "collapse_underscores"})) {
        Json rules = Json::array();
        if (value("collapse_hyphens").get<bool>())
            rules.push_back(rule("collapse_separator", {{"separator", "-"}}, "collapse_hyphens"));
        if (value("collapse_underscores").get<bool>())
            rules.push_back(rule("collapse_separator", {{"separator", "_"}}, "collapse_underscores"));
        update({"collapse_separator"}, rules);
    }
    if (changed({"trim_separators", "separator"}))
        update({"trim_separator"},
               value("trim_separators").get<bool>()
                   ? singleton(rule("trim_separator", {{"separator", value("separator")}}))
                   : Json::array());
    if (changed({"unicode"}))
        update({"unicode_normalize"},
               value("unicode") == "preserve"
                   ? Json::array()
                   : singleton(rule("unicode_normalize", {{"form", value("unicode")}})));
    result["normalization"]["extension_policy"] = value("extension");
    if (changed({"long_names"}))
        result["normalization"]["long_name_policy"] = value("long_names");
    validate_profile(result);
    return result;
}
Json builtin_profiles() {
    auto original = builtin_profile();
    Json profiles = Json::array({original});
    auto preserve = with_normalization_options(original, {{"case", "preserve"},
                                                          {"accents", "preserve"},
                                                          {"cedilla", "preserve"},
                                                          {"spaces", "preserve"},
                                                          {"special", "preserve"},
                                                          {"collapse_spaces", false},
                                                          {"trim_spaces", false},
                                                          {"collapse_hyphens", false},
                                                          {"trim_separators", false},
                                                          {"extension", "preserve"}});
    preserve["id"] = "conservar-nomes";
    preserve["name"] = "Conservar nomes";
    preserve["description"] = "Preserva a escrita; normalizacao NFC e validacao obrigatoria do Windows.";
    profiles.push_back(preserve);
    auto ascii = with_normalization_options(
        original,
        {{"transliteration", "any_latin_ascii"}, {"non_ascii", "separator"}, {"underscores", "hyphen"}});
    ascii["id"] = "ascii-hifen";
    ascii["name"] = "ASCII com hifens";
    ascii["description"] =
        "Translitera com ICU, substitui o restante nao ASCII e unifica underscores em hifens.";
    profiles.push_back(ascii);
    auto technical = with_normalization_options(original, {{"spaces", "underscore"},
                                                           {"separator", "_"},
                                                           {"unify_separators", true},
                                                           {"collapse_underscores", true},
                                                           {"trim_separators", true}});
    technical["id"] = "underscore-tecnico";
    technical["name"] = "Underscore tecnico";
    technical["description"] = "Usa underscore como separador, com acentos removidos e caixa minuscula.";
    profiles.push_back(technical);
    auto duplicates = preserve;
    duplicates["id"] = "investigar-duplicatas";
    duplicates["name"] = "Investigar duplicatas";
    duplicates["description"] =
        "Preserva nomes e apenas sugere duplicatas exatas; nao envia itens a quarentena.";
    duplicates["duplicates"]["enabled"] = true;
    duplicates["scope"]["directories"] = false;
    profiles.push_back(duplicates);
    return profiles;
}
Json profile_diagnostics(const Json& profile) {
    Json diagnostics = Json::array();
    auto rules = resolved_rules(profile);
    auto index_of = [&](const char* id) {
        for (size_t i = 0; i < rules.size(); ++i)
            if (rules[i].at("id") == id)
                return i;
        return SIZE_MAX;
    };
    auto warn = [&](const char* code, const char* message) {
        diagnostics.push_back({{"code", code}, {"severity", "warning"}, {"message", message}});
    };
    if (index_of("spaces_to_separator") < index_of("collapse_whitespace") &&
        index_of("collapse_whitespace") != SIZE_MAX)
        warn("spaces_already_replaced",
             "Espacos viram separador antes de reduzir repeticoes; a reducao posterior pode nao ter efeito.");
    if (index_of("lowercase") != SIZE_MAX && index_of("uppercase") != SIZE_MAX)
        warn("case_rules_override",
             "Ha conversao para minusculas e maiusculas; a ultima regra decide a caixa.");
    if (index_of("non_ascii") < index_of("transliterate") && index_of("transliterate") != SIZE_MAX)
        warn("characters_removed_before_transliteration",
             "A regra fora de ASCII ocorre antes da transliteracao e pode eliminar letras que seriam "
             "convertidas.");
    for (const auto& rule : rules) {
        auto id = rule.at("id").get<std::string>();
        auto p = rule.value("params", Json::object());
        if (id == "unicode_normalize" &&
            (p.value("form", "NFC") == "NFKC" || p.value("form", "NFC") == "NFKD"))
            warn("compatibility_normalization",
                 "NFKC/NFKD podem remover distincoes tipograficas; confira exemplos e colisoes.");
        if (id == "transliterate" && p.value("mode", "latin_ascii") == "any_latin_ascii")
            warn("lossy_romanization",
                 "A romanizacao ICU nao e traducao, pode ser ambigua e nao e reversivel sem o historico.");
        if (id == "replace_regex")
            warn("regex_order_matters", "Regex RE2 atua no resultado das regras anteriores; lookaround e "
                                        "referencias no padrao nao sao suportados.");
    }
    return diagnostics;
}
} // namespace asno
