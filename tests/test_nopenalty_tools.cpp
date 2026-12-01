#include "doctest.h"

#include "Tools.h"

#include <string>
#include <string_view>
#include <vector>

namespace {

using Ids = std::vector<std::string>;

constexpr std::string_view kA = "2a493cf9-7cb1-4aad-b892-17abf8b329f4";
constexpr std::string_view kB = "f16c9e93-3f04-4268-aafd-aa1fc187c181";
constexpr std::string_view kC = "9278382c-9c73-4d0b-8be2-9cb151d3667c";

} // namespace

TEST_CASE("tools: JsonStringArray reads one key's string array") {
    const std::string json = R"({"Name":"CpdSet","Value":{"CPDGameflowIndex":17.000000,"TransientItems":[")" +
                             std::string(kA) + R"(",")" + std::string(kB) + R"("],"ReturnedToSafehouse":true}})";
    const auto items = np::JsonStringArray(json, "TransientItems");
    REQUIRE(items.has_value());
    CHECK(*items == Ids {std::string(kA), std::string(kB)});

    // An alerted exit's CpdSet has an empty list.
    const auto empty = np::JsonStringArray(R"({"Value":{"MyMoney":1.0,"TransientItems":[],"X":1}})", "TransientItems");
    REQUIRE(empty.has_value());
    CHECK(empty->empty());

    // No such key (the non-alerted exits): unknown, not empty.
    CHECK_FALSE(np::JsonStringArray(R"({"Value":{"MyMoney":1.0}})", "TransientItems").has_value());
    // Only the exact key, not one ending in it.
    CHECK_FALSE(np::JsonStringArray(R"({"Value":{"OldTransientItems":["a"]}})", "TransientItems").has_value());
    // Malformed (unterminated): unknown.
    CHECK_FALSE(np::JsonStringArray(R"({"TransientItems":["a","b")", "TransientItems").has_value());
    CHECK_FALSE(np::JsonStringArray(R"({"TransientItems":"a"})", "TransientItems").has_value());
}

// The tools to put back: the departure list minus what the exit saved and
// minus what another mod took off during the mission (tools handed to 47),
// counted per id (a tool can be owned more than once), in departure order.
TEST_CASE("tools: the tools to restore are the departure list minus saved and taken") {
    const std::string a(kA), b(kB), c(kC);

    // Everything cleared: everything back.
    CHECK(np::ToolsToRestore({a, b, c}, {}, {}) == Ids {a, b, c});
    // Nothing missing.
    CHECK(np::ToolsToRestore({a, b}, {b, a}, {}).empty());
    // Another mod gave b to 47 (RemoveRepositoryId): b is not put back.
    CHECK(np::ToolsToRestore({a, b, c}, {}, {b}) == Ids {a, c});
    // Duplicates count.
    CHECK(np::ToolsToRestore({a, a, b}, {a}, {}) == Ids {a, b});
    CHECK(np::ToolsToRestore({a, a}, {}, {a}) == Ids {a});
    // Saved ids not in the departure list change nothing.
    CHECK(np::ToolsToRestore({a}, {c}, {}) == Ids {a});
    // No departure list: nothing.
    CHECK(np::ToolsToRestore({}, {}, {}).empty());
}

// The departure list is the "Transient items" list as the mission scene
// loaded it (its OnRepositoryId outputs, ended by OnDone); a new mission load
// starts it again; ids another mod removes afterwards are counted as taken.
TEST_CASE("tools: the departure snapshot restarts with each mission load") {
    const std::string a(kA), b(kB);
    np::ToolSnapshot snapshot;
    CHECK_FALSE(snapshot.Complete());

    snapshot.OnMissionLoad();
    snapshot.OnListed(a);
    snapshot.OnListed(b);
    CHECK_FALSE(snapshot.Complete());
    snapshot.OnListDone();
    CHECK(snapshot.Complete());
    CHECK(snapshot.Listed() == Ids {a, b});

    // A second iteration in the same mission (another listener) is not added twice.
    snapshot.OnListed(a);
    snapshot.OnListed(b);
    snapshot.OnListDone();
    CHECK(snapshot.Listed() == Ids {a, b});

    snapshot.OnTaken(b);
    CHECK(snapshot.Taken() == Ids {b});

    snapshot.OnMissionLoad();
    CHECK_FALSE(snapshot.Complete());
    CHECK(snapshot.Listed().empty());
    CHECK(snapshot.Taken().empty());

    // An empty list is a complete list.
    snapshot.OnListDone();
    CHECK(snapshot.Complete());
    CHECK(snapshot.Listed().empty());
}

TEST_CASE("tools: the pending-tools file round-trips, repeats and order kept") {
    const np::PendingTools tools {.writtenUnix = 1'793'000'000,
                                  .tools = {std::string(kA), std::string(kB), std::string(kA)}};
    const std::string text = np::FormatPendingTools(tools);
    CHECK(text.find("version=1\n") != std::string::npos);
    CHECK(text.find("written=1793000000\n") != std::string::npos);

    const auto back = np::ParsePendingTools(text);
    REQUIRE(back.has_value());
    CHECK(back->writtenUnix == tools.writtenUnix);
    CHECK(back->tools == tools.tools);
}

TEST_CASE("tools: the pending-tools file reads CRLF, spaces and empty ids") {
    const auto back = np::ParsePendingTools("# c\r\nversion=1\r\nwritten=5\r\ntools= " + std::string(kA) + " ,," +
                                            std::string(kC) + "\r\n");
    REQUIRE(back.has_value());
    CHECK(back->writtenUnix == 5);
    CHECK(back->tools == Ids {std::string(kA), std::string(kC)});

    // An empty list is a valid file with no tools.
    const auto empty = np::ParsePendingTools("version=1\nwritten=5\ntools=\n");
    REQUIRE(empty.has_value());
    CHECK(empty->tools.empty());
}

TEST_CASE("tools: a pending-tools file without version, time or list is unreadable") {
    const std::string list = "tools=" + std::string(kA) + "\n";
    CHECK_FALSE(np::ParsePendingTools("written=5\n" + list).has_value());
    CHECK_FALSE(np::ParsePendingTools("version=2\nwritten=5\n" + list).has_value());
    CHECK_FALSE(np::ParsePendingTools("version=1\nwritten=soon\n" + list).has_value());
    CHECK_FALSE(np::ParsePendingTools("version=1\nwritten=5\n").has_value());
    CHECK_FALSE(np::ParsePendingTools("").has_value());
}

TEST_CASE("tools: ids with line breaks or commas cannot split the pending-tools file") {
    const np::PendingTools tools {.writtenUnix = 1, .tools = {"a,b\nversion=2", std::string(kB)}};
    const auto back = np::ParsePendingTools(np::FormatPendingTools(tools));
    REQUIRE(back.has_value());
    CHECK(back->tools == Ids {"abversion=2", std::string(kB)});
}
