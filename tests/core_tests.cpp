#include "asno.hpp"
#include <gtest/gtest.h>
#include <random>

TEST(Normalization, GoldenPortugueseNames) {
    auto profile = asno::builtin_profile();
    EXPECT_EQ(asno::normalize("  AÇÃO  -  Final!!.PDF", false, profile).name, "acao-final.pdf");
    EXPECT_EQ(asno::normalize("São   João.txt", false, profile).name, "sao-joao.txt");
}
TEST(Normalization, BuiltinIsIdempotentAcrossGeneratedNames) {
    std::mt19937 generator(120625);
    const std::string alphabet = "AbCdEf  --___..!0123";
    const auto profile = asno::builtin_profile();
    for (int sample = 0; sample < 1000; ++sample) {
        std::string name;
        for (int index = 0; index < 40; ++index)
            name += alphabet[generator() % alphabet.size()];
        name += ".TXT";
        auto once = asno::normalize(name, false, profile).name;
        EXPECT_EQ(asno::normalize(once, false, profile).name, once) << name;
    }
}
TEST(Normalization, ManualOrderDoesNotAddHiddenCleanup) {
    auto profile = asno::builtin_profile();
    profile["normalization"]["rules"] = asno::Json::parse(
        R"([{"id":"spaces_to_separator","params":{"separator":"-"}},{"id":"collapse_whitespace","params":{}}])");
    EXPECT_EQ(asno::normalize("A   B.txt", false, profile).name, "A---B.txt");
}
TEST(Normalization, ExplicitAssistedOrderOverridesPresetPreferences) {
    auto profile = asno::builtin_profile();
    profile["normalization"]["order_mode"] = "assisted";
    profile["normalization"]["rules"] = asno::Json::parse(
        R"([{"id":"lowercase","params":{}},{"id":"collapse_whitespace","params":{}},{"id":"spaces_to_separator","params":{"separator":"-"}}])");
    profile["normalization"]["explicit_order"] = {"spaces_to_separator", "collapse_whitespace"};
    asno::validate_profile(profile);
    EXPECT_EQ(asno::normalize("A   B.txt", false, profile).name, "a---b.txt");
    profile["normalization"]["explicit_order"] = {"spaces_to_separator", "collapse_whitespace",
                                                  "spaces_to_separator"};
    EXPECT_THROW(asno::validate_profile(profile), asno::Error);
}
TEST(Normalization, PreservesNonLatinWriting) {
    EXPECT_EQ(asno::normalize("日本語.txt", false, asno::builtin_profile()).name, "日本語.txt");
}
TEST(Similarity, CountsUnicodeScalarsNotUtf8Bytes) {
    EXPECT_DOUBLE_EQ(asno::name_similarity("😀a", "😀b"), 0.5);
    EXPECT_DOUBLE_EQ(asno::name_similarity("", ""), 1.0);
    EXPECT_DOUBLE_EQ(asno::name_similarity("", "a"), 0.0);
}
TEST(Similarity, PreservesSequenceNumbersAndLeadingZeros) {
    EXPECT_TRUE(asno::different_numeric_tokens("Livro 01", "Livro 02"));
    EXPECT_TRUE(asno::different_numeric_tokens("Livro 01", "Livro 1"));
    EXPECT_FALSE(asno::different_numeric_tokens("Livro 01", "LIVRO 01"));
}
TEST(Security, RejectsPermanentDeletionAndUnknownExecutionFields) {
    auto profile = asno::builtin_profile();
    profile["execution"]["permanent_delete"] = true;
    EXPECT_THROW(asno::validate_profile(profile), asno::Error);
    profile["execution"]["permanent_delete"] = false;
    profile["execution"]["command"] = "external program";
    EXPECT_THROW(asno::validate_profile(profile), asno::Error);
}
TEST(Security, RejectsPathInjectionInLiteralReplacement) {
    auto profile = asno::builtin_profile();
    profile["normalization"]["rules"] =
        asno::Json::parse(R"([{"id":"replace_literal","params":{"from":"a","to":"../outside"}}])");
    EXPECT_THROW(asno::validate_profile(profile), asno::Error);
}
TEST(Security, DoesNotDisableIntegralDuplicateVerification) {
    auto profile = asno::builtin_profile();
    profile["duplicates"]["verify_byte_for_byte"] = false;
    EXPECT_THROW(asno::validate_profile(profile), asno::Error);
}
TEST(Operations, CancellationIsCooperativeAndExplicit) {
    std::atomic_bool cancelled = true;
    asno::Callbacks callbacks;
    callbacks.cancelled = &cancelled;
    EXPECT_THROW(asno::check_cancel(callbacks), asno::Error);
    cancelled = false;
    EXPECT_NO_THROW(asno::check_cancel(callbacks));
}
