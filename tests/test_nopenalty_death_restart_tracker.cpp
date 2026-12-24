#include "doctest.h"

#include "DeathRestart.h"
#include "EntityIds.h"

#include <Glacier/Hash.h>

#include <cstdint>
#include <string>
#include <string_view>

namespace {

const uint32_t kOnTrue = Hash::Crc32("OnTrue", 6);

constexpr std::string_view kMeyer = "assembly:/_pro/scenes/missions/edgy/mission_fox/scene_edgy_mild_meyer.entity";
constexpr std::string_view kPoker = "assembly:/_pro/scenes/missions/rocky/scene_rocky_mild_poker.entity";
constexpr std::string_view kSafehouse = "assembly:/_pro/scenes/missions/snug/scene_vanilla.entity";

// The CPD values the tracker keeps, in memory or in the save.
struct Cpd {
    int32_t wounded = 0;
    int32_t prestigeObjective = 0;
    int32_t gameflow = 0;
    int32_t failed = 0;
    int32_t clientReqsFailed = 0;

    bool operator==(const Cpd&) const = default;
};

// What a failure leaves in the save.
constexpr Cpd kFailedCpd {1, 0, 12, 1, 1};

// The game as the tracker sees it. A failure goes to memory and to the save, and every mission start loads the save
// again. Steps run in the hooks' order, and do what the tracker says as the hooks do.
class FakeGame {
public:
    // p_RestartLoadsScene: whether RestartLevel loads the mission's scene again, as on some maps.
    explicit FakeGame(bool p_RestartLoadsScene) : m_RestartLoadsScene(p_RestartLoadsScene) {}

    // Leaves the current scene, then plays a mission's first attempt.
    void StartMission(std::string_view p_Scene, const Cpd& p_Start) {
        Clear(false);
        m_Save = p_Start;
        m_Scene = p_Scene;
        m_Tracker.OnSceneLoad(m_Scene, true);
        LoadMission();
    }

    void GoToSafehouse() {
        Clear(false);
        m_Scene = kSafehouse;
        m_Tracker.OnSceneLoad(m_Scene, false);
        m_Tracker.StaleFail().OnSceneStarted();
        CHECK(m_Tracker.OnPlaying(false) == np::DeathCpdStep::None);
    }

    // 47 dies with the save protected, up to any restart.
    void Die() {
        m_DiedProtected = true;
        m_Memory = m_Save = kFailedCpd;
    }

    // The attempt fails on its own, unprotected.
    void Fail() {
        m_Tracker.OnOwnFailure();
        m_Memory = m_Save = kFailedCpd;
    }

    // The mod's restart or the pause menu's. Returns whether it was a death restart.
    bool Restart() {
        const bool s_DeathRestart = Clear(true);

        if (m_RestartLoadsScene)
            m_Tracker.OnSceneLoad(m_Scene, true);

        LoadMission();
        return s_DeathRestart;
    }

    const Cpd& Memory() const { return m_Memory; }

    // Completing the attempt pays.
    bool Pays() const { return !m_PayoutZeroed && m_Memory.failed == 0; }

private:
    bool Clear(bool p_Restart) {
        const np::DeathRestartTracker::Clear s_Clear = m_Tracker.OnSceneClear(m_DiedProtected, p_Restart, m_Scene);
        m_DiedProtected = false;

        if (s_Clear.restore)
            WriteBack();

        return s_Clear.isDeathRestart;
    }

    void LoadMission() {
        m_PayoutZeroed = false;
        m_Tracker.StaleFail().OnSceneStarted();
        m_Memory = m_Save;

        if (m_Tracker.RestorePending())
            WriteBack();

        // The mission brick loads its values from the save again, and the payout HUD reads the failure mark.
        m_Memory = m_Save;

        if (m_Memory.failed != 0 &&
            m_Tracker.StaleFail().OnPin(np::kPayoutFailedChanged, kOnTrue) != np::StaleFailPin::Block)
            m_PayoutZeroed = true;

        switch (m_Tracker.OnPlaying(true)) {
            case np::DeathCpdStep::Keep:
                m_Tracker.Keep({{m_Memory.wounded, m_Memory.prestigeObjective, m_Memory.gameflow},
                                {m_Memory.failed, m_Memory.clientReqsFailed}});
                break;
            case np::DeathCpdStep::Restore: WriteBack(); break;
            default: FAIL("a mission reaching playing keeps or restores its values");
        }

        // The mission's clock runs.
        m_Tracker.StaleFail().OnEvent(true);
    }

    void WriteBack() {
        const np::KeptCpd& s_Kept = m_Tracker.Kept();
        REQUIRE(s_Kept.Any());
        m_Memory = {s_Kept.death[0].value(), s_Kept.death[1].value(), s_Kept.death[2].value(),
                    s_Kept.mission[0].value(), s_Kept.mission[1].value()};
    }

    np::DeathRestartTracker m_Tracker;
    bool m_RestartLoadsScene;
    std::string m_Scene {kSafehouse};
    Cpd m_Save;
    Cpd m_Memory;
    bool m_DiedProtected = false;
    bool m_PayoutZeroed = false;
};

constexpr Cpd kStart {0, 107, 2, 0, 1};

} // namespace

