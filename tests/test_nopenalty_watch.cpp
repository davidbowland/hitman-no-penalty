#include "doctest.h"

#include "Debounce.h"
#include "Watch.h"

#include <Glacier/Hash.h>

#include <cstdint>
#include <iterator>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

constexpr uint32_t Crc(std::string_view p_Name) {
    return Hash::Crc32(p_Name.data(), p_Name.size());
}

} // namespace

TEST_CASE("watch: every listed entity is watched, and its neighbors are not") {
    constexpr uint64_t ids[] = {
        // Merces reset, item persistence and the campaign-fail condition
        0xfc37e5f52414557c, 0x3a92ebeb469fce93, 0xe4feb4d6654d666e, 0xfcadba6d99c6bbbf, 0x2e5f48da45244785,
        0x8205f1901d2bc964, 0x2b24a41c0d929515, 0x7b1086981415a28a, 0x813d32486bbf00dd,
        // Mission brick: abort, ExitToMenu, merces and money
        0x0ad3ee89729ff6a8, 0xff64868a26ab04e5, 0xde5379242edf3fc7, 0xf0ce376ff54b97a4, 0x6e5496464a2f1395,
        0xccbc4200ef05b4d5, 0x1983e7fa655630a1, 0x2344f2ed6b5ddfe7, 0x992b01037eac0d76, 0xa01d90ac5cfdea85,
        0x5b614a75a503f4a6, 0x27eeda0dba295be8,
        // Safehouse brick: the campaign-fail check and its alert path
        0xd3bf57d338b1ad82, 0xe2c458cafa1264e9, 0xb99a6126caf18f41,
        // Mission brick: the failure chain, its senders, merces and inventory
        0x8c5afcdfa92c8e0f, 0xcd183c8064877004, 0x5323aa41cec3326c, 0x7ac9b50e78c072ee, 0xa4329fd0d3fbe604,
        0x87007dc1195ff01a, 0xab0f73f4aa191569, 0xad2d70864482cc56, 0x21e5d65712359e76, 0xedcffb1b8d7c1847,
        // The ExitToMenu sender
        0x331c6014ebd763a0,
        // Mission brick: the failure and success receivers, the ValueBool_Set entities they drive, and the CPD
        // bools Mission_Failed, Mission_Success and LocationPenalty
        0x92e43c6ca63a4627, 0xc8743eefaa75c8bc, 0x6ba3ea687053e568, 0xe99140a122094b8e, 0xf0dc12e2b7e6f933,
        0xe001746350397158, 0xa3f2fbc72964d1ad,
        // Safehouse brick: what the second "IfCurrentFailedIsHigher" drives
        0x8b148d5431f447fb, 0xec6621ea7fbec5cb, 0xf4274167013c1c40,
        // Safehouse brick: the alert pick's failure count and the alert itself
        0xf90d74abccb790e7, 0x72d85a96b026a94e, 0x482270737ab4f7ca, 0x7c6f54a0ce484273, 0x7200e79e9d34857f,
        0x8ff914e68e4c9925, 0x1d2c6b9eed75a007, 0xc7f8c5a4958d0d2f, 0x2a7939b184bec650, 0xca5641085660aab9,
        // Safehouse brick: the nine Helper_Evergreen_SetAlerted helpers
        0xba3d52df6d5f0481, 0xd99a5f3706c45117, 0xd74bc3657de86273, 0x8f7454f49ca226f9, 0x1d625dcfbfeab59a,
        0x2ea468ad87959a15, 0xdc767abe209c0c45, 0xf8e334d66a864fcc, 0xe09f24c205544fd5,
        // Safehouse brick: the hardcore toggle's item-reset timer and its other targets
        0x805822e4fa51a271, 0x8c7dbe5a3a13ff61, 0x700850ebf860b52a, 0x95f3f7d39b65e321,
        // Mission brick: "Clear transient items" (the alerted failure's tool wipe)
        0x0da5e5ea6fe98f94,
        // Mission brick: the campaign progress probe
        0xb25367ef93c13baa, 0xb16998633df3404e, 0x2708327a6209a887, 0x3c01d38e63ac2741,
        // Mission brick: the death probe ("Wounded", "Mission_Failed_or_Wounded")
        0x43a0a6a33e628193, 0xff76c59a1c5777f2,
        // Safehouse brick: the protected arrival (Diana's failure lines, the infirmary) and the spawn choice's
        // "15 Check if lost hot"
        0x4733b3cd119105dc, 0x837e5a649bc5a234, 0xe1f3c8d1147dfcaf, 0xa3a682f65dcd16e9, 0xf2039c9adc783ab1,
        0x05e2e1aabd22f9a5};

    CHECK(np::WatchedEntities().size() == 81);
    CHECK(std::size(ids) == 81);
    CHECK(std::set<uint64_t>(std::begin(ids), std::end(ids)).size() == std::size(ids));

    for (const uint64_t id : ids) {
        CAPTURE(id);
        CHECK(np::IsWatchedEntity(id));
        CHECK_FALSE(np::IsWatchedEntity(id - 1));
        CHECK_FALSE(np::IsWatchedEntity(id + 1));

        const auto index = np::WatchedIndex(id);
        REQUIRE(index.has_value());
        CHECK(np::WatchedEntities()[*index].id == id);
        CHECK_FALSE(np::WatchedEntities()[*index].role.empty());
    }

    CHECK_FALSE(np::IsWatchedEntity(0));
    CHECK_FALSE(np::IsWatchedEntity(UINT64_MAX));
    CHECK_FALSE(np::WatchedIndex(0).has_value());
}

