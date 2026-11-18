#include "doctest.h"

#include "ExitGuard.h"
#include "Territory.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>

namespace {

using np::BlockPair;
using np::ExitGuard;

// The index of a code in the table (it must be there).
int Index(std::string_view p_Code) {
    const auto s_Territories = np::Territories();
    const auto s_It = std::ranges::find(s_Territories, p_Code, &np::Territory::code);
    REQUIRE(s_It != s_Territories.end());
    return static_cast<int>(s_It - s_Territories.begin());
}

// "<Code>" for a mild scene, "<Code> hot" for a showdown, "<none>".
std::string CodeOf(std::optional<np::SceneTerritory> p_Territory) {
    if (!p_Territory)
        return "<none>";

    return std::string(np::Territories()[p_Territory->index].code) + (p_Territory->hot ? " hot" : "");
}

// An armed exit from a mission of p_Territory: the mission scene loaded, armed
// at 0, one mission-side block, its scene cleared, the next scene loaded.
void ExitFrom(ExitGuard& p_Guard, int p_Territory) {
    p_Guard.SetMissionTerritory(p_Territory);
    p_Guard.Arm(0);
    p_Guard.OnSignal(BlockPair::GateOut, true, false, 0);
    p_Guard.OnSceneCleared();
    p_Guard.OnSceneLoad();
}

} // namespace

TEST_CASE("territory: the table has 19 codes with distinct entity ids") {
    const auto territories = np::Territories();
    std::set<uint64_t> ids;

    CHECK(territories.size() == np::kTerritoryCount);
    CHECK(np::kTerritoryCount == 19);
    CHECK(std::ranges::is_sorted(territories, {}, &np::Territory::code));

    for (const auto& territory : territories) {
        CAPTURE(territory.code);
        CHECK_FALSE(territory.code.empty());
        CHECK(ids.insert(territory.isAlerted).second);
        CHECK(ids.insert(territory.isFailed).second);
    }

    // The safehouse brick's "<Code> Is Alerted" and "<Code> Is Failed" entities.
    CHECK(territories[Index("Sicbo")].isAlerted == 0x74781ad3eda1a769);
    CHECK(territories[Index("Sicbo")].isFailed == 0xb36bed1ac5937f17);
    CHECK(territories[Index("Mahjong")].isAlerted == 0x4d217d7286e2cdce);
    CHECK(territories[Index("Mahjong")].isFailed == 0x6e0f12881e85ad67);
    CHECK(territories[Index("Solitaire")].isAlerted == 0xcebe932859d561b4);
    CHECK(territories[Index("Solitaire")].isFailed == 0x778249bc41aa420f);
    CHECK(territories[Index("Whist")].isAlerted == 0x6dd55cf19fdc5fad);
    CHECK(territories[Index("Whist")].isFailed == 0xaea911b6b7c99b24);
}

TEST_CASE("territory: TerritoryAt returns null outside the table") {
    const auto s_Territories = np::Territories();
    REQUIRE(np::TerritoryAt(0) == &s_Territories.front());
    CHECK(np::TerritoryAt(static_cast<int>(s_Territories.size()) - 1) == &s_Territories.back());
    CHECK(np::TerritoryAt(static_cast<int>(s_Territories.size())) == nullptr);
    CHECK(np::TerritoryAt(np::kUnknownTerritory) == nullptr);
    CHECK(np::TerritoryAt(np::kNoUnalert) == nullptr);
}

TEST_CASE("unalert: the outcome follows the recorded territory") {
    CHECK(np::UnalertOutcomeFor(np::kNoUnalert) == np::UnalertOutcome::None);
    CHECK(np::UnalertOutcomeFor(np::kUnknownTerritory) == np::UnalertOutcome::UnknownTerritory);
    CHECK(np::UnalertOutcomeFor(0) == np::UnalertOutcome::Pending);
}

