#include "asno.hpp"
#include <gtest/gtest.h>

TEST(ProfileOptions, OpeningTheVisualEditorDoesNotChangeTheProfile) {
    auto p = asno::builtin_profile();
    EXPECT_EQ(asno::with_normalization_options(p, asno::normalization_options(p)), p);
    p["normalization"]["order_mode"] = "assisted";
    p["normalization"]["explicit_order"] = {"spaces_to_separator", "collapse_whitespace"};
    EXPECT_EQ(asno::with_normalization_options(p, asno::normalization_options(p)), p);
}
TEST(ProfileOptions, UnderscoreHasFourIndependentPolicies) {
    auto p = asno::builtin_profile();
    for (const auto& [action, expected] :
         std::vector<std::pair<std::string, std::string>>{{"preserve", "acao__praia.txt"},
                                                          {"hyphen", "acao-praia.txt"},
                                                          {"space", "acao-praia.txt"},
                                                          {"remove", "acaopraia.txt"}}) {
        auto configured = asno::with_normalization_options(p, {{"underscores", action}});
        EXPECT_EQ(asno::normalize("AÇÃO__PRAIA.TXT", false, configured).name, expected) << action;
    }
}
TEST(ProfileOptions, CedillaCanBePreservedWhileOtherLatinAccentsAreRemoved) {
    auto p = asno::with_normalization_options(asno::builtin_profile(),
                                              {{"accents", "latin"}, {"cedilla", "preserve"}});
    EXPECT_EQ(asno::normalize("AÇÁO É.TXT", false, p).name, "açao-e.txt");
    p = asno::with_normalization_options(p, {{"accents", "preserve"}, {"cedilla", "convert"}});
    EXPECT_EQ(asno::normalize("AÇÃO É.TXT", false, p).name, "acão-é.txt");
}
TEST(ProfileOptions, SymbolsCanBePreservedRemovedOrReplaced) {
    auto p = asno::builtin_profile();
    EXPECT_EQ(
        asno::normalize("A@B!.txt", false, asno::with_normalization_options(p, {{"special", "preserve"}}))
            .name,
        "a@b!.txt");
    EXPECT_EQ(asno::normalize("A@B!.txt", false,
                              asno::with_normalization_options(p, {{"special", "remove"}, {"whitelist", ""}}))
                  .name,
              "ab.txt");
    EXPECT_EQ(
        asno::normalize("A@B!.txt", false, asno::with_normalization_options(p, {{"special", "separator"}}))
            .name,
        "a-b.txt");
}
TEST(ProfileOptions, SpacesUnderscoresAndRepeatedSeparatorsComposePredictably) {
    auto p = asno::with_normalization_options(asno::builtin_profile(), {{"spaces", "underscore"},
                                                                        {"separator", "_"},
                                                                        {"underscores", "space"},
                                                                        {"unify_separators", true},
                                                                        {"collapse_underscores", true}});
    EXPECT_EQ(asno::normalize("A___  -  B.txt", false, p).name, "a_b.txt");
    p = asno::with_normalization_options(asno::builtin_profile(), {{"spaces", "remove"}});
    EXPECT_EQ(asno::normalize("A   B.TXT", false, p).name, "ab.txt");
}
TEST(ProfileOptions, NonAsciiAndExtensionPoliciesAreExplicit) {
    auto p = asno::with_normalization_options(asno::builtin_profile(),
                                              {{"non_ascii", "remove"}, {"extension", "preserve_uppercase"}});
    EXPECT_EQ(asno::normalize("日本AÇÃO.txt", false, p).name, "acao.TXT");
    EXPECT_EQ(asno::normalize("日本AÇÃO.txt", false, asno::builtin_profile()).name, "日本acao.txt");
}
TEST(ProfileOptions, DisabledRulesKeepTheirParametersForReenabling) {
    auto p = asno::builtin_profile();
    for (auto& rule : p["normalization"]["rules"])
        if (rule.at("id") == "lowercase")
            rule["enabled"] = false;
    asno::validate_profile(p);
    EXPECT_EQ(asno::normalize("A_B.TXT", false, p).name, "A_B.txt");
    for (auto& rule : p["normalization"]["rules"])
        if (rule.at("id") == "lowercase")
            rule["enabled"] = true;
    EXPECT_EQ(asno::normalize("A_B.TXT", false, p).name, "a_b.txt");
}
TEST(ProfileOptions, AssistedOrderingSupportsDistinctInstancesOfOneRule) {
    auto p = asno::builtin_profile();
    p["normalization"]["order_mode"] = "assisted";
    p["normalization"]["rules"] = asno::Json::parse(
        R"([{"id":"collapse_separator","key":"hyphens","params":{"separator":"-"}},{"id":"collapse_separator","key":"underscores","params":{"separator":"_"}}])");
    p["normalization"]["explicit_order"] = {"underscores", "hyphens"};
    asno::validate_profile(p);
    EXPECT_EQ(asno::normalize("A___---B.txt", false, p).name, "A_-B.txt");
}
TEST(ProfileOptions, EditingAStandardRulePreservesCustomLiteralRules) {
    auto p = asno::builtin_profile();
    p["normalization"]["rules"].push_back(
        {{"id", "replace_literal"}, {"params", {{"from", "livro"}, {"to", "obra"}}}});
    auto changed = asno::with_normalization_options(p, {{"underscores", "hyphen"}});
    EXPECT_EQ(asno::normalize("LIVRO__01.txt", false, changed).name, "obra-01.txt");
}
TEST(ProfileOptions, EditingAssistedProfilePreservesDisabledCustomRuleParameters) {
    auto p = asno::builtin_profile();
    p["normalization"]["order_mode"] = "assisted";
    asno::Json custom = {
        {"id", "replace_literal"}, {"enabled", false}, {"params", {{"from", "livro"}, {"to", "obra"}}}};
    p["normalization"]["rules"].push_back(custom);
    auto changed = asno::with_normalization_options(p, {{"underscores", "hyphen"}});
    EXPECT_TRUE(std::find(changed["normalization"]["rules"].begin(), changed["normalization"]["rules"].end(),
                          custom) != changed["normalization"]["rules"].end());
    EXPECT_EQ(asno::normalize("LIVRO__01.txt", false, changed).name, "livro-01.txt");
}
TEST(ProfileOptions, ExplicitSymbolExceptionsCanIncludeSupplementaryUnicode) {
    auto p = asno::with_normalization_options(asno::builtin_profile(),
                                              {{"special", "remove"}, {"whitelist", "._-😀"}});
    EXPECT_EQ(asno::normalize("A😀@B.txt", false, p).name, "a😀b.txt");
}