TEST_CASE("watch: each watched entity's role names it") {
    const auto role = [](uint64_t id) { return np::WatchedEntities()[*np::WatchedIndex(id)].role; };

    CHECK(role(0xfcadba6d99c6bbbf).find("Safehouse item persistence") != std::string_view::npos);
    CHECK(role(0xe4feb4d6654d666e).find("Remove item if lost on wounded") != std::string_view::npos);
    CHECK(role(0x0ad3ee89729ff6a8).find("Adjust Money on abort") != std::string_view::npos);
    CHECK(role(0xb99a6126caf18f41).find("CheckCampaignFail") != std::string_view::npos);
    CHECK(role(0x87007dc1195ff01a).find("HotFailed") != std::string_view::npos);
    CHECK(role(0xab0f73f4aa191569).find("AlertedFailed") != std::string_view::npos);
    CHECK(role(0xad2d70864482cc56).find("Lost_Merces") != std::string_view::npos);
    CHECK(role(0xedcffb1b8d7c1847).find("Inventory items") != std::string_view::npos);
    CHECK(role(0x331c6014ebd763a0).find("ExitToMenu") != std::string_view::npos);
    CHECK(role(0x92e43c6ca63a4627).find("EventChannelReceiver_Failure") != std::string_view::npos);
    CHECK(role(0xc8743eefaa75c8bc).find("EventChannelReceiver_Success") != std::string_view::npos);
    CHECK(role(0x6ba3ea687053e568).find("ValueBool_Set") != std::string_view::npos);
    CHECK(role(0xe99140a122094b8e).find("ValueBool_Set") != std::string_view::npos);
    CHECK(role(0xf0dc12e2b7e6f933).find("Mission_Failed") != std::string_view::npos);
    CHECK(role(0xe001746350397158).find("Mission_Success") != std::string_view::npos);
    CHECK(role(0xa3f2fbc72964d1ad).find("LocationPenalty") != std::string_view::npos);
    CHECK(role(0x2e5f48da45244785).find("AnyCampaignFailCondition") != std::string_view::npos);
    CHECK(role(0xe2c458cafa1264e9).find("IfCurrentFailedIsHigher") != std::string_view::npos);
    CHECK(role(0xe2c458cafa1264e9).find("Set New Alerted") != std::string_view::npos);
    CHECK(role(0x8b148d5431f447fb).find("Set New Alerted") != std::string_view::npos);
    CHECK(role(0xec6621ea7fbec5cb).find("IncCurrentFailed") != std::string_view::npos);
    CHECK(role(0xf4274167013c1c40).find("MissionWasJustFailed") != std::string_view::npos);
    CHECK(role(0xf90d74abccb790e7).find("RandomSelector") != std::string_view::npos);
    CHECK(role(0x72d85a96b026a94e).find("Inc_CampaignTotalFailed") != std::string_view::npos);
    CHECK(role(0x482270737ab4f7ca).find("SignalPipe_Conditional_Void") != std::string_view::npos);
    CHECK(role(0x7c6f54a0ce484273).find("ProbabilitySwitch 4") != std::string_view::npos);
    CHECK(role(0x7200e79e9d34857f).find("CPD_TotalFailed") != std::string_view::npos);
    CHECK(role(0x8ff914e68e4c9925).find("Previous Failed") != std::string_view::npos);
    CHECK(role(0x1d2c6b9eed75a007).find("Pick Once") != std::string_view::npos);
    CHECK(role(0xc7f8c5a4958d0d2f).find("Pick Twice") != std::string_view::npos);
    CHECK(role(0x2a7939b184bec650).find("Done") != std::string_view::npos);
    CHECK(role(0xca5641085660aab9).find("Repick") != std::string_view::npos);
    CHECK(role(0x8205f1901d2bc964).find("NumberOfMissionsLeft") != std::string_view::npos);

    constexpr std::pair<uint64_t, std::string_view> helpers[] = {
        {0xba3d52df6d5f0481, "Sapo"},   {0xd99a5f3706c45117, "Ludo"},    {0xd74bc3657de86273, "Bingo"},
        {0x8f7454f49ca226f9, "Bridge"}, {0x1d625dcfbfeab59a, "Mahjong"}, {0x2ea468ad87959a15, "Meyer"},
        {0xdc767abe209c0c45, "Chess"},  {0xf8e334d66a864fcc, "Craps"},   {0xe09f24c205544fd5, "Trompo"}};

    for (const auto& [id, location] : helpers) {
        CAPTURE(location);
        CHECK(role(id).find("Helper_Evergreen_SetAlerted_" + std::string(location)) != std::string_view::npos);
    }
}

