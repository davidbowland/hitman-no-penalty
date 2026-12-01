#include "doctest.h"

#include "ItemLog.h"

#include <string>
#include <string_view>
#include <vector>

namespace {

using Ids = std::vector<std::string>;

const std::string kSieker = "351c144c-8687-426a-a6f0-c4abd7021062";
const std::string kTaser = "67559fbc-0877-4b82-9b05-6fe0cf6d7b1c";
const std::string kLockpick = "2a493cf9-7cb1-4aad-b892-17abf8b329f4";

std::string Array(const Ids& p_Ids) {
    std::string s_Text = "[";

    for (size_t i = 0; i < p_Ids.size(); ++i)
        s_Text += (i ? ",\"" : "\"") + p_Ids[i] + "\"";

    return s_Text + "]";
}

// A save (or a server response) holding the given TransientItems and InventoryItems.
std::string Cpd(const Ids& p_Transient, const Ids& p_Inventory) {
    return R"({"Name":"CpdSet","Value":{"MyMoney":10.0,"TransientItems":)" + Array(p_Transient) +
           R"(,"InventoryItems":)" + Array(p_Inventory) + R"(,"ReturnedToSafehouse":true}})";
}

std::string PickedUp(std::string_view p_Name, std::string_view p_Id) {
    return R"({"Name":"ItemPickedUp","Value":{"InstanceId":"","ItemType":"Gun_HardBaller_01","ItemName":")" +
           std::string(p_Name) + R"(","RepositoryId":")" + std::string(p_Id) + R"(","OnlineTraits":["pistol"]}})";
}

} // namespace

TEST_CASE("item log: ItemLists finds the save's item lists") {
    const std::string json = R"({"Value":{"TransientItems":[")" + kSieker + R"("],"PersistentItems":[],)" +
                             R"("Items":[{"Id":"x"}],"Loadout":[")" + kTaser + R"("],"InventoryItems":[")" + kTaser +
                             R"(",")" + kTaser + R"("]}})";
    const std::vector<np::ItemList> lists = np::ItemLists(json);

    REQUIRE(lists.size() == 3);
    CHECK(lists[0].key == "TransientItems");
    CHECK(lists[0].ids == Ids {kSieker});
    CHECK(lists[1].key == "PersistentItems");
    CHECK(lists[1].ids.empty());
    // Repeats are kept: two of the same tool are two tools.
    CHECK(lists[2].key == "InventoryItems");
    CHECK(lists[2].ids == Ids {kTaser, kTaser});

    CHECK(np::ItemLists(R"({"Name":"ContractStart","Value":{"Loadout":[]}})").empty());
}

TEST_CASE("item log: ItemLists skips the contracts' item lists") {
    const std::string json = R"({"KillItems":[")" + kSieker + R"("],"EligibleItems":[")" + kTaser +
                             R"("],"AwardedItems":[")" + kLockpick + R"("],"TransientItems":[")" + kSieker + R"("]})";
    const std::vector<np::ItemList> lists = np::ItemLists(json);

    REQUIRE(lists.size() == 1);
    CHECK(lists[0].key == "TransientItems");
}

TEST_CASE("item log: ItemNamesIn reads an event's item name and repository id") {
    const auto names = np::ItemNamesIn(PickedUp("Sieker 1", kSieker));
    REQUIRE(names.size() == 1);
    CHECK(names[0].first == kSieker);
    CHECK(names[0].second == "Sieker 1");

    // The game writes some names with unescaped quotes ("The Smoke" in quotes).
    const auto quoted = np::ItemNamesIn(PickedUp("\"The Smoke\"", kTaser));
    REQUIRE(quoted.size() == 1);
    CHECK(quoted[0].second == "\"The Smoke\"");

    // No name, or a malformed id: nothing learned.
    CHECK(np::ItemNamesIn(PickedUp("", kSieker)).empty());
    CHECK(np::ItemNamesIn(PickedUp("Sieker 1", "not-an-id")).empty());
}

