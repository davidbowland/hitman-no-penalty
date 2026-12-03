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

TEST_CASE("tools: IdsMinus is a multiset difference in the first list's order") {
    const std::string a(kA), b(kB), c(kC);

    CHECK(np::IdsMinus({a, b, c}, {}) == Ids {a, b, c});
    CHECK(np::IdsMinus({a, b}, {b, a}).empty());
    CHECK(np::IdsMinus({a, a, b}, {a}) == Ids {a, b});
    CHECK(np::IdsMinus({a}, {c}) == Ids {a});
    CHECK(np::IdsMinus({}, {a}).empty());
}

// The tools to put back: the departure list minus what the exit saved,
// counted per id (a tool can be owned more than once), in departure order.
TEST_CASE("tools: the tools to restore are the departure list minus saved") {
    const std::string a(kA), b(kB), c(kC);

    // Everything cleared: everything back.
    CHECK(np::ToolsToRestore({a, b, c}, {}, {}, {}).tools == Ids {a, b, c});
    // Nothing missing.
    CHECK(np::ToolsToRestore({a, b}, {b, a}, {}, {}).tools.empty());
    // Duplicates count.
    CHECK(np::ToolsToRestore({a, a, b}, {a}, {}, {}).tools == Ids {a, b});
    // Saved ids not in the departure list change nothing.
    CHECK(np::ToolsToRestore({a}, {c}, {}, {}).tools == Ids {a});
    // No departure list: nothing.
    CHECK(np::ToolsToRestore({}, {}, {}, {}).tools.empty());
    // Carried ids that no mod took change nothing.
    CHECK(np::ToolsToRestore({a, b}, {a}, {}, {b}).tools == Ids {b});
}

// A tool another mod took off "Transient items" during the mission (handed to
// 47, e.g. by FreelancerRandomizer) is lost on an armed exit too: its save has
// no InventoryItems, so the carried gear stays as it was at departure. It is
// left alone only when the exit's InventoryItems holds it (carried out).
TEST_CASE("tools: tools a mod took are pushed back unless the exit carried them out") {
    const std::string a(kA), b(kB), c(kC);

    // The real case: 49 listed, b handed to 47 and removed, the exit saved the
    // other 48 and no InventoryItems.
    np::ExitToolsRestore r = np::ToolsToRestore({a, b, c}, {a, c}, {b}, {});
    CHECK(r.tools == Ids {b});
    CHECK(r.takenPushedBack == 1);
    CHECK(r.takenCarried == 0);

    // Everything cleared as well: all back, b counted once as taken.
    r = np::ToolsToRestore({a, b, c}, {}, {b}, {});
    CHECK(r.tools == Ids {a, b, c});
    CHECK(r.takenPushedBack == 1);

    // The exit saved InventoryItems holding b: carried out, not pushed back.
    r = np::ToolsToRestore({a, b, c}, {a, c}, {b}, {c, b});
    CHECK(r.tools.empty());
    CHECK(r.takenPushedBack == 0);
    CHECK(r.takenCarried == 1);

    // InventoryItems without b: b is still lost.
    r = np::ToolsToRestore({a, b, c}, {a, c}, {b}, {c});
    CHECK(r.tools == Ids {b});
    CHECK(r.takenPushedBack == 1);
    CHECK(r.takenCarried == 0);

    // The mod put b back before the exit (the save has it): nothing to do.
    r = np::ToolsToRestore({a, b}, {a, b}, {b}, {});
    CHECK(r.tools.empty());
    CHECK(r.takenPushedBack == 0);

    // Counted per id: two a owned, both taken, one carried out.
    r = np::ToolsToRestore({a, a, b}, {b}, {a, a}, {a});
    CHECK(r.tools == Ids {a});
    CHECK(r.takenPushedBack == 1);
    CHECK(r.takenCarried == 1);

    // Two a owned, one taken, both lost: both back, one of them taken.
    r = np::ToolsToRestore({a, a}, {}, {a}, {});
    CHECK(r.tools == Ids {a, a});
    CHECK(r.takenPushedBack == 1);

    // A taken id not in the departure list is not pushed back.
    r = np::ToolsToRestore({a}, {a}, {c}, {});
    CHECK(r.tools.empty());
    CHECK(r.takenPushedBack == 0);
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