// The campaign progress probe's four entities, in order, all watched.
TEST_CASE("watch: the progress probe reads four watched evergreen_setup entities") {
    constexpr uint64_t expected[] = {
        0xb25367ef93c13baa, // "EventChannelReceiver_bool" EventReceived -> the helper's MissionEnded
        0xb16998633df3404e, // "zevergreencampaignprogresshelperentity"
        0x2708327a6209a887, // "CPD_CampaignStep"
        0x3c01d38e63ac2741, // "CPD_CampaignProgress"
    };

    REQUIRE(np::ProgressProbeEntities().size() == std::size(expected));
    CHECK(np::kProgressProbeCount == std::size(expected));

    for (size_t i = 0; i < std::size(expected); ++i) {
        CAPTURE(i);
        CHECK(np::ProgressProbeEntities()[i].id == expected[i]);
        CHECK_FALSE(np::ProgressProbeEntities()[i].name.empty());
        CHECK(np::ProgressProbeIndex(expected[i]) == i);
        CHECK(np::IsWatchedEntity(expected[i]));
        CHECK_FALSE(np::WatchedEntities()[*np::WatchedIndex(expected[i])].IsCountOnly());
    }

    CHECK(np::kMissionEndedSender == 0xb25367ef93c13baa);
    CHECK(np::kProgressHelper == 0xb16998633df3404e);
    CHECK(np::kCampaignStepValue == 0x2708327a6209a887);
    CHECK(np::kCampaignProgressValue == 0x3c01d38e63ac2741);
    CHECK_FALSE(np::ProgressProbeIndex(0x7ac9b50e78c072ee).has_value()); // the other "EventChannelReceiver_bool"
    CHECK_FALSE(np::ProgressProbeIndex(0).has_value());

    const auto role = [](uint64_t id) { return np::WatchedEntities()[*np::WatchedIndex(id)].role; };
    CHECK(role(0x2708327a6209a887).find("CPD_CampaignStep") != std::string_view::npos);
    CHECK(role(0x3c01d38e63ac2741).find("CPD_CampaignProgress") != std::string_view::npos);
    CHECK(role(0xb16998633df3404e).find("zevergreencampaignprogresshelperentity") != std::string_view::npos);
    CHECK(role(0xb25367ef93c13baa).find("MissionEnded") != std::string_view::npos);
}

TEST_CASE("watch: the progress probe finds the CpdSet's campaign step and progress keys") {
    constexpr std::string_view json = R"({"Name":"CpdSet","Value":{"CPD_CampaignStep":9.000000,)"
                                      R"("MildTrompo_MissionFailed":true,"CPD_CampaignProgress":7.000000}})";
    const auto keys = np::ScalarKeysContaining(json, "CPD_Campaign");
    REQUIRE(keys.size() == 2);
    CHECK(keys[0].key == "CPD_CampaignStep");
    CHECK(keys[0].value == "9.000000");
    CHECK(keys[1].key == "CPD_CampaignProgress");
    CHECK(keys[1].value == "7.000000");
}