TEST_CASE("item log: ItemNameEvent picks the events that may name items") {
    CHECK(np::ItemNameEvent("ItemPickedUp"));
    CHECK(np::ItemNameEvent("ItemDropped"));
    CHECK(np::ItemNameEvent("ExitInventory"));
    CHECK_FALSE(np::ItemNameEvent("CpdSet"));
    CHECK_FALSE(np::ItemNameEvent("setpieces"));
}

TEST_CASE("item log: the server's lists are logged in full, with names once known") {
    np::ItemLog log;
    log.LearnNames(PickedUp("Sieker 1", kSieker));

    const std::vector<std::string> lines = log.OnLoaded("server response #24", Cpd({kSieker, kLockpick}, {}));
    REQUIRE(lines.size() == 2);
    CHECK(lines[0] == "tools: server response #24 holds TransientItems with 2: Sieker 1 (" + kSieker + "), " +
                          kLockpick);
    CHECK(lines[1] == "tools: server response #24 holds InventoryItems with 0: none");
}

TEST_CASE("item log: a save logs what changed since the last known list") {
    np::ItemLog log;
    log.OnLoaded("server response #24", Cpd({kSieker, kLockpick}, {kTaser}));
    log.LearnNames(PickedUp("Sieker 1", kSieker));

    const std::vector<std::string> lines = log.OnSaved("CpdSet #410", Cpd({kLockpick, kTaser}, {kTaser}));
    REQUIRE(lines.size() == 2);
    CHECK(lines[0] == "tools: CpdSet #410 saved TransientItems with 2 (2 at server response #24): removed Sieker 1 (" +
                          kSieker + "); added " + kTaser);
    CHECK(lines[1] == "tools: CpdSet #410 saved InventoryItems with 1 (1 at server response #24): unchanged");

    // The next save compares with this one.
    const std::vector<std::string> next = log.OnSaved("CpdSet #500", Cpd({kLockpick}, {kTaser}));
    REQUIRE(next.size() == 2);
    CHECK(next[0] == "tools: CpdSet #500 saved TransientItems with 1 (2 at CpdSet #410): removed " + kTaser +
                         "; added none");
}

TEST_CASE("item log: a save with no earlier list is logged in full") {
    np::ItemLog log;
    const std::vector<std::string> lines = log.OnSaved("CpdSet #7", R"({"Value":{"PersistentItems":[")" + kTaser +
                                                                        R"("]}})");
    REQUIRE(lines.size() == 1);
    CHECK(lines[0] == "tools: CpdSet #7 saved PersistentItems with 1: " + kTaser);

    // A save without item lists logs nothing.
    CHECK(log.OnSaved("CpdSet #8", R"({"Value":{"MyMoney":1.0}})").empty());
}

TEST_CASE("item log: the safehouse listing is logged once per scene, then only its changes") {
    np::ItemLog log;
    log.LearnNames(PickedUp("Sieker 1", kSieker));

    const auto first = log.OnSafehouseListed({kSieker, kLockpick});
    REQUIRE(first.has_value());
    CHECK(*first == "tools: safehouse \"Transient items\" lists 2: Sieker 1 (" + kSieker + "), " + kLockpick);

    // The same listing again: nothing new to say.
    CHECK_FALSE(log.OnSafehouseListed({kSieker, kLockpick}).has_value());

    const auto changed = log.OnSafehouseListed({kLockpick});
    REQUIRE(changed.has_value());
    CHECK(*changed == "tools: safehouse \"Transient items\" now lists 1: removed Sieker 1 (" + kSieker +
                          "); added none");

    // A new scene logs its first listing in full again.
    log.OnSceneLoad();
    const auto again = log.OnSafehouseListed({kLockpick});
    REQUIRE(again.has_value());
    CHECK(*again == "tools: safehouse \"Transient items\" lists 1: " + kLockpick);
}

TEST_CASE("item log: long lists are cut with a count of the rest") {
    np::ItemLog log;
    Ids ids(np::kMaxLoggedItems + 3, kLockpick);
    const auto line = log.OnSafehouseListed(ids);
    REQUIRE(line.has_value());
    CHECK(line->ends_with(kLockpick + " (+3 more)"));
}
