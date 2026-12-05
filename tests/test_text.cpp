#include "doctest.h"

#include "Text.h"

TEST_CASE("text: ToLower changes ASCII letters only") {
    CHECK(np::ToLower("Assembly:/_PRO/Scenes/SNUG") == "assembly:/_pro/scenes/snug");
    CHECK(np::ToLower("") == "");
    CHECK(np::ToLower("\xC3\x89t\xC3\xA9") == "\xC3\x89t\xC3\xA9");
}

TEST_CASE("text: SingleLine replaces control characters and cuts long text") {
    CHECK(np::SingleLine("{\"a\":1}", 2000) == "{\"a\":1}");
    CHECK(np::SingleLine("{\n\t\"a\": 1\r\n}", 2000) == "{  \"a\": 1  }");
    CHECK(np::SingleLine(std::string_view("a\0b\037c\177", 6), 2000) == "a b c ");
    CHECK(np::SingleLine("abcdef", 6) == "abcdef");
    CHECK(np::SingleLine("abcdefg", 6) == "abcdef... (7 chars)");
    CHECK(np::SingleLine("", 10).empty());
}

TEST_CASE("text: Trim removes surrounding spaces and tabs, and a trailing CR") {
    CHECK(np::Trim("  key = value\t\r") == "key = value");
    CHECK(np::Trim("\t a b \t") == "a b");
    CHECK(np::Trim("abc") == "abc");
    CHECK(np::Trim(" \t\r").empty());
    CHECK(np::Trim("").empty());
    // A leading CR and other line breaks are kept.
    CHECK(np::Trim("\rabc") == "\rabc");
    CHECK(np::Trim("abc\n") == "abc\n");
}