// The entities whose m_bValue the mission flag probe reads during an exit.
TEST_CASE("watch: the mission flag entities are watched, Mission_Failed first") {
    constexpr uint64_t expected[] = {0xf0dc12e2b7e6f933, 0xe001746350397158, 0xa3f2fbc72964d1ad,
                                     0x27eeda0dba295be8, 0xab0f73f4aa191569, 0x87007dc1195ff01a};

    REQUIRE(np::MissionFlagEntities().size() == std::size(expected));

    for (size_t i = 0; i < std::size(expected); ++i) {
        CAPTURE(i);
        CHECK(np::MissionFlagEntities()[i].id == expected[i]);
        CHECK_FALSE(np::MissionFlagEntities()[i].name.empty());
        CHECK(np::IsWatchedEntity(expected[i]));
    }

    CHECK(np::MissionFlagEntities()[0].name == "Mission_Failed");
    // The overlay's "Mission failed mark" comes from this one.
    CHECK(np::MissionFlagEntities()[0].id == np::kMissionFailedEntity);
    CHECK(np::kMissionFailedEntity == 0xf0dc12e2b7e6f933);
}

TEST_CASE("watch: only safehouse item persistence is count-only") {
    for (const auto& entity : np::WatchedEntities()) {
        CAPTURE(entity.id);
        CHECK(entity.IsCountOnly() == (entity.id == 0xfcadba6d99c6bbbf));
    }

    CHECK(np::WatchedEntities()[*np::WatchedIndex(0xfcadba6d99c6bbbf)].countLabel == "fcad item persistence");
}

TEST_CASE("watch: known bricks have labels") {
    CHECK(np::BrickLabel(0x00A9B93A825F5BDC) == "snug/mission_vanilla.brick");
    CHECK(np::BrickLabel(0x006864DBF5FD7CD4) == "evergreen_setup.brick");
    CHECK(np::BrickLabel(0x00A9B93A825F5BDD).empty());
    CHECK(np::BrickLabel(0).empty());
}

TEST_CASE("pin names: known ids have names") {
    CHECK(np::PinName(Crc("Aborted")) == "Aborted");
    CHECK(np::PinName(static_cast<uint32_t>(-506102458)) == "Aborted");
    CHECK(np::PinName(1345039934) == "RestartLevel");
    CHECK(np::PinName(0xB498F65B) == "AbortCampaign");
    CHECK(np::PinName(310671713) == "PollTrue");
}

TEST_CASE("pin names: every table entry is its name's CRC32, once") {
    std::set<uint32_t> seen;

    CHECK(np::PinNames().size() == 50);

    // The picks' outputs, the SetAlerted helpers' pins and the CPD bool's
    // inputs the un-alert may use.
    for (const std::string_view name :
         {"Out01", "Out02", "Poll", "SetAlerted", "Not_AANP", "IsFailed", "SetFalse", "SetTrue", "WriteBool"}) {
        CAPTURE(name);
        CHECK(np::PinName(Crc(name)) == name);
    }

    for (const auto& entry : np::PinNames()) {
        CAPTURE(entry.name);
        CHECK(entry.id == Crc(entry.name));
        CHECK(np::PinName(entry.id) == entry.name);
        CHECK(seen.insert(entry.id).second);
    }
}

constexpr std::string_view kExitPinNames[] = {"LoadScene", "QuitGame",   "AbortMission",
                                              "Abort",     "ExitToMenu", "RestartLevel"};

TEST_CASE("pin names: the exit pins have names") {
    for (const std::string_view name : kExitPinNames) {
        CAPTURE(name);
        CHECK(np::PinName(Crc(name)) == name);
    }
}

TEST_CASE("watch: the six exit pins each have their own index") {
    std::set<size_t> indices;

    CHECK(np::ExitPins().size() == np::kExitPinCount);
    CHECK(np::kExitPinCount == 6);

    for (const std::string_view name : kExitPinNames) {
        CAPTURE(name);
        const auto index = np::ExitPinIndex(Crc(name));
        REQUIRE(index.has_value());
        CHECK(np::ExitPins()[*index].name == name);
        CHECK(np::ExitPins()[*index].id == Crc(name));
        CHECK(indices.insert(*index).second);
    }

    CHECK_FALSE(np::ExitPinIndex(Crc("In")).has_value());
    CHECK_FALSE(np::ExitPinIndex(Crc("Aborted")).has_value());
    CHECK_FALSE(np::ExitPinIndex(0).has_value());
}

