#include "asno.hpp"
#include <gtest/gtest.h>

TEST(AdvancedRules, TransliterationHandlesLettersThatDoNotDecompose) {
    auto p = asno::with_normalization_options(asno::builtin_profile(), {{"transliteration", "latin_ascii"}});
    EXPECT_EQ(asno::normalize("Straße Øresund Łódź.TXT", false, p).name, "strasse-oresund-lodz.txt");
}
TEST(AdvancedRules, TransliterationCanRomanizeOtherAlphabetsExplicitly) {
    auto p =
        asno::with_normalization_options(asno::builtin_profile(), {{"transliteration", "any_latin_ascii"}});
    EXPECT_EQ(asno::normalize("Москва.TXT", false, p).name, "moskva.txt");
    EXPECT_EQ(asno::normalize("Москва.TXT", false, asno::builtin_profile()).name, "москва.txt");
}
TEST(AdvancedRules, RegexCapturesAndCaseAreExplicit) {
    asno::Json parameters = {
        {"pattern", "([A-Z]+)_(\\d+)"}, {"replacement", "\\2-\\1"}, {"case_sensitive", false}};
    EXPECT_EQ(asno::replace_regex("Book_01 Book_02", parameters), "01-Book 02-Book");
    parameters["replace_all"] = false;
    EXPECT_EQ(asno::replace_regex("Book_01 Book_02", parameters), "01-Book Book_02");
}
TEST(AdvancedRules, RegexZeroWidthMatchesAdvanceByUnicodeScalar) {
    EXPECT_EQ(asno::replace_regex("😀a", {{"pattern", "(?:)"}, {"replacement", "-"}}), "-😀-a-");
    EXPECT_EQ(asno::replace_regex("abc", {{"pattern", "^"}, {"replacement", "x"}}), "xabc");
}
TEST(AdvancedRules, RegexRejectsUnsupportedSyntaxAndInvalidReplacement) {
    EXPECT_THROW(asno::validate_regex_rule({{"pattern", "(?=a)"}}), asno::Error);
    EXPECT_THROW(asno::validate_regex_rule({{"pattern", "(a)\\1"}}), asno::Error);
    EXPECT_THROW(asno::validate_regex_rule({{"pattern", "a"}, {"replacement", "\\1"}}), asno::Error);
}
TEST(AdvancedRules, RegexStopsAtReplacementBudgetAndDoesNotRematchOutput) {
    EXPECT_THROW(
        asno::replace_regex("aaaa", {{"pattern", "a"}, {"replacement", "b"}, {"max_replacements", 3}}),
        asno::Error);
    EXPECT_EQ(asno::replace_regex("a", {{"pattern", "a"}, {"replacement", "aa"}}), "aa");
    std::string input(20000, 'a');
    EXPECT_EQ(asno::replace_regex(input, {{"pattern", "(a+)+$"}, {"replacement", "x"}}), "x");
}
TEST(AdvancedRules, RegexParticipatesInTheOrderedPipeline) {
    auto p = asno::builtin_profile();
    p["normalization"]["rules"].insert(
        p["normalization"]["rules"].begin(),
        asno::Json{{"id", "replace_regex"}, {"params", {{"pattern", "^Livro (\\d+)"}, {"replacement", "Volume \\1"}}}});
    asno::validate_profile(p);
    EXPECT_EQ(asno::normalize("Livro 01.TXT", false, p).name, "volume-01.txt");
}
TEST(AdvancedRules, GraphemePrefixKeepsEmojiAndCombiningClustersIntact) {
    EXPECT_EQ(asno::grapheme_prefix(L"A👨‍👩‍👧‍👦B", 6), L"A");
    EXPECT_EQ(asno::grapheme_prefix(L"Ae\u0301B", 2), L"A");
    EXPECT_EQ(asno::grapheme_prefix(L"Ae\u0301B", 3), L"Ae\u0301");
}
TEST(AdvancedRules, LongNamesPreserveExtensionAndDeterministicIdentifier) {
    auto p =
        asno::with_normalization_options(asno::builtin_profile(), {{"long_names", "truncate_graphemes"}});
    auto input = std::string(300, 'a') + ".tar.gz";
    auto output = asno::normalize(input, false, p);
    EXPECT_LE(asno::wide(output.name).size(), 255u);
    EXPECT_TRUE(output.name.ends_with(".tar.gz"));
    EXPECT_NE(output.name.find("-n-"), std::string::npos);
    EXPECT_EQ(asno::normalize(output.name, false, p).name, output.name);
    EXPECT_THROW(asno::normalize(input, false, asno::builtin_profile()), asno::Error);
    EXPECT_FALSE(output.warnings.empty());
}