TEST_CASE("death restart tracker: every restart after a death still pays") {
    for (const bool s_LoadsScene : {false, true}) {
        CAPTURE(s_LoadsScene);
        FakeGame s_Game(s_LoadsScene);
        s_Game.StartMission(kMeyer, kStart);

        // Two deaths, then the pause menu's Restart twice.
        for (const bool s_Dies : {true, true, false, false}) {
            CAPTURE(s_Dies);

            if (s_Dies)
                s_Game.Die();

            CHECK(s_Game.Restart());
            CHECK(s_Game.Memory() == kStart);
            CHECK(s_Game.Pays());
        }

        // A death after those is undone too.
        s_Game.Die();
        CHECK(s_Game.Restart());
        CHECK(s_Game.Memory() == kStart);
        CHECK(s_Game.Pays());
    }
}

TEST_CASE("death restart tracker: a restart with no death before it is left to the game") {
    for (const bool s_LoadsScene : {false, true}) {
        CAPTURE(s_LoadsScene);
        FakeGame s_Game(s_LoadsScene);
        s_Game.StartMission(kMeyer, kStart);
        CHECK_FALSE(s_Game.Restart());
        CHECK(s_Game.Memory() == kStart);
        CHECK(s_Game.Pays());
    }
}

TEST_CASE("death restart tracker: a restart does not undo an attempt's own failure") {
    for (const bool s_LoadsScene : {false, true}) {
        CAPTURE(s_LoadsScene);
        FakeGame s_Game(s_LoadsScene);
        s_Game.StartMission(kMeyer, kStart);
        s_Game.Die();
        REQUIRE(s_Game.Restart());

        s_Game.Fail();
        CHECK_FALSE(s_Game.Restart());
        CHECK(s_Game.Memory() == kFailedCpd);
        CHECK_FALSE(s_Game.Pays());
    }
}

TEST_CASE("death restart tracker: leaving the mission forgets its death and its values") {
    constexpr Cpd kNext {0, 112, 3, 0, 0};

    for (const bool s_LoadsScene : {false, true}) {
        for (const std::string_view s_NextScene : {kPoker, kMeyer}) {
            CAPTURE(s_LoadsScene);
            CAPTURE(s_NextScene);
            FakeGame s_Game(s_LoadsScene);
            s_Game.StartMission(kMeyer, kStart);
            s_Game.Die();
            REQUIRE(s_Game.Restart());
            s_Game.GoToSafehouse();

            s_Game.StartMission(s_NextScene, kNext);
            CHECK_FALSE(s_Game.Restart());
            CHECK(s_Game.Memory() == kNext);

            // Its own death goes back to its own values.
            s_Game.Die();
            CHECK(s_Game.Restart());
            CHECK(s_Game.Memory() == kNext);
            CHECK(s_Game.Pays());
        }
    }
}

TEST_CASE("death restart tracker: another scene loading instead of the restarted mission drops the write-back") {
    np::DeathRestartTracker s_Tracker;
    s_Tracker.OnSceneLoad(kMeyer, true);
    REQUIRE(s_Tracker.OnPlaying(true) == np::DeathCpdStep::Keep);
    s_Tracker.Keep({{0, 107, 2}, {0, 1}});
    REQUIRE(s_Tracker.OnSceneClear(true, true, kMeyer).restore);

    const np::DeathRestartTracker::Load s_Load = s_Tracker.OnSceneLoad(kSafehouse, false);
    CHECK(s_Load.kind == np::DeathRestartLoad::Left);
    CHECK(s_Load.droppedRestore);
    CHECK_FALSE(s_Tracker.RestorePending());
    CHECK_FALSE(s_Tracker.Kept().Any());
    CHECK(s_Tracker.StaleFail().GetState() == np::StaleFailWatch::State::Off);
}

TEST_CASE("death restart tracker: with no values read, a death restart writes nothing back") {
    np::DeathRestartTracker s_Tracker;
    s_Tracker.OnSceneLoad(kMeyer, true);
    REQUIRE(s_Tracker.OnPlaying(true) == np::DeathCpdStep::Keep);
    s_Tracker.Keep({});

    const np::DeathRestartTracker::Clear s_Clear = s_Tracker.OnSceneClear(true, true, kMeyer);
    CHECK(s_Clear.isDeathRestart);
    CHECK_FALSE(s_Clear.restore);
    CHECK_FALSE(s_Tracker.RestorePending());
    // The failure mark is still blocked.
    CHECK(s_Tracker.StaleFail().OnPin(np::kPayoutFailedChanged, kOnTrue) == np::StaleFailPin::Block);
    // The restarted mission's values may be the death's, so they are not kept.
    CHECK(s_Tracker.OnPlaying(true) == np::DeathCpdStep::None);
}

TEST_CASE("death restart tracker: a pending write-back is dropped when another scene reaches playing") {
    np::DeathRestartTracker s_Tracker;
    s_Tracker.OnSceneLoad(kMeyer, true);
    REQUIRE(s_Tracker.OnPlaying(true) == np::DeathCpdStep::Keep);
    np::KeptCpd s_Kept;
    s_Kept.death[0] = 1;
    s_Tracker.Keep(s_Kept);

    REQUIRE(s_Tracker.OnSceneClear(true, true, kMeyer).restore);
    CHECK(s_Tracker.OnPlaying(false) == np::DeathCpdStep::Drop);
    CHECK_FALSE(s_Tracker.RestorePending());
}
