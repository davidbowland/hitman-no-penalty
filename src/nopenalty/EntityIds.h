#pragma once

#include <cstdint>

// The game's 64-bit ids the mod uses, by feature: sub-entity ids
// (ZEntityType::m_nEntityID, as the pin hooks see them) and runtime resource
// ids. "mission" is evergreen_setup.brick, "safehouse" is
// snug/mission_vanilla.brick. Each feature's header says what its ids do.
// Watch.cpp's kWatched lists the watched ones with their roles and checks at
// compile time that every id used after the pin hook's watched check is in it.
namespace np {

// Runtime resource ids: 00 followed by bytes 1..7 of the md5 of the assembly path.
// The penalty bricks' .pc_entitytype:
// [assembly:/_pro/scenes/missions/snug/mission_vanilla.brick] and
// [assembly:/_pro/scenes/bricks/evergreen_setup.brick].
inline constexpr uint64_t kSafehouseBrick = 0x00A9B93A825F5BDC;
inline constexpr uint64_t kSetupBrick = 0x006864DBF5FD7CD4;
inline constexpr uint64_t kMissionGeneratorBlueprint = 0x00A161A849D77960; // the mild mission generator's TBLU
inline constexpr uint64_t kMissionGeneratorTemplate = 0x004B822B303E85FC;  // the mild mission generator's TEMP
inline constexpr uint64_t kRestartJsonHash = 0x0011D1E068124651;   // the pause menu's restart.json (PauseRestart.h)
inline constexpr uint64_t kReplanJsonHash = 0x00DC071B03D87A29;    // the pause menu's replan.json (SafehouseExit.h)
inline constexpr uint64_t kDashboardJsonHash = 0x00A645C38D15F54E; // the hub's dashboard.json (QuickStart.h)
inline constexpr uint64_t kDialogTextHash = 0x00749106596AFD39;    // the Freelancer text file (LOCR; DialogText.h)

// The penalty-free exit's blocks (ExitGuard.h, BlockPair), mission side.
inline constexpr uint64_t kFailureGate = 0xf0ce376ff54b97a4;    // mission: SignalGate_Void (failure inputs), GateOut
inline constexpr uint64_t kAbortMoneyPipe = 0x6e5496464a2f1395; // mission: "SignalPipe_Void_01", PipeOut
inline constexpr uint64_t kClearInventoryItems = 0x992b01037eac0d76; // mission: "Clear inventory items"
inline constexpr uint64_t kFailureReceiver = 0x92e43c6ca63a4627;     // mission: "EventChannelReceiver_Failure"
inline constexpr uint64_t kClearTransientItems = 0x0da5e5ea6fe98f94; // mission: "Clear transient items"

// The penalty-free exit's blocks, safehouse side.
inline constexpr uint64_t kPickOnce = 0x1d2c6b9eed75a007;          // safehouse: "Pick Once"
inline constexpr uint64_t kPickTwice = 0xc7f8c5a4958d0d2f;         // safehouse: "Pick Twice"
inline constexpr uint64_t kAlertSwitch = 0x7c6f54a0ce484273;       // safehouse: "ProbabilitySwitch 4"
inline constexpr uint64_t kCheckCampaignFail = 0xb99a6126caf18f41; // safehouse: "CheckCampaignFail"

// The safehouse arrival's blocks (SafehouseArrival.h, ArrivalBlock) and the
// infirmary's replacement.
inline constexpr uint64_t kCheckLostMild = 0x4733b3cd119105dc;    // mission: "12 Check if Lost Mild"
inline constexpr uint64_t kCheckHotLost = 0x837e5a649bc5a234;     // mission: "15 Check if Hot Lost"
inline constexpr uint64_t kCheckAlertedLost = 0xe1f3c8d1147dfcaf; // mission: "17 Check if Alerted Lost"
inline constexpr uint64_t kPollWounded = 0xa3a682f65dcd16e9;      // mission: "Poll Wounded"
inline constexpr uint64_t kSafehouseWounded = 0xf2039c9adc783ab1; // safehouse: "Wounded" (the spawn choice)
inline constexpr uint64_t kLostHotCheck = 0x05e2e1aabd22f9a5;     // safehouse: "15 Check if lost hot"

// The exit's other signals (ExitGuard.h) and the un-alert's campaign checks.
inline constexpr uint64_t kPauseExitSender = 0x5323aa41cec3326c;          // mission: "EventChannelReceiver_void_02"
inline constexpr uint64_t kIncCampaignTotalFailed = 0x72d85a96b026a94e;   // safehouse: "Inc_CampaignTotalFailed"
inline constexpr uint64_t kFailedCheck = 0xd3bf57d338b1ad82;              // safehouse: "IfCurrentFailedIsHigher"
inline constexpr uint64_t kAnyCampaignFailCondition = 0x2e5f48da45244785; // safehouse: "AnyCampaignFailCondition"

// The mission flags (Watch.h, MissionFlagEntities).
inline constexpr uint64_t kMissionFailedEntity = 0xf0dc12e2b7e6f933;  // mission: CPD bool "Mission_Failed"
inline constexpr uint64_t kMissionSuccessEntity = 0xe001746350397158; // mission: CPD bool "Mission_Success"
inline constexpr uint64_t kLocationPenalty = 0xa3f2fbc72964d1ad;      // mission: CPD bool "LocationPenalty"
inline constexpr uint64_t kReturnedToSafehouse = 0x27eeda0dba295be8;  // mission: "ReturnedToSafehouse"
inline constexpr uint64_t kAlertedFailedSender = 0xab0f73f4aa191569;  // mission: failure sender "AlertedFailed"
inline constexpr uint64_t kHotFailedSender = 0x87007dc1195ff01a;      // mission: failure sender "HotFailed"

// The campaign progress probe (Watch.h).
inline constexpr uint64_t kMissionEndedSender = 0xb25367ef93c13baa;    // mission: "EventChannelReceiver_bool"
inline constexpr uint64_t kProgressHelper = 0xb16998633df3404e;        // mission: the campaign progress helper
inline constexpr uint64_t kCampaignStepValue = 0x2708327a6209a887;     // mission: "CPD_CampaignStep"
inline constexpr uint64_t kCampaignProgressValue = 0x3c01d38e63ac2741; // mission: "CPD_CampaignProgress"

// The hardcore toggle and Abort Campaign (HardcoreToggle.h); kAbortMoneyPipe
// above is the abort's merces block too.
inline constexpr uint64_t kHardcoreToggle = 0x3a92ebeb469fce93;  // safehouse: enableHardcore/disableHardcore sender
inline constexpr uint64_t kCampaignAborter = 0xfc37e5f52414557c; // safehouse: AbortCampaign sender
// safehouse: "Reset items lost on wounded after one frame"
inline constexpr uint64_t kAbortItemsTimer = 0x805822e4fa51a271;

// The hardcore state and the prestige failure (PrestigeRestart.h).
inline constexpr uint64_t kPrestigeObjFailed = 0xf8e225818a720b04;        // mission: "PrestigeObjFailed"
inline constexpr uint64_t kMissionHardcoreEnabled = 0x0267af13f702b1fe;   // mission: "HardcoreEnabled"
inline constexpr uint64_t kSafehouseHardcoreEnabled = 0x8c7dbe5a3a13ff61; // safehouse: "HardcoreEnabled"
inline constexpr uint64_t kIsHardcore = 0x710f745a3ba993f2;               // mission: "IsHC"
inline constexpr uint64_t kCpdHardcore = 0x81a3d5c73bf7382e;              // mission: CPD bool "CPD_Hardcore"

// 47's death (DeathRestart.h).
inline constexpr uint64_t kDeathOutcomeEntity = 0x331c6014ebd763a0;      // mission: the ExitToMenu sender (ZEntity)
inline constexpr uint64_t kDeathFailureSender = 0xa4329fd0d3fbe604;      // mission: "EventChannelReceiver_ValueBool"
inline constexpr uint64_t kWoundedCpd = 0x43a0a6a33e628193;              // mission: CPD bool "Wounded" (HeroWounded)
inline constexpr uint64_t kOptinPayoutObjectiveCpd = 0xee187bfc15d7d342; // mission: CPD int "OptinPayoutObjective"
inline constexpr uint64_t kGameflowIndexCpd = 0x8b7ec53cdb27b412;        // mission: CPD int "CPD_GameflowIndex"
inline constexpr uint64_t kMildMissionCpdHelper = 0xc89aa4f32a6d0109;    // generator: helper_evergreen_cpd_mildmission
inline constexpr uint64_t kMildMissionFailedValue = 0x13f8d75d550a146d;  // its "Failed" (Mild<Loc>_MissionFailed)
inline constexpr uint64_t kMildClientReqsFailedValue = 0x737f09eb0f286b14; // its "ClientReqsFailed"
inline constexpr uint64_t kPayoutFailedChanged = 0x3e417e1b2655d482; // generator: the payout HUD's "MissionFailed"

// The Freelancer tools (Tools.h).
inline constexpr uint64_t kTransientItemsList = 0x5c76b8b6f24f80ba; // mission: "Transient items"

// The territories' "<Code> Is Alerted" and "<Code> Is Failed" proxies in the
// safehouse (Territory.h).
inline constexpr uint64_t kBingoIsAlerted = 0x6a910bf533d3c3c0;
inline constexpr uint64_t kBingoIsFailed = 0xe23c078b8d89da04;
inline constexpr uint64_t kBlackjackIsAlerted = 0x8ef28d20aeb7b54f;
inline constexpr uint64_t kBlackjackIsFailed = 0x94589866aabd0d11;
inline constexpr uint64_t kBridgeIsAlerted = 0xcde89650ec976dc0;
inline constexpr uint64_t kBridgeIsFailed = 0x075028317bca6ba0;
inline constexpr uint64_t kChessIsAlerted = 0x9119b21b4ec2be90;
inline constexpr uint64_t kChessIsFailed = 0xad07bcd4bb16f294;
inline constexpr uint64_t kCrapsIsAlerted = 0xbbced497ecafdf94;
inline constexpr uint64_t kCrapsIsFailed = 0xca09bcffc6df2eca;
inline constexpr uint64_t kHiloIsAlerted = 0xcec215a54cf6c607;
inline constexpr uint64_t kHiloIsFailed = 0x1d081572f48e56a2;
inline constexpr uint64_t kLudoIsAlerted = 0x87ababd5ad633edc;
inline constexpr uint64_t kLudoIsFailed = 0x4a138d6091689840;
inline constexpr uint64_t kMahjongIsAlerted = 0x4d217d7286e2cdce;
inline constexpr uint64_t kMahjongIsFailed = 0x6e0f12881e85ad67;
inline constexpr uint64_t kMancalaIsAlerted = 0x03de638d14b0c40d;
inline constexpr uint64_t kMancalaIsFailed = 0xbfa6cd5842ff779c;
inline constexpr uint64_t kMeyerIsAlerted = 0xd3c3150c49a81103;
inline constexpr uint64_t kMeyerIsFailed = 0x84a7d31e49dc1d10;
inline constexpr uint64_t kPinochleIsAlerted = 0x79f6cf857457fd0d;
inline constexpr uint64_t kPinochleIsFailed = 0x2a1df9e47b919c61;
inline constexpr uint64_t kPokerIsAlerted = 0x6537c51790c43692;
inline constexpr uint64_t kPokerIsFailed = 0x7d46041de4316691;
inline constexpr uint64_t kSapoIsAlerted = 0x53045158ad8ddaac;
inline constexpr uint64_t kSapoIsFailed = 0xef545bd5febbc82b;
inline constexpr uint64_t kShogiIsAlerted = 0xd24e8e4ee157f47d;
inline constexpr uint64_t kShogiIsFailed = 0x291646a62307fd23;
inline constexpr uint64_t kSicboIsAlerted = 0x74781ad3eda1a769;
inline constexpr uint64_t kSicboIsFailed = 0xb36bed1ac5937f17;
inline constexpr uint64_t kSolitaireIsAlerted = 0xcebe932859d561b4;
inline constexpr uint64_t kSolitaireIsFailed = 0x778249bc41aa420f;
inline constexpr uint64_t kSpadesIsAlerted = 0x4612b8484f4840d9;
inline constexpr uint64_t kSpadesIsFailed = 0x5da79c1a5683a629;
inline constexpr uint64_t kTrompoIsAlerted = 0x2b2d295fb08ea950;
inline constexpr uint64_t kTrompoIsFailed = 0x8193111e4d9b5c17;
inline constexpr uint64_t kWhistIsAlerted = 0x6dd55cf19fdc5fad;
inline constexpr uint64_t kWhistIsFailed = 0xaea911b6b7c99b24;

} // namespace np