TEST_CASE("territory: a scene resource names its territory and heat") {
    // Real scene paths, including FreelancerRandomizer's full map variants, which stand in for mild missions.
    CHECK(CodeOf(np::TerritoryFromScene("assembly:/_pro/scenes/missions/Bangkok/scene_tiger_mild_sicbo.entity")) ==
          "Sicbo");
    CHECK(CodeOf(np::TerritoryFromScene("assembly:/_pro/scenes/missions/bangkok/scene_tiger_hot_sicbo.entity")) ==
          "Sicbo hot");
    CHECK(CodeOf(np::TerritoryFromScene("assembly:/_pro/scenes/missions/bangkok/mission_mild_sicbo.brick")) == "Sicbo");
    CHECK(CodeOf(np::TerritoryFromScene("assembly:/_PRO/Scenes/Missions/hokkaido/scene_snowcrane_mild_shogi.entity")) ==
          "Shogi");
    CHECK(CodeOf(np::TerritoryFromScene("assembly:/_pro/scenes/missions/theark/scene_magpie_mild_whist.entity")) ==
          "Whist");
    CHECK(CodeOf(np::TerritoryFromScene("assembly:/_pro/scenes/missions/elegant/scene_elegant_mild_sapo.entity")) ==
          "Sapo");
    CHECK(CodeOf(np::TerritoryFromScene("assembly:/_pro/scenes/missions/mumbai/scene_mongoose_mild_ludo.entity")) ==
          "Ludo");
    CHECK(CodeOf(np::TerritoryFromScene(
              "assembly:/_pro/scenes/missions/edgy/mission_fox/scene_edgy_hot_meyer.entity")) == "Meyer hot");
    CHECK(CodeOf(np::TerritoryFromScene("assembly:/_pro/scenes/missions/colombia/scene_hippo_mild_trompo.entity")) ==
          "Trompo");
    CHECK(CodeOf(np::TerritoryFromScene("assembly:/_pro/scenes/missions/wet/scene_wet_mild_mahjong.entity")) ==
          "Mahjong");
    CHECK(CodeOf(np::TerritoryFromScene("assembly:/_pro/scenes/missions/colorado_2/scene_bull_mild_spades.entity")) ==
          "Spades");
    CHECK(CodeOf(np::TerritoryFromScene(
              "assembly:/_pro/scenes/missions/ancestral/scene_ancestral_hot_bridge.entity")) == "Bridge hot");
    // Any case, no directory, a suffix after the code.
    CHECK(CodeOf(np::TerritoryFromScene("SCENE_TIGER_MILD_SICBO.ENTITY")) == "Sicbo");
    CHECK(CodeOf(np::TerritoryFromScene("scene_x_mild_solitaire_night")) == "Solitaire");

    // Every code is found.
    for (const auto& territory : np::Territories()) {
        CAPTURE(territory.code);
        CHECK(CodeOf(np::TerritoryFromScene("a/scene_x_mild_" + std::string(territory.code) + ".entity")) ==
              std::string(territory.code));
    }

    // The Landslide scene stands in for mild Sapienza.
    CHECK(CodeOf(np::TerritoryFromScene("assembly:/_pro/scenes/missions/coastaltown/_scene_mamba.entity")) == "Bingo");
    CHECK(CodeOf(np::TerritoryFromScene("assembly:/_PRO/Scenes/Missions/CoastalTown/_SCENE_MAMBA.entity")) == "Bingo");
    CHECK_FALSE(np::TerritoryFromScene("assembly:/_pro/scenes/missions/other/_scene_mamba.entity"));
    // So does The Author's scene_ebola.
    CHECK(CodeOf(np::TerritoryFromScene("assembly:/_pro/scenes/missions/coastaltown/scene_ebola.entity")) == "Bingo");
    CHECK(CodeOf(np::TerritoryFromScene("assembly:/_PRO/Scenes/Missions/CoastalTown/scene_ebola.entity")) == "Bingo");
    CHECK_FALSE(np::TerritoryFromScene("assembly:/_pro/scenes/missions/other/scene_ebola.entity"));
    // So does The Icon's _scene_copperhead.
    CHECK(CodeOf(np::TerritoryFromScene("assembly:/_pro/scenes/missions/coastaltown/_scene_copperhead.entity")) ==
          "Bingo");
    CHECK(CodeOf(np::TerritoryFromScene("ASSEMBLY:/_PRO/Scenes/Missions/CoastalTown/_Scene_Copperhead.entity")) ==
          "Bingo");
    CHECK_FALSE(np::TerritoryFromScene("assembly:/_pro/scenes/missions/other/_scene_copperhead.entity"));
    // The Marrakesh night level stands in for mild Marrakesh.
    CHECK(CodeOf(np::TerritoryFromScene("assembly:/_pro/scenes/missions/marrakesh/_scene_python.entity")) == "Mancala");
    CHECK(CodeOf(np::TerritoryFromScene("assembly:/_pro/scenes/missions/Marrakesh/_SCENE_PYTHON.entity")) == "Mancala");
    CHECK_FALSE(np::TerritoryFromScene("assembly:/_pro/scenes/missions/marrakesh/_scene_python_hellebore.entity"));
    CHECK_FALSE(np::TerritoryFromScene("assembly:/_pro/scenes/missions/other/_scene_python.entity"));
    // The Patient Zero outbreak level stands in for mild Hokkaido.
    CHECK(CodeOf(np::TerritoryFromScene("assembly:/_pro/scenes/missions/hokkaido/_scene_flu.entity")) == "Shogi");
    CHECK(CodeOf(np::TerritoryFromScene("assembly:/_PRO/Scenes/Missions/Hokkaido/_scene_flu.entity")) == "Shogi");
    CHECK_FALSE(np::TerritoryFromScene("assembly:/_pro/scenes/missions/other/_scene_flu.entity"));

    // The later marker decides.
    CHECK(CodeOf(np::TerritoryFromScene("scene_hot_x_mild_sapo.entity")) == "Sapo");
    CHECK(CodeOf(np::TerritoryFromScene("scene_mild_x_hot_sapo.entity")) == "Sapo hot");

    // Not a mission of a known territory.
    CHECK_FALSE(np::TerritoryFromScene("assembly:/_pro/scenes/missions/snug/scene_vanilla.entity"));
    CHECK_FALSE(np::TerritoryFromScene("assembly:/_PRO/Scenes/Frontend/MainMenu.entity"));
    CHECK_FALSE(np::TerritoryFromScene("assembly:/_pro/scenes/missions/x/scene_x_mild_roulette.entity"));
    CHECK_FALSE(np::TerritoryFromScene("assembly:/_pro/scenes/missions/sicbo/scene_tiger_sicbo.entity"));
    CHECK_FALSE(np::TerritoryFromScene("assembly:/_pro/scenes/missions/x/scene_x_mild_.entity"));
    CHECK_FALSE(np::TerritoryFromScene("assembly:/_pro/scenes/missions/x_mild_sicbo/scene_x.entity")); // directory only
    CHECK_FALSE(np::TerritoryFromScene(""));
}

