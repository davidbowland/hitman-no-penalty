#include "Territory.h"

#include "EntityIds.h"
#include "Text.h"
#include "Watch.h"

#include <algorithm>
#include <array>

namespace np {

namespace {

constexpr std::array<Territory, kTerritoryCount> kTerritories {{
    {"Bingo", kBingoIsAlerted, kBingoIsFailed},
    {"Blackjack", kBlackjackIsAlerted, kBlackjackIsFailed},
    {"Bridge", kBridgeIsAlerted, kBridgeIsFailed},
    {"Chess", kChessIsAlerted, kChessIsFailed},
    {"Craps", kCrapsIsAlerted, kCrapsIsFailed},
    {"Hilo", kHiloIsAlerted, kHiloIsFailed},
    {"Ludo", kLudoIsAlerted, kLudoIsFailed},
    {"Mahjong", kMahjongIsAlerted, kMahjongIsFailed},
    {"Mancala", kMancalaIsAlerted, kMancalaIsFailed},
    {"Meyer", kMeyerIsAlerted, kMeyerIsFailed},
    {"Pinochle", kPinochleIsAlerted, kPinochleIsFailed},
    {"Poker", kPokerIsAlerted, kPokerIsFailed},
    {"Sapo", kSapoIsAlerted, kSapoIsFailed},
    {"Shogi", kShogiIsAlerted, kShogiIsFailed},
    {"Sicbo", kSicboIsAlerted, kSicboIsFailed},
    {"Solitaire", kSolitaireIsAlerted, kSolitaireIsFailed},
    {"Spades", kSpadesIsAlerted, kSpadesIsFailed},
    {"Trompo", kTrompoIsAlerted, kTrompoIsFailed},
    {"Whist", kWhistIsAlerted, kWhistIsFailed},
}};

static_assert(std::ranges::is_sorted(kTerritories, {}, &Territory::code));
static_assert(std::ranges::adjacent_find(kTerritories, {}, &Territory::code) == kTerritories.end());

// FreelancerRandomizer's stand-in scenes (see TerritoryFromScene), lower case,
// after "assembly:/_pro/scenes/missions". Landslide, Author and Icon: mild Bingo.
constexpr std::string_view kLandslideSceneTail = "/coastaltown/_scene_mamba.entity";
constexpr std::string_view kAuthorSceneTail = "/coastaltown/scene_ebola.entity";
constexpr std::string_view kIconSceneTail = "/coastaltown/_scene_copperhead.entity";
constexpr size_t kBingoIndex = 0;
static_assert(kTerritories[kBingoIndex].code == "Bingo");
// Marrakesh night: mild Mancala.
constexpr std::string_view kMarrakeshNightSceneTail = "/marrakesh/_scene_python.entity";
constexpr size_t kMancalaIndex = 8;
static_assert(kTerritories[kMancalaIndex].code == "Mancala");
// Patient Zero: mild Shogi.
constexpr std::string_view kPatientZeroSceneTail = "/hokkaido/_scene_flu.entity";
constexpr size_t kShogiIndex = 13;
static_assert(kTerritories[kShogiIndex].code == "Shogi");

bool EqualsIgnoreCase(std::string_view p_Lower, std::string_view p_Code) {
    return p_Lower.size() == p_Code.size() && ToLower(p_Code) == p_Lower;
}

} // namespace

std::span<const Territory> Territories() {
    return kTerritories;
}

const Territory* TerritoryAt(int p_Index) {
    return p_Index >= 0 && static_cast<size_t>(p_Index) < kTerritories.size() ? &kTerritories[p_Index] : nullptr;
}

std::optional<SceneTerritory> TerritoryFromScene(std::string_view p_Scene) {
    const std::string s_Lower = ToLower(p_Scene);

    // FreelancerRandomizer's stand-in scenes.
    if (s_Lower.ends_with(kLandslideSceneTail) || s_Lower.ends_with(kAuthorSceneTail) ||
        s_Lower.ends_with(kIconSceneTail))
        return SceneTerritory {kBingoIndex, false};

    if (s_Lower.ends_with(kMarrakeshNightSceneTail))
        return SceneTerritory {kMancalaIndex, false};

    if (s_Lower.ends_with(kPatientZeroSceneTail))
        return SceneTerritory {kShogiIndex, false};

    const size_t s_Slash = s_Lower.find_last_of("/\\");
    std::string_view s_Name = s_Lower;

    if (s_Slash != std::string::npos)
        s_Name.remove_prefix(s_Slash + 1);

    s_Name = s_Name.substr(0, s_Name.find('.'));

    // The later of the two markers ("_mild_" or "_hot_").
    size_t s_At = std::string_view::npos;
    bool s_Hot = false;

    for (const std::string_view s_Marker : {std::string_view("_mild_"), std::string_view("_hot_")}) {
        const size_t s_Found = s_Name.rfind(s_Marker);

        if (s_Found != std::string_view::npos && (s_At == std::string_view::npos || s_Found + s_Marker.size() > s_At)) {
            s_At = s_Found + s_Marker.size();
            s_Hot = s_Marker == "_hot_";
        }
    }

    if (s_At == std::string_view::npos)
        return std::nullopt;

    const std::string_view s_Code = s_Name.substr(s_At, s_Name.find('_', s_At) - s_At);

    for (size_t i = 0; i < kTerritories.size(); ++i) {
        if (EqualsIgnoreCase(s_Code, kTerritories[i].code))
            return SceneTerritory {i, s_Hot};
    }

    return std::nullopt;
}

std::string AlertedCpdKey(std::string_view p_Code) {
    return "Mild" + std::string(p_Code) + "_Alerted";
}

std::string MissionFailedCpdKey(std::string_view p_Code) {
    return "Mild" + std::string(p_Code) + "_MissionFailed";
}

std::string_view AlertedAtStartLabel(AlertedAtStart p_Value) {
    switch (p_Value) {
        case AlertedAtStart::Yes: return "yes";
        case AlertedAtStart::No: return "no";
        case AlertedAtStart::Unknown: break;
    }

    return "unknown";
}

AlertedAtStart MissionAlertedAtStart(std::string_view p_Json) {
    if (EventName(p_Json) != "Evergreen_Mission_Data")
        return AlertedAtStart::Unknown;

    for (const JsonKeyValue& s_Entry : ScalarKeysContaining(p_Json, "MissionAlerted")) {
        if (s_Entry.key != "MissionAlerted")
            continue;

        if (s_Entry.value == "true")
            return AlertedAtStart::Yes;

        if (s_Entry.value == "false")
            return AlertedAtStart::No;
    }

    return AlertedAtStart::Unknown;
}

bool UnalertRetryAllowed(uint32_t p_Attempts, int64_t p_ElapsedMs) {
    return p_Attempts < kUnalertRetryFrames || p_ElapsedMs < kUnalertRetryMs;
}

} // namespace np