TEST_CASE("pin names: an unknown pin has no name") {
    CHECK(np::PinName(0).empty());
    CHECK(np::PinName(Crc("NotAPinInTheTable")).empty());
}

TEST_CASE("events: EventName reads the top-level string Name") {
    CHECK(np::EventName(R"({"Name":"Kill","Value":{"RepositoryId":"x"}})") == "Kill");
    CHECK(np::EventName(R"({"Timestamp":1.5, "Name" : "MissionEnd"})") == "MissionEnd");
    CHECK(np::EventName(R"({"Name":""})").empty());
    CHECK(np::EventName(R"({"Value":{}})").empty());
    CHECK(np::EventName(R"({"Name":"Unterminated)").empty());
    CHECK(np::EventName(R"({"Name":42})").empty());
    CHECK(np::EventName("").empty());
}

TEST_CASE("events: the JSON is built only when a consumer or a log switch needs it") {
    // The events whose JSON a consumer reads, whatever the log switches say.
    for (const std::string_view s_Name : {"CpdSet", "ContractFailed", "exit_gate", "Evergreen_Mission_Data"}) {
        CAPTURE(s_Name);
        CHECK(np::EventTextNeeded(s_Name, false, false));
    }

    // Name-only consumers (the death, the mission end, the restart watch, the campaign).
    for (const std::string_view s_Name :
         {"Kill", "ContractEnd", "ContractStart", "EvergreenExitTriggered", "MissionCompleted_Event", "CampaignName"}) {
        CAPTURE(s_Name);
        CHECK_FALSE(np::EventTextNeeded(s_Name, false, false));
        CHECK(np::EventTextNeeded(s_Name, true, false));
        CHECK(np::EventTextNeeded(s_Name, false, true));
    }

    // A name that could not be read: the JSON is needed to log it.
    CHECK(np::EventTextNeeded("", false, false));
}

// The CpdSet's _Alerted keys with any value (false after an un-alert).
TEST_CASE("cpd keys: ScalarKeysWithSuffix finds scalar keys ending in the suffix") {
    using KeyValues = std::vector<std::pair<std::string_view, std::string_view>>;
    const auto found = [](std::string_view json, std::string_view suffix) {
        KeyValues result;

        for (const auto& entry : np::ScalarKeysWithSuffix(json, suffix))
            result.emplace_back(entry.key, entry.value);

        return result;
    };

    // An exit's CpdSet, plus an un-alerted territory.
    constexpr std::string_view cpd = R"({"Name":"CpdSet","Value":{"MildMeyer_MissionFailed":false,)"
                                     R"("MildWhist_MissionFailed":true,"MildWhist_Alerted":true,"X_Alerted":false,)"
                                     R"("MildSicbo_Alerted":false,"MildTrompo_MissionFailed":true}})";
    CHECK(found(cpd, "_Alerted") ==
          KeyValues {{"MildWhist_Alerted", "true"}, {"X_Alerted", "false"}, {"MildSicbo_Alerted", "false"}});
    CHECK(found(cpd, "_MissionFailed") == KeyValues {{"MildMeyer_MissionFailed", "false"},
                                                     {"MildWhist_MissionFailed", "true"},
                                                     {"MildTrompo_MissionFailed", "true"}});
    CHECK(found(cpd, "_Missing").empty());

    // Only keys ending in the suffix and longer than it; objects skipped.
    CHECK(found(R"({"_Alerted":true})", "_Alerted").empty());
    CHECK(found(R"({"A_Alerted_Count":2,"B_Alerted":null})", "_Alerted") == KeyValues {{"B_Alerted", "null"}});
    CHECK(found(R"({"A_Alerted":{"x":true}})", "_Alerted").empty());
    CHECK(found(R"({"A_Alerted":"true"})", "_Alerted") == KeyValues {{"A_Alerted", R"("true")"}});
    CHECK(found("", "_Alerted").empty());
}

TEST_CASE("cpd keys: ScalarKeysContaining finds scalar keys containing the part") {
    using KeyValues = std::vector<std::pair<std::string_view, std::string_view>>;
    const auto found = [](std::string_view json, std::string_view part) {
        KeyValues result;

        for (const auto& entry : np::ScalarKeysContaining(json, part))
            result.emplace_back(entry.key, entry.value);

        return result;
    };

    // As in a safehouse visit's CpdSet.
    constexpr std::string_view cpd = R"({"Name":"CpdSet","Value":{"MildWhist_MissionFailed":false,)"
                                     R"("MildWhist_Targets":1.000000,"CampaignTotalFailed":0.000000,)"
                                     R"("MildMeyer_Active":true,"MildTrompo_MissionFailed":true}})";
    CHECK(found(cpd, "Failed") == KeyValues {{"MildWhist_MissionFailed", "false"},
                                             {"CampaignTotalFailed", "0.000000"},
                                             {"MildTrompo_MissionFailed", "true"}});
    CHECK(found(cpd, "Missing").empty());
    CHECK(found(cpd, "").empty());

    // Strings keep their quotes; null and negative numbers are values too.
    CHECK(found(R"({"A_Failed":"x","B_Failed":null,"C_Failed":-2.5})", "Failed") ==
          KeyValues {{"A_Failed", R"("x")"}, {"B_Failed", "null"}, {"C_Failed", "-2.5"}});

    // A key that is the part itself, or contains it twice, is reported once.
    CHECK(found(R"({"Failed":1,"FailedFailed":2})", "Failed") == KeyValues {{"Failed", "1"}, {"FailedFailed", "2"}});

    // Objects and arrays are skipped; so are string values and array items
    // containing the part (they are not keys).
    CHECK(found(R"({"Failed_Obj":{"x":1},"Failed_List":[1,2],"Status":"MissionFailed","L":["Failed",1]})", "Failed")
              .empty());
    // The key inside a skipped object is still found.
    CHECK(found(R"({"Outer":{"In_Failed":true}})", "Failed") == KeyValues {{"In_Failed", "true"}});

    // At the end of the text, and malformed input.
    CHECK(found(R"("A_Failed":3)", "Failed").empty()); // no '{' or ',' before the key
    CHECK(found(R"({"A_Failed":3)", "Failed") == KeyValues {{"A_Failed", "3"}});
    CHECK(found(R"({"A_Failed":)", "Failed").empty());
    CHECK(found(R"({"A_Failed":"unterminated)", "Failed").empty());
    CHECK(found(R"({"A_Failed)", "Failed").empty());
    CHECK(found("Failed", "Failed").empty());
    CHECK(found("", "Failed").empty());
}

TEST_CASE("log: SplitChunks cuts text into chunks of at most the given size") {
    using Chunks = std::vector<std::string>;

    CHECK(np::SplitChunks("", 4).empty());
    CHECK(np::SplitChunks("abcdefgh", 4) == Chunks {"abcd", "efgh"});
    CHECK(np::SplitChunks("abcdefghij", 4) == Chunks {"abcd", "efgh", "ij"});
    CHECK(np::SplitChunks("abc", 1) == Chunks {"a", "b", "c"});
    CHECK(np::SplitChunks("abc", 3) == Chunks {"abc"});
    CHECK(np::SplitChunks("abc", 4'000) == Chunks {"abc"});

    const std::string text(10'001, 'x');
    const auto chunks = np::SplitChunks(text, 4'000);
    REQUIRE(chunks.size() == 3);
    CHECK(chunks[0].size() == 4'000);
    CHECK(chunks[1].size() == 4'000);
    CHECK(chunks[2].size() == 2'001);
    CHECK(chunks[0] + chunks[1] + chunks[2] == text);
}

TEST_CASE("debounce: one activation per window") {
    np::Debounce debounce(0.25);

    CHECK(debounce.Accept(10.0));
    CHECK_FALSE(debounce.Accept(10.014)); // a Steam Deck tap's second click
    CHECK_FALSE(debounce.Accept(10.249));
    CHECK(debounce.Accept(10.25));
    CHECK_FALSE(debounce.Accept(10.3));
    CHECK(debounce.Accept(11.0));
}

TEST_CASE("debounce: the first activation at time zero is accepted") {
    np::Debounce debounce(0.25);

    CHECK(debounce.Accept(0.0));
    CHECK_FALSE(debounce.Accept(0.1));
}

TEST_CASE("watch: kWatchedCount matches the table") {
    CHECK(np::WatchedEntities().size() == np::kWatchedCount);
}

TEST_CASE("watch: the watched ids are sorted and distinct") {
    const auto watched = np::WatchedEntities();

    for (size_t i = 1; i < watched.size(); ++i) {
        CAPTURE(i);
        CHECK(watched[i - 1].id < watched[i].id);
    }
}