// The exited mission's territory is handed out once, during the protected
// safehouse visit, at least kUnalertDelayMs after it reached playing.
TEST_CASE("unalert: taken once in the protected safehouse visit, after the delay") {
    ExitGuard guard;
    const int sicbo = Index("Sicbo");

    CHECK(guard.PendingUnalert() == np::kNoUnalert);
    ExitFrom(guard, sicbo);
    CHECK(guard.PendingUnalert() == sicbo);

    // Not before the safehouse plays (the main menu playing does not count).
    CHECK(guard.TakeUnalert(100'000) == np::kNoUnalert);
    CHECK(guard.OnScenePlaying(false, true, 1'000) == ExitGuard::PlayingEffect::None);
    CHECK(guard.TakeUnalert(100'000) == np::kNoUnalert);

    CHECK(guard.OnScenePlaying(true, false, 10'000) == ExitGuard::PlayingEffect::SafehousePlaying);
    CHECK(guard.TakeUnalert(10'000) == np::kNoUnalert);
    CHECK(guard.TakeUnalert(10'000 + np::kUnalertDelayMs - 1) == np::kNoUnalert);
    // A second playing in the same visit does not move the start.
    CHECK(guard.OnScenePlaying(true, false, 50'000) == ExitGuard::PlayingEffect::None);
    CHECK(guard.PendingUnalert() == sicbo);

    CHECK(guard.TakeUnalert(10'000 + np::kUnalertDelayMs) == sicbo);
    CHECK(guard.PendingUnalert() == np::kNoUnalert);
    CHECK(guard.TakeUnalert(20'000) == np::kNoUnalert); // once

    // The blocks are unchanged by it.
    CHECK(guard.OnSignal(BlockPair::SafehouseCampaign, false, true, 20'000).block);
    CHECK(guard.OnSignal(BlockPair::SafehousePick, false, true, 20'000).block);
}

// Only the first block records the territory; a mission whose territory is
// not in the table records kUnknownTerritory; no block, no un-alert.
TEST_CASE("unalert: only the first block of an exit records the territory") {
    ExitGuard guard;
    const int sicbo = Index("Sicbo");

    guard.SetMissionTerritory(sicbo);
    guard.Arm(0);
    CHECK(guard.PendingUnalert() == np::kNoUnalert); // armed, nothing blocked
    guard.OnSignal(BlockPair::GateOut, true, false, 0);
    CHECK(guard.PendingUnalert() == sicbo);

    // Later blocks in the same exit do not change it.
    guard.SetMissionTerritory(Index("Whist"));
    guard.OnSignal(BlockPair::ClearInventory, true, false, 0);
    CHECK(guard.PendingUnalert() == sicbo);

    ExitGuard unknown;
    ExitFrom(unknown, np::kUnknownTerritory);
    CHECK(unknown.PendingUnalert() == np::kUnknownTerritory);
    unknown.OnScenePlaying(true, false, 0);
    CHECK(unknown.TakeUnalert(np::kUnalertDelayMs) == np::kUnknownTerritory);

    // Negative values other than unknown are unknown too.
    ExitGuard negative;
    ExitFrom(negative, -7);
    CHECK(negative.PendingUnalert() == np::kUnknownTerritory);

    // Armed, no block (a restart or timeout): nothing pending.
    ExitGuard noBlock;
    noBlock.SetMissionTerritory(sicbo);
    noBlock.Arm(0);
    noBlock.OnSceneCleared();
    noBlock.OnSceneLoad();
    noBlock.OnScenePlaying(true, false, 0);
    CHECK(noBlock.PendingUnalert() == np::kNoUnalert);
    CHECK(noBlock.TakeUnalert(100'000) == np::kNoUnalert);

    // A genuine failure (not armed) never records one.
    ExitGuard genuine;
    genuine.SetMissionTerritory(sicbo);
    CHECK_FALSE(genuine.OnSignal(BlockPair::GateOut, true, false, 0).block);
    CHECK(genuine.PendingUnalert() == np::kNoUnalert);
}

// Dropped with the safehouse bits: the safehouse cleared first (left within
// the delay), another scene playing first, unload (quitting).
TEST_CASE("unalert: dropped with the safehouse bits") {
    const int sicbo = Index("Sicbo");

    ExitGuard left;
    ExitFrom(left, sicbo);
    left.OnScenePlaying(true, false, 0);
    CHECK(left.OnSafehouseCleared());
    CHECK(left.PendingUnalert() == np::kNoUnalert);
    CHECK(left.TakeUnalert(100'000) == np::kNoUnalert);
    // The next (unprotected) visit gets nothing.
    CHECK(left.OnScenePlaying(true, false, 200'000) == ExitGuard::PlayingEffect::None);
    CHECK(left.TakeUnalert(300'000) == np::kNoUnalert);

    ExitGuard elsewhere;
    ExitFrom(elsewhere, sicbo);
    CHECK(elsewhere.OnScenePlaying(false, false, 0) == ExitGuard::PlayingEffect::FlagsCleared);
    CHECK(elsewhere.PendingUnalert() == np::kNoUnalert);

    ExitGuard unloaded;
    ExitFrom(unloaded, sicbo);
    CHECK(unloaded.Unload().safehouseCleared);
    CHECK(unloaded.PendingUnalert() == np::kNoUnalert);
}

// The next armed exit replaces it; a visit whose campaign bit is gone (the
// bits were cleared) hands nothing out.
TEST_CASE("unalert: the next exit replaces it") {
    ExitGuard guard;
    ExitFrom(guard, Index("Sicbo"));
    guard.OnScenePlaying(true, false, 0);
    CHECK(guard.TakeUnalert(np::kUnalertDelayMs) == Index("Sicbo"));
    guard.OnSafehouseCleared();

    guard.SetMissionTerritory(Index("Trompo"));
    guard.Arm(20'000);
    guard.OnSignal(BlockPair::PipeOut, true, false, 20'000);
    CHECK(guard.PendingUnalert() == Index("Trompo"));
    guard.OnSceneCleared();
    guard.OnSceneLoad();
    CHECK(guard.TakeUnalert(100'000) == np::kNoUnalert); // the new visit has not played yet
    guard.OnScenePlaying(true, false, 30'000);
    CHECK(guard.TakeUnalert(30'000 + np::kUnalertDelayMs) == Index("Trompo"));
}

TEST_CASE("unalert: the alerted CPD key of a code") {
    CHECK(np::AlertedCpdKey("Sicbo") == "MildSicbo_Alerted");
    CHECK(np::AlertedCpdKey("Solitaire") == "MildSolitaire_Alerted");
}

// The lookup is retried until at least 30 attempts were made and 2 s passed.
TEST_CASE("unalert: retries end after 30 attempts and 2 seconds") {
    CHECK(np::kUnalertRetryFrames == 30);
    CHECK(np::kUnalertRetryMs == 2'000);
    CHECK(np::UnalertRetryAllowed(1, 0));
    CHECK(np::UnalertRetryAllowed(29, 5'000));  // too few attempts yet
    CHECK(np::UnalertRetryAllowed(100, 1'999)); // too little time yet
    CHECK_FALSE(np::UnalertRetryAllowed(30, 2'000));
    CHECK_FALSE(np::UnalertRetryAllowed(500, 10'000));
}

// A showdown (hot) mission records no territory, but the safehouse blocks
// still apply.
TEST_CASE("unalert: never for a showdown") {
    ExitGuard guard;
    ExitFrom(guard, np::kNoUnalert);
    CHECK(guard.PendingUnalert() == np::kNoUnalert);
    CHECK(guard.OnScenePlaying(true, false, 0) == ExitGuard::PlayingEffect::SafehousePlaying);
    CHECK(guard.TakeUnalert(100'000) == np::kNoUnalert);
    CHECK(guard.OnSignal(BlockPair::SafehouseCampaign, false, true, 0).block);

    // The next regular mission's exit records its territory again.
    guard.OnSafehouseCleared();
    ExitFrom(guard, Index("Sicbo"));
    CHECK(guard.PendingUnalert() == Index("Sicbo"));
}

// The mission's start event says whether its location was alerted when the
// mission began.
TEST_CASE("unalert: the start event says whether the mission began alerted") {
    using np::AlertedAtStart;
    // A mild Mahjong mission that started alerted.
    constexpr std::string_view kAlerted =
        R"({"Timestamp":0.000000,"Name":"Evergreen_Mission_Data","ContractSessionId":"x","ContractId":"y",)"
        R"("Value":{"DifficultyRank":2,"MissionAlerted":true,"IsHot":false,"IsMild":true,"CrimeType":0,)"
        R"("Hardcore":false},"UserId":"u","SessionId":"s","Origin":"gameclient","Id":"i"})";
    constexpr std::string_view kNotAlerted =
        R"({"Timestamp":0.000000,"Name":"Evergreen_Mission_Data","Value":{"DifficultyRank":1,)"
        R"("MissionAlerted":false,"IsHot":false,"IsMild":true}})";

    CHECK(np::MissionAlertedAtStart(kAlerted) == AlertedAtStart::Yes);
    CHECK(np::MissionAlertedAtStart(kNotAlerted) == AlertedAtStart::No);
    // Other events, or no readable flag: unknown.
    CHECK(np::MissionAlertedAtStart(R"({"Name":"CpdSet","Value":{"MissionAlerted":true}})") == AlertedAtStart::Unknown);
    CHECK(np::MissionAlertedAtStart(R"({"Name":"Evergreen_Mission_Data","Value":{"IsHot":false}})") ==
          AlertedAtStart::Unknown);
    CHECK(np::MissionAlertedAtStart(R"({"Name":"Evergreen_Mission_Data","Value":{"MissionAlerted":1}})") ==
          AlertedAtStart::Unknown);
    CHECK(np::MissionAlertedAtStart("") == AlertedAtStart::Unknown);
}

TEST_CASE("unalert: alerted-at-start labels") {
    CHECK(np::AlertedAtStartLabel(np::AlertedAtStart::Yes) == "yes");
    CHECK(np::AlertedAtStartLabel(np::AlertedAtStart::No) == "no");
    CHECK(np::AlertedAtStartLabel(np::AlertedAtStart::Unknown) == "unknown");
}

// The first block records the mission's alerted-at-start next to its
// territory; each mission scene load starts it unknown again.
TEST_CASE("unalert: the first block records alerted-at-start") {
    using np::AlertedAtStart;
    const int mahjong = Index("Mahjong");

    ExitGuard guard;
    CHECK(guard.UnalertAlertedAtStart() == AlertedAtStart::Unknown);
    guard.SetMissionTerritory(mahjong);
    guard.SetMissionAlertedAtStart(AlertedAtStart::Yes);
    guard.Arm(0);
    CHECK(guard.UnalertAlertedAtStart() == AlertedAtStart::Unknown); // nothing blocked yet
    guard.OnSignal(BlockPair::GateOut, true, false, 0);
    CHECK(guard.PendingUnalert() == mahjong);
    CHECK(guard.UnalertAlertedAtStart() == AlertedAtStart::Yes);

    // The next mission's load and start do not change the exit's record.
    guard.OnSceneCleared();
    guard.OnSceneLoad();
    guard.SetMissionTerritory(Index("Sicbo"));
    guard.SetMissionAlertedAtStart(AlertedAtStart::No);
    CHECK(guard.UnalertAlertedAtStart() == AlertedAtStart::Yes);

    // A mission load resets it: no start event, unknown.
    ExitGuard noEvent;
    noEvent.SetMissionTerritory(mahjong);
    noEvent.SetMissionAlertedAtStart(AlertedAtStart::No);
    noEvent.SetMissionTerritory(mahjong); // the next mission (or a restart) loads
    noEvent.Arm(0);
    noEvent.OnSignal(BlockPair::GateOut, true, false, 0);
    CHECK(noEvent.UnalertAlertedAtStart() == AlertedAtStart::Unknown);

    // Restored from the pending-exit file.
    ExitGuard restored;
    restored.RestoreSafehouse(mahjong, AlertedAtStart::No);
    CHECK(restored.PendingUnalert() == mahjong);
    CHECK(restored.UnalertAlertedAtStart() == AlertedAtStart::No);
}
