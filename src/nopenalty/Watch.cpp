#include "Watch.h"

#include "ExitBlocks.h"
#include "Pins.h"

#include <algorithm>
#include <array>

namespace np {

namespace {

// Ids come from the game's brick graphs and are named after their entities
// there. "mission" is evergreen_setup.brick and "safehouse" is
// snug/mission_vanilla.brick. Must stay sorted by id; the static_asserts below
// check that and that every id another feature depends on is present.
constexpr std::array<WatchedEntity, kWatchedCount> kWatched {{
    {kLostHotCheck, "safehouse: \"15 Check if lost hot\" (spawn choice; its Poll is sent in place of a blocked "
                    "\"Wounded\" PollTrue)"},
    {0x0ad3ee89729ff6a8, "mission: \"Adjust Money on abort\""},
    {kClearTransientItems, "mission: \"Clear transient items\" (into \"Transient items\" Clear: the Freelancer tools)"},
    {0x1983e7fa655630a1, "mission: \"FailOnExitToMenu_Trigger_01\""},
    {kPickOnce, "safehouse: \"Pick Once\" (into \"RandomSelector\" Pick)"},
    {0x1d625dcfbfeab59a, "safehouse: \"Helper_Evergreen_SetAlerted_Mahjong\""},
    {0x21e5d65712359e76, "mission: SignalGate_Void after \"Lost_Merces\""},
    {0x2344f2ed6b5ddfe7, "mission: \"10_ExittoMenu_Reset\""},
    {kCampaignStepValue, "mission: \"CPD_CampaignStep\" (campaign progress probe)"},
    {kReturnedToSafehouse, "mission: \"ReturnedToSafehouse\""},
    {0x2a7939b184bec650, "safehouse: \"Done\" (after a Helper_Evergreen_SetAlerted SetAlerted)"},
    {0x2b24a41c0d929515, "mission: merces m_nValue"},
    {kAnyCampaignFailCondition, "safehouse: \"AnyCampaignFailCondition\" (campaign-reset condition list m_aValues)"},
    {0x2ea468ad87959a15, "safehouse: \"Helper_Evergreen_SetAlerted_Meyer\""},
    {kDeathOutcomeEntity, "exit: ExitToMenu sender (ZEntity)"},
    {kHardcoreToggle, "safehouse: enableHardcore/disableHardcore sender"},
    {kCampaignProgressValue, "mission: \"CPD_CampaignProgress\" (campaign progress probe)"},
    {kWoundedCpd, "mission: CPD bool \"Wounded\" (death probe)"},
    {kCheckLostMild, "mission: \"12 Check if Lost Mild\" (PollTrue: Diana's mission-failed line)"},
    {0x482270737ab4f7ca, "safehouse: \"SignalPipe_Conditional_Void\" (into \"ProbabilitySwitch 4\")"},
    {kPauseExitSender, "mission: failure sender \"EventChannelReceiver_void_02\""},
    {0x5b614a75a503f4a6, "mission: \"CPD MyMoney\""},
    {0x6ba3ea687053e568, "mission: \"ValueBool_Set\" after \"EventChannelReceiver_Failure\""},
    {kAbortMoneyPipe, "mission: \"SignalPipe_Void_01\""},
    {0x700850ebf860b52a, "safehouse: \"Save seed to avoid exploit\" (the hardcore toggle's seed save)"},
    {0x7200e79e9d34857f, "safehouse: \"CPD_TotalFailed\" (into \"Previous Failed\")"},
    {kIncCampaignTotalFailed, "safehouse: \"Inc_CampaignTotalFailed\""},
    {0x7ac9b50e78c072ee, "mission: failure sender \"EventChannelReceiver_bool\""},
    {0x7b1086981415a28a, "mission: merces reset SetValue 0 receiver"},
    {kAlertSwitch, "safehouse: \"ProbabilitySwitch 4\" (pin connections into the Helper_Evergreen_SetAlerted "
                   "entities)"},
    {kAbortItemsTimer, "safehouse: \"Reset items lost on wounded after one frame\" (Out into the campaign abortion "
                       "item iterator)"},
    {0x813d32486bbf00dd, "mission: merces reset SetValue 0 sender"},
    {0x8205f1901d2bc964, "safehouse: \"NumberOfMissionsLeft\" (alert pick PollTrue/PollFalse sender)"},
    {kCheckHotLost, "mission: \"15 Check if Hot Lost\" (PollTrue: Diana's campaign-lost line)"},
    {kHotFailedSender, "mission: failure sender \"HotFailed\""},
    {0x8b148d5431f447fb, "safehouse: \"Set New Alerted\""},
    {0x8c5afcdfa92c8e0f, "mission: failure chain \"VoidSignalOnce_Simple\""},
    {kSafehouseHardcoreEnabled, "safehouse: \"HardcoreEnabled\" (set by the hardcore toggle)"},
    {0x8f7454f49ca226f9, "safehouse: \"Helper_Evergreen_SetAlerted_Bridge\""},
    {0x8ff914e68e4c9925, "safehouse: \"Previous Failed\""},
    {kFailureReceiver, "mission: \"EventChannelReceiver_Failure\" (likely sets \"Mission_Failed\")"},
    {0x95f3f7d39b65e321, "safehouse: \"Campaign selected\" (SetFalse by the hardcore toggle and AbortCampaign)"},
    {kClearInventoryItems, "mission: \"Clear inventory items\""},
    {0xa01d90ac5cfdea85, "mission: inventory-clear event token"},
    {kPollWounded, "mission: \"Poll Wounded\" (PollTrue: Diana's wounded line)"},
    {kLocationPenalty, "mission: CPD bool \"LocationPenalty\""},
    {kDeathFailureSender, "mission: failure sender \"EventChannelReceiver_ValueBool\""},
    {kAlertedFailedSender, "mission: failure sender \"AlertedFailed\""},
    {0xad2d70864482cc56, "mission: \"Lost_Merces\""},
    {kProgressHelper, "mission: \"zevergreencampaignprogresshelperentity\" (campaign progress helper)"},
    {kMissionEndedSender, "mission: \"EventChannelReceiver_bool\" (EventReceived into the progress helper's "
                          "MissionEnded)"},
    {kCheckCampaignFail, "safehouse: \"CheckCampaignFail\""},
    {0xba3d52df6d5f0481, "safehouse: \"Helper_Evergreen_SetAlerted_Sapo\""},
    {kPickTwice, "safehouse: \"Pick Twice\" (into \"RandomSelector\" Pick)"},
    {0xc8743eefaa75c8bc, "mission: \"EventChannelReceiver_Success\""},
    {0xca5641085660aab9, "safehouse: \"Repick\" (into \"SignalPipe_Conditional_Void\")"},
    {0xccbc4200ef05b4d5, "mission: \"EventReceiver_void_AbortedCampaign\""},
    {0xcd183c8064877004, "mission: failure sender \"EventChannelReceiver_void\""},
    {kFailedCheck, "safehouse: \"IfCurrentFailedIsHigher\" (into the alert pick)"},
    {0xd74bc3657de86273, "safehouse: \"Helper_Evergreen_SetAlerted_Bingo\""},
    {0xd99a5f3706c45117, "safehouse: \"Helper_Evergreen_SetAlerted_Ludo\""},
    {0xdc767abe209c0c45, "safehouse: \"Helper_Evergreen_SetAlerted_Chess\""},
    {0xde5379242edf3fc7, "mission: merces ValueInt_Operation (divide)"},
    {kMissionSuccessEntity, "mission: CPD bool \"Mission_Success\""},
    {0xe09f24c205544fd5, "safehouse: \"Helper_Evergreen_SetAlerted_Trompo\""},
    {kCheckAlertedLost, "mission: \"17 Check if Alerted Lost\" (PollTrue: Diana's campaign-lost line)"},
    {0xe2c458cafa1264e9, "safehouse: second \"IfCurrentFailedIsHigher\" (into \"Set New Alerted\", "
                         "\"IncCurrentFailed\", \"MissionWasJustFailed\")"},
    {0xe4feb4d6654d666e, "safehouse: \"Remove item if lost on wounded\""},
    {0xe99140a122094b8e, "mission: \"ValueBool_Set\" after \"EventChannelReceiver_Success\""},
    {0xec6621ea7fbec5cb, "safehouse: \"IncCurrentFailed\""},
    {0xedcffb1b8d7c1847, "mission: \"Inventory items\""},
    {kFailureGate, "mission: SignalGate_Void (failure inputs)"},
    {kMissionFailedEntity, "mission: CPD bool \"Mission_Failed\""},
    {kSafehouseWounded, "safehouse: \"Wounded\" (PollTrue: the wounded outfit and the infirmary spawn)"},
    {0xf4274167013c1c40, "safehouse: \"MissionWasJustFailed\""},
    {0xf8e334d66a864fcc, "safehouse: \"Helper_Evergreen_SetAlerted_Craps\""},
    {0xf90d74abccb790e7, "safehouse: \"RandomSelector\" (OnPickDone into \"Inc_CampaignTotalFailed\")"},
    {kCampaignAborter, "safehouse: AbortCampaign sender"},
    // About 215 signals per safehouse departure.
    {0xfcadba6d99c6bbbf, "safehouse: \"Safehouse item persistence\"", "fcad item persistence"},
    {0xff64868a26ab04e5, "mission: \"Poll Hardcore\""},
    {0xff76c59a1c5777f2, "mission: \"Mission_Failed_or_Wounded\" (death probe)"},
}};

static_assert(std::ranges::is_sorted(kWatched, {}, &WatchedEntity::id));
static_assert(std::ranges::adjacent_find(kWatched, {}, &WatchedEntity::id) == kWatched.end());

// The first four are CPD bools; AlertedFailed and HotFailed are failure
// senders that carry an m_bValue.
constexpr std::array<MissionFlag, 6> kMissionFlags {{
    {kMissionFailedEntity, "Mission_Failed"},
    {kMissionSuccessEntity, "Mission_Success"},
    {kLocationPenalty, "LocationPenalty"},
    {kReturnedToSafehouse, "ReturnedToSafehouse"},
    {kAlertedFailedSender, "AlertedFailed"},
    {kHotFailedSender, "HotFailed"},
}};

constexpr std::array<ProgressProbeEntity, kProgressProbeCount> kProgressProbe {{
    {kMissionEndedSender, "EventChannelReceiver_bool (into MissionEnded)"},
    {kProgressHelper, "progress helper"},
    {kCampaignStepValue, "CPD_CampaignStep"},
    {kCampaignProgressValue, "CPD_CampaignProgress"},
}};

constexpr bool IsWatchedId(uint64_t p_Id) {
    return std::ranges::binary_search(kWatched, p_Id, {}, &WatchedEntity::id);
}

// Every id of p_Table (p_Id of each entry) is in kWatched.
template <class Table, class Id>
constexpr bool AllWatched(const Table& p_Table, Id p_Id) {
    return std::ranges::all_of(p_Table, IsWatchedId, p_Id);
}

// The pin hook (NoPenalty::OnPin) returns at its watched check before it
// looks at anything below, so each of these must be watched or its feature
// silently never runs.
static_assert(AllWatched(kMissionFlags, &MissionFlag::id), "a mission flag is not watched");
static_assert(AllWatched(kProgressProbe, &ProgressProbeEntity::id), "a progress probe entity is not watched");
static_assert(AllWatched(kBlocks, &BlockEntry::entityId), "a blocked entity is not watched");
static_assert(AllWatched(kArrivalBlocks, &ArrivalEntry::entityId), "an arrival-blocked entity is not watched");

// The exit's other signals: the pause exit's sender (auto-arm), the progress
// helper's MissionEnded sender (blocked to keep a mission playable), the
// failed count's check and counter (the mod's Increment and its echo), and
// the infirmary's replacement, whose Poll the mod sends and tags as its own.
static_assert(IsWatchedId(kPauseExitSender));
static_assert(IsWatchedId(kMissionEndedSender));
static_assert(IsWatchedId(kFailedCheck));
static_assert(IsWatchedId(kIncCampaignTotalFailed));
static_assert(IsWatchedId(kLostHotCheck));

// The un-alert's campaign checks (their OnFalse after the un-alert).
static_assert(IsWatchedId(kAnyCampaignFailCondition));
static_assert(IsWatchedId(kCheckCampaignFail));

// The hardcore toggle and Abort Campaign (np::ToggleSignalOf).
static_assert(IsWatchedId(kHardcoreToggle));
static_assert(IsWatchedId(kCampaignAborter));
static_assert(IsWatchedId(kAbortItemsTimer));
static_assert(IsWatchedId(kAbortMoneyPipe));

// 47's death (np::DeathPinOf).
static_assert(IsWatchedId(kDeathOutcomeEntity));
static_assert(IsWatchedId(kDeathFailureSender));

// Not required: the prestige failure and the hardcore state
// (np::IsPrestigeFailSignal, np::HardcoreFromPin; most of their entities are
// not watched), the payout HUD's "MissionFailed" (kPayoutFailedChanged) and
// the tools' list (kTransientItemsList) are checked before the watched check.

constexpr PinNameEntry Pin(std::string_view p_Name) {
    return {PinId(p_Name), p_Name};
}

// clang-format off: a table, laid out by hand
constexpr std::array<PinNameEntry, 50> kPinNames {{
    Pin("AbortCampaign"), Pin("In"),          Pin("Out"),         Pin("PollTrue"),        Pin("PollFalse"),
    Pin("SetValue"),      Pin("RestartLevel"), Pin("enableHardcore"), Pin("disableHardcore"), Pin("Aborted"),
    Pin("Failed"),        Pin("Completed"),   Pin("Start"),       Pin("Stop"),            Pin("Activate"),
    Pin("Deactivate"),    Pin("MissionEnded"), Pin("SafehouseReturn"), Pin("Generate"),   Pin("ForceUpdate"),
    Pin("Reset"),         Pin("Save"),        Pin("Pickup"),      Pin("Added"),           Pin("Value"),
    Pin("OnTrue"),        Pin("OnFalse"),     Pin("Trigger"),     Pin("Enable"),          Pin("Disable"),
    Pin("LoadScene"),     Pin("QuitGame"),    Pin("AbortMission"), Pin("Abort"),          Pin("ExitToMenu"),
    Pin("Input"),         Pin("Output1"),     Pin("Output2"),     Pin("Pick"),            Pin("OnPickDone"),
    Pin("Increment"),     Pin("Out01"),       Pin("Out02"),       Pin("Poll"),            Pin("SetAlerted"),
    Pin("Not_AANP"),      Pin("IsFailed"),    Pin("SetFalse"),    Pin("SetTrue"),         Pin("WriteBool"),
}};

constexpr std::array<PinNameEntry, kExitPinCount> kExitPins {{
    Pin("LoadScene"), Pin("QuitGame"), Pin("AbortMission"), Pin("Abort"), Pin("ExitToMenu"), Pin("RestartLevel"),
}};
// clang-format on

template <size_t N>
constexpr bool PinIdsDistinct(const std::array<PinNameEntry, N>& p_Pins) {
    for (size_t i = 0; i < p_Pins.size(); ++i) {
        for (size_t j = i + 1; j < p_Pins.size(); ++j) {
            if (p_Pins[i].id == p_Pins[j].id)
                return false;
        }
    }

    return true;
}

static_assert(PinIdsDistinct(kPinNames), "two pin-name candidates share a CRC32");
static_assert(PinIdsDistinct(kExitPins), "two exit pins share a CRC32");

// Every exit pin also has its name in the pin-name table.
constexpr bool ExitPinsNamed() {
    for (const PinNameEntry& s_Exit : kExitPins) {
        if (std::ranges::find(kPinNames, s_Exit.id, &PinNameEntry::id) == kPinNames.end())
            return false;
    }

    return true;
}

static_assert(ExitPinsNamed());

constexpr bool IsJsonSpace(char p_Char) {
    return p_Char == ' ' || p_Char == '\t' || p_Char == '\r' || p_Char == '\n';
}

} // namespace

std::span<const WatchedEntity> WatchedEntities() {
    return kWatched;
}

std::span<const MissionFlag> MissionFlagEntities() {
    return kMissionFlags;
}

std::span<const ProgressProbeEntity> ProgressProbeEntities() {
    return kProgressProbe;
}

std::optional<size_t> ProgressProbeIndex(uint64_t p_Id) {
    for (size_t i = 0; i < kProgressProbe.size(); ++i) {
        if (kProgressProbe[i].id == p_Id)
            return i;
    }

    return std::nullopt;
}

std::optional<size_t> WatchedIndex(uint64_t p_Id) {
    const auto s_It = std::ranges::lower_bound(kWatched, p_Id, {}, &WatchedEntity::id);

    if (s_It == kWatched.end() || s_It->id != p_Id)
        return std::nullopt;

    return static_cast<size_t>(s_It - kWatched.begin());
}

std::string_view BrickLabel(uint64_t p_RuntimeResourceId) {
    switch (p_RuntimeResourceId) {
        case kSafehouseBrick: return "snug/mission_vanilla.brick";
        case kSetupBrick: return "evergreen_setup.brick";
        default: return {};
    }
}

std::string_view PinName(uint32_t p_PinId) {
    const auto s_It = std::ranges::find(kPinNames, p_PinId, &PinNameEntry::id);
    return s_It == kPinNames.end() ? std::string_view() : s_It->name;
}

std::span<const PinNameEntry> ExitPins() {
    return kExitPins;
}

std::optional<size_t> ExitPinIndex(uint32_t p_PinId) {
    for (size_t i = 0; i < kExitPins.size(); ++i) {
        if (kExitPins[i].id == p_PinId)
            return i;
    }

    return std::nullopt;
}

bool EventTextNeeded(std::string_view p_Name, bool p_Logged, bool p_ClockWatched) {
    return p_Logged || p_ClockWatched || p_Name.empty() || p_Name == "CpdSet" || p_Name == "ContractFailed" ||
           p_Name == "exit_gate" || p_Name == "Evergreen_Mission_Data";
}

std::string_view EventName(std::string_view p_Json) {
    constexpr std::string_view s_Key = "\"Name\"";
    const size_t s_KeyAt = p_Json.find(s_Key);

    if (s_KeyAt == std::string_view::npos)
        return {};

    size_t s_At = s_KeyAt + s_Key.size();

    while (s_At < p_Json.size() && IsJsonSpace(p_Json[s_At]))
        ++s_At;

    if (s_At >= p_Json.size() || p_Json[s_At] != ':')
        return {};

    ++s_At;

    while (s_At < p_Json.size() && IsJsonSpace(p_Json[s_At]))
        ++s_At;

    if (s_At >= p_Json.size() || p_Json[s_At] != '"')
        return {};

    const size_t s_Start = s_At + 1;
    const size_t s_End = p_Json.find('"', s_Start);

    if (s_End == std::string_view::npos)
        return {};

    return p_Json.substr(s_Start, s_End - s_Start);
}

std::vector<JsonKeyValue> ScalarKeysContaining(std::string_view p_Json, std::string_view p_Part) {
    std::vector<JsonKeyValue> s_Found;

    if (p_Part.empty())
        return s_Found;

    for (size_t s_At = p_Json.find(p_Part); s_At != std::string_view::npos; s_At = p_Json.find(p_Part, s_At + 1)) {
        // The match lies in a key: its opening quote follows '{' or ',' and its
        // closing quote is followed by ':' (a string value is preceded by ':').
        const size_t s_Open = s_At == 0 ? std::string_view::npos : p_Json.rfind('"', s_At - 1);
        const size_t s_Close = p_Json.find('"', s_At + p_Part.size());

        if (s_Open == std::string_view::npos || s_Open == 0 || s_Close == std::string_view::npos ||
            s_Close + 2 >= p_Json.size())
            continue;

        if ((p_Json[s_Open - 1] != '{' && p_Json[s_Open - 1] != ',') || p_Json[s_Close + 1] != ':')
            continue;

        const size_t s_ValueAt = s_Close + 2;
        size_t s_ValueEnd = 0;

        if (p_Json[s_ValueAt] == '{' || p_Json[s_ValueAt] == '[')
            continue;

        if (p_Json[s_ValueAt] == '"') {
            s_ValueEnd = p_Json.find('"', s_ValueAt + 1);

            if (s_ValueEnd == std::string_view::npos)
                continue;

            ++s_ValueEnd;
        }
        else {
            s_ValueEnd = std::min(p_Json.find_first_of(",}]", s_ValueAt), p_Json.size());

            if (s_ValueEnd == s_ValueAt)
                continue;
        }

        const std::string_view s_Key = p_Json.substr(s_Open + 1, s_Close - s_Open - 1);
        s_Found.push_back({s_Key, p_Json.substr(s_ValueAt, s_ValueEnd - s_ValueAt)});
        // A key containing the part twice is reported once.
        s_At = s_Close;
    }

    return s_Found;
}

std::vector<JsonKeyValue> ScalarKeysWithSuffix(std::string_view p_Json, std::string_view p_Suffix) {
    std::vector<JsonKeyValue> s_Found = ScalarKeysContaining(p_Json, p_Suffix);
    std::erase_if(s_Found, [&](const JsonKeyValue& p_Entry) {
        return p_Entry.key.size() <= p_Suffix.size() || !p_Entry.key.ends_with(p_Suffix);
    });
    return s_Found;
}

std::vector<std::string> SplitChunks(std::string_view p_Text, size_t p_MaxChars) {
    const size_t s_Size = std::max<size_t>(p_MaxChars, 1);
    std::vector<std::string> s_Chunks;
    size_t s_Start = 0;
    // Just after the last ',', '{', '[', '}' or ']' outside a JSON string; a cut there keeps every member whole.
    size_t s_SafeCut = 0;
    bool s_InString = false;
    bool s_Escaped = false;

    for (size_t s_At = 0; s_At < p_Text.size(); ++s_At) {
        if (s_At - s_Start == s_Size) {
            const size_t s_Cut = s_SafeCut > s_Start ? s_SafeCut : s_At;
            s_Chunks.emplace_back(p_Text.substr(s_Start, s_Cut - s_Start));
            s_Start = s_Cut;
        }

        const char s_Char = p_Text[s_At];

        if (s_InString) {
            if (s_Escaped)
                s_Escaped = false;
            else if (s_Char == '\\')
                s_Escaped = true;
            else if (s_Char == '"')
                s_InString = false;
        }
        else if (s_Char == '"') {
            s_InString = true;
        }
        else if (s_Char == ',' || s_Char == '{' || s_Char == '[' || s_Char == '}' || s_Char == ']') {
            s_SafeCut = s_At + 1;
        }
    }

    if (s_Start < p_Text.size())
        s_Chunks.emplace_back(p_Text.substr(s_Start));

    return s_Chunks;
}

} // namespace np
