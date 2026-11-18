#include "doctest.h"

#include "Guid.h"

#include <optional>
#include <string>

TEST_CASE("guid: format and parse round-trip") {
    const std::string s_Text = "0123abcd-4567-89ef-fedc-ba9876543210";
    const std::optional<np::Guid> s_Guid = np::ParseGuid(s_Text);
    REQUIRE(s_Guid.has_value());
    CHECK(s_Guid->data1 == 0x0123abcdu);
    CHECK(s_Guid->data2 == 0x4567u);
    CHECK(s_Guid->data3 == 0x89efu);
    CHECK(s_Guid->data4[0] == 0xfe);
    CHECK(s_Guid->data4[1] == 0xdc);
    CHECK(s_Guid->data4[2] == 0xba);
    CHECK(s_Guid->data4[7] == 0x10);
    CHECK(np::FormatGuid(*s_Guid) == s_Text);
    CHECK(np::ParseGuid(np::FormatGuid(*s_Guid)) == s_Guid);
}

TEST_CASE("guid: parsing accepts either case and formats lower case") {
    const std::optional<np::Guid> s_Upper = np::ParseGuid("0123ABCD-4567-89EF-FEDC-BA9876543210");
    const std::optional<np::Guid> s_Mixed = np::ParseGuid("0123aBcD-4567-89eF-FeDc-bA9876543210");
    REQUIRE(s_Upper.has_value());
    REQUIRE(s_Mixed.has_value());
    CHECK(*s_Upper == *s_Mixed);
    CHECK(np::FormatGuid(*s_Upper) == "0123abcd-4567-89ef-fedc-ba9876543210");
}

TEST_CASE("guid: parsing rejects a wrong length") {
    CHECK_FALSE(np::ParseGuid("").has_value());
    CHECK_FALSE(np::ParseGuid("0123abcd-4567-89ef-fedc-ba987654321").has_value());
    CHECK_FALSE(np::ParseGuid("0123abcd-4567-89ef-fedc-ba98765432100").has_value());
    CHECK_FALSE(np::ParseGuid("0123abcd456789effedcba9876543210").has_value());
}

TEST_CASE("guid: parsing rejects a misplaced dash") {
    CHECK_FALSE(np::ParseGuid("0123abc-d4567-89ef-fedc-ba9876543210").has_value());
    CHECK_FALSE(np::ParseGuid("0123abcd-456-789ef-fedc-ba9876543210").has_value());
    CHECK_FALSE(np::ParseGuid("0123abcd-4567-89ef-fedcb-a9876543210").has_value());
    CHECK_FALSE(np::ParseGuid("0123abcd-4567-89e-ffedc-ba9876543210").has_value());
    // A dash where a hex digit belongs.
    CHECK_FALSE(np::ParseGuid("0123abcd-4567-89ef-fedc-ba98765-3210").has_value());
}

TEST_CASE("guid: parsing rejects non-hex characters") {
    CHECK_FALSE(np::ParseGuid("0123abcg-4567-89ef-fedc-ba9876543210").has_value());
    CHECK_FALSE(np::ParseGuid("0123abcd-4567-89ef-fedc-ba987654321z").has_value());
    CHECK_FALSE(np::ParseGuid("0123abcd-45 7-89ef-fedc-ba9876543210").has_value());
    CHECK_FALSE(np::ParseGuid("0x23abcd-4567-89ef-fedc-ba9876543210").has_value());
    CHECK_FALSE(np::ParseGuid("+123abcd-4567-89ef-fedc-ba9876543210").has_value());
}
