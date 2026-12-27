#include "doctest.h"

#include "PackageFixtures.h"

#include "QuickStart.h"
#include "SafehouseExit.h"

#include <cstdint>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

// Shaped like the game's replan.json, with brackets and quotes inside strings.
constexpr std::string_view kReplan =
    R"j({"$if":{"$condition":{"$and":["$not $eq({$ctx}.ContractType,evergreen)"]},"$then":{"$if":)j"
    R"j({"$condition":"$isallowedtorestart","$then":{"title":"a \"}}\" b","actions":{"accept":{"replan-level":{}}}}}}}})j";

// A strict little JSON reader: objects keep their key order, strings keep
// their escapes as written.
struct Json {
    enum class Kind : uint8_t { String, Literal, Array, Object };

    Kind kind = Kind::Literal;
    std::string text; // String, Literal
    std::vector<Json> items;
    std::vector<std::pair<std::string, Json>> members;

    // The member's value; an empty literal when it is not there.
    const Json& operator[](std::string_view p_Key) const {
        static const Json s_None;

        for (const auto& [s_Key, s_Value] : members) {
            if (s_Key == p_Key)
                return s_Value;
        }

        return s_None;
    }

    std::vector<std::string> Keys() const {
        std::vector<std::string> s_Out;

        for (const auto& s_Member : members)
            s_Out.push_back(s_Member.first);

        return s_Out;
    }

    bool operator==(const Json&) const = default;
};

class JsonReader {
public:
    explicit JsonReader(std::string_view p_Text) : m_Text(p_Text) {}

    std::optional<Json> Read() {
        Json s_Out;
        return Value(&s_Out) && m_At == m_Text.size() ? std::optional(s_Out) : std::nullopt;
    }

private:
    bool Take(char p_Char) {
        if (m_At >= m_Text.size() || m_Text[m_At] != p_Char)
            return false;

        ++m_At;
        return true;
    }

    bool String(std::string* p_Out) {
        if (!Take('"'))
            return false;

        while (m_At < m_Text.size() && m_Text[m_At] != '"') {
            if (m_Text[m_At] == '\\')
                *p_Out += m_Text[m_At++];

            if (m_At < m_Text.size())
                *p_Out += m_Text[m_At++];
        }

        return Take('"');
    }

    bool Member(Json* p_Out) {
        std::string s_Key;
        Json s_Value;

        // A repeated key is an error too.
        if (!String(&s_Key) || !Take(':') || !Value(&s_Value) || (*p_Out)[s_Key] != Json())
            return false;

        p_Out->members.emplace_back(std::move(s_Key), std::move(s_Value));
        return true;
    }

    bool Item(Json* p_Out) { return Value(&p_Out->items.emplace_back()); }

    bool Value(Json* p_Out) {
        if (m_At >= m_Text.size())
            return false;

        if (m_Text[m_At] == '"') {
            p_Out->kind = Json::Kind::String;
            return String(&p_Out->text);
        }

        if (Take('{')) {
            p_Out->kind = Json::Kind::Object;

            if (Take('}'))
                return true;

            do {
                if (!Member(p_Out))
                    return false;
            } while (Take(','));

            return Take('}');
        }

        if (Take('[')) {
            p_Out->kind = Json::Kind::Array;

            if (Take(']'))
                return true;

            do {
                if (!Item(p_Out))
                    return false;
            } while (Take(','));

            return Take(']');
        }

        for (const std::string_view s_Literal : {"true", "false", "null"}) {
            if (m_Text.substr(m_At, s_Literal.size()) == s_Literal) {
                m_At += s_Literal.size();
                p_Out->text = s_Literal;
                return true;
            }
        }

        return false;
    }

    std::string_view m_Text;
    size_t m_At = 0;
};

Json Parse(std::string_view p_Text) {
    const std::optional<Json> s_Json = JsonReader(p_Text).Read();
    REQUIRE(s_Json.has_value());
    return *s_Json;
}

std::string Patched() {
    const std::optional<std::string> s_Patched = np::PatchReplanJson(kReplan);
    REQUIRE(s_Patched.has_value());
    return *s_Patched;
}

// The item the patch adds.
Json Item() {
    return Parse(Patched())["$if"]["$else"]["$if"]["$then"];
}

std::vector<uint8_t> OwnPackage() {
    return np::MenuPackage(std::vector<np::MenuFile> {{np::kReplanJsonHash, Patched()}});
}

void PutU32(std::vector<uint8_t>& p_Out, size_t p_At, uint32_t p_Value) {
    for (int i = 0; i < 4; ++i)
        p_Out[p_At + i] = static_cast<uint8_t>(p_Value >> (8 * i));
}

// p_V1 (a one-resource version-1 package without deletions) with p_Inserted
// bytes put in at p_At, before the index, and the data offset moved to match.
std::vector<uint8_t> WithHeaderBytes(std::vector<uint8_t> p_V1, size_t p_At, const std::vector<uint8_t>& p_Inserted) {
    constexpr size_t kDataOffsetAt = 28; // 20 header bytes, then the index entry's hash
    const uint32_t s_Offset = p_V1[kDataOffsetAt] | p_V1[kDataOffsetAt + 1] << 8 | p_V1[kDataOffsetAt + 2] << 16;
    PutU32(p_V1, kDataOffsetAt, s_Offset + static_cast<uint32_t>(p_Inserted.size()));
    p_V1.insert(p_V1.begin() + static_cast<std::ptrdiff_t>(p_At), p_Inserted.begin(), p_Inserted.end());
    return p_V1;
}

// What the mod learns from p_Package's file, as chunk0 patch p_Number.
np::PatchScan ScanOf(int p_Number, const std::vector<uint8_t>& p_Package, uint64_t p_Hash) {
    std::istringstream s_In(std::string(p_Package.begin(), p_Package.end()));
    return {p_Number, pkg::ScanRpkg(s_In, true, p_Hash)};
}

np::PatchScan Scan(int p_Number, bool p_Contains, bool p_Deletes = false, bool p_Ok = true) {
    np::PatchScan s_Scan;
    s_Scan.number = p_Number;
    s_Scan.scan.ok = p_Ok;
    s_Scan.scan.error = p_Ok ? "" : "could not open it";
    s_Scan.scan.contains = p_Contains;
    s_Scan.scan.deletes = p_Deletes;
    return s_Scan;
}

np::MountedMenuFile Mounted(const std::vector<std::string_view>& p_Packages) {
    return np::MountedAs(p_Packages, np::kSafehouseExitPatch);
}

} // namespace

TEST_CASE("safehouse exit: the patch adds one $else for Freelancer missions and keeps the rest") {
    const std::string s_Patched = Patched();

    // Every original byte is there, around one insertion.
    const size_t s_Head = kReplan.size() - 2;
    CHECK(s_Patched.substr(0, s_Head) == kReplan.substr(0, s_Head));
    CHECK(s_Patched.substr(s_Patched.size() - 2) == kReplan.substr(s_Head));

    const Json s_Before = Parse(kReplan);
    const Json s_After = Parse(s_Patched);
    CHECK(s_After.Keys() == std::vector<std::string> {"$if"});
    CHECK(s_After["$if"].Keys() == std::vector<std::string> {"$condition", "$then", "$else"});
    CHECK(s_After["$if"]["$condition"] == s_Before["$if"]["$condition"]);
    CHECK(s_After["$if"]["$then"] == s_Before["$if"]["$then"]);

    // The item shows only where the Restart item is allowed too.
    const Json& s_Else = s_After["$if"]["$else"];
    CHECK(s_Else.Keys() == std::vector<std::string> {"$if"});
    CHECK(s_Else["$if"].Keys() == std::vector<std::string> {"$condition", "$then"});
    CHECK(s_Else["$if"]["$condition"] == Parse(np::FreelancerRestartClause()));
}

TEST_CASE("safehouse exit: unexpected shapes and an already patched file are refused") {
    CHECK_FALSE(np::PatchReplanJson("").has_value());
    CHECK_FALSE(np::PatchReplanJson("}}").has_value());
    CHECK_FALSE(np::PatchReplanJson(R"j({"$if":{"$condition":)j").has_value());
    CHECK_FALSE(np::PatchReplanJson(" " + std::string(kReplan)).has_value());
    CHECK_FALSE(np::PatchReplanJson(std::string(kReplan) + "\n").has_value());
    CHECK_FALSE(np::PatchReplanJson(R"j({"view":{"$condition":{}}})j").has_value());
    CHECK_FALSE(np::PatchReplanJson(Patched()).has_value());
}

TEST_CASE("safehouse exit: the item asks with Exit Mission's own message") {
    const Json s_Item = Item();
    CHECK(s_Item["view"].text == "menu3.basic.ListElementSmall");
    CHECK(s_Item["data"]["title"].text == "Exit to Safehouse");
    CHECK(s_Item["data"]["icon"].text == "exit");
    CHECK(s_Item["data"]["showningame"].text == "$isingame");

    // Choosing it only opens the dialog.
    CHECK(s_Item["actions"].Keys() == std::vector<std::string> {"accept"});
    CHECK(s_Item["actions"]["accept"].Keys() == std::vector<std::string> {"show-modal"});
    const Json& s_Config = s_Item["actions"]["accept"]["show-modal"]["config"];
    CHECK(s_Config["view"].text == "menu3.modal.ModalDialogGeneric");
    CHECK(s_Config["data"]["title"].text == "Exit to Safehouse");
    CHECK(s_Config["data"]["description"].text == "$loc UI_DIALOG_EVERGREEN_ABORT_DESCRIPTION");
    REQUIRE(s_Config["buttons"].items.size() == 2);
    CHECK(s_Config["buttons"].items[0].text == "$loc UI_DIALOG_CONFIRM");
    CHECK(s_Config["buttons"].items[1]["label"].text == "$loc UI_DIALOG_CANCEL");
    CHECK(s_Config["buttons"].items[1]["type"].text == "cancel");
}

TEST_CASE("safehouse exit: Confirm queues the shortcut for the hub, then exits; Cancel does nothing") {
    const Json s_Item = Item();
    const Json& s_OnButton = s_Item["actions"]["accept"]["show-modal"]["onbutton"];

    // One entry, for Confirm (the first button), with two actions in order.
    REQUIRE(s_OnButton.items.size() == 1);
    REQUIRE(s_OnButton.items[0].items.size() == 2);

    const Json& s_Queue = s_OnButton.items[0].items[0];
    CHECK(s_Queue.Keys() == std::vector<std::string> {"set-persistent-context"});
    CHECK(s_Queue["set-persistent-context"]["target"].text == "hub");
    const Json& s_Queued = s_Queue["set-persistent-context"]["actions"];
    REQUIRE(s_Queued.items.size() == 1);
    // The shortcut's own action.
    CHECK(Parse("{" + std::string(np::SafehouseStartAccept()) + "}")["accept"] == s_Queued);

    const Json& s_Exit = s_OnButton.items[0].items[1];
    CHECK(s_Exit.Keys() == std::vector<std::string> {"busystate", "exit-to-main-menu", "fire-page-pin"});
    CHECK(s_Exit["busystate"] == Parse(R"j({"blockinputs":true,"pausegame":false,"state":"eBusyState_Loading",)j"
                                       R"j("custommessage":"$loc UI_DIALOG_LOADING"})j"));
    CHECK(s_Exit["exit-to-main-menu"] == Parse(R"j({"skiptransitionhandling":true})j"));
    CHECK(s_Exit["fire-page-pin"] == Parse(R"j({"name":"ExitEvergreen"})j"));
}

TEST_CASE("safehouse exit: the shortcut's action is the one object in its accept array") {
    CHECK(R"j("accept":[)j" + std::string(np::SafehouseStartAction()) + "]" == np::SafehouseStartAccept());
    const Json s_Action = Parse(np::SafehouseStartAction());
    CHECK(s_Action["link"]["args"]["contractid"].text == np::kSafehouseContractId);
}

TEST_CASE("safehouse exit: changed content is not the game's replan.json") {
    CHECK_FALSE(np::IsVanillaReplan(""));
    CHECK_FALSE(np::IsVanillaReplan(kReplan));
    CHECK_FALSE(np::IsVanillaReplan(Patched()));
    // The right size with other bytes.
    CHECK_FALSE(np::IsVanillaReplan(std::string(np::kVanillaReplanSize, ' ')));
}

TEST_CASE("safehouse exit: the package reads back and is recognized as the mod's") {
    const std::vector<uint8_t> s_Package = OwnPackage();
    const pkg::ParsedPackage s_Parsed = pkg::ParsePatchPackage(s_Package);
    REQUIRE(s_Parsed.ok);
    REQUIRE(s_Parsed.resources.size() == 1);
    CHECK(s_Parsed.resources[0].hash == np::kReplanJsonHash);
    CHECK(s_Parsed.resources[0].type == "JSON");
    CHECK(std::string(s_Parsed.resources[0].data.begin(), s_Parsed.resources[0].data.end()) == Patched());
    CHECK(np::IsOwnSafehouseExitRpkg(s_Package));

    // Another version's wording is still the mod's.
    std::string s_Reworded = Patched();
    s_Reworded.replace(s_Reworded.find("Exit to Safehouse"), 17, "Leave");
    CHECK(np::IsOwnSafehouseExitRpkg(fixtures::BuildPatchRpkg(np::kReplanJsonHash, "JSON", s_Reworded)));
}

TEST_CASE("safehouse exit: other packages are not the mod's") {
    const auto s_Holding = [](std::string_view p_Text) {
        return np::IsOwnSafehouseExitRpkg(fixtures::BuildPatchRpkg(np::kReplanJsonHash, "JSON", p_Text));
    };

    // The unpatched file, or only one of the two marks.
    CHECK_FALSE(s_Holding(kReplan));
    CHECK_FALSE(s_Holding(R"j({"fire-page-pin":{"name":"ExitEvergreen"}})j"));
    CHECK_FALSE(s_Holding(np::SafehouseStartAction()));

    // Another resource alongside, the wrong type, the wrong file.
    CHECK_FALSE(np::IsOwnSafehouseExitRpkg(
        np::MenuPackage(std::vector<np::MenuFile> {{np::kReplanJsonHash, Patched()}, {0x0012, "{}"}})));
    CHECK_FALSE(np::IsOwnSafehouseExitRpkg(fixtures::BuildPatchRpkg(np::kReplanJsonHash, "TEMP", Patched())));
    CHECK_FALSE(np::IsOwnSafehouseExitRpkg(fixtures::BuildPatchRpkg(np::kRestartJsonHash, "JSON", Patched())));

    // The mod's content with a deletion.
    std::vector<uint8_t> s_Deleting = WithHeaderBytes(OwnPackage(), 20, {0x33, 0, 0, 0, 0, 0, 0, 0});
    PutU32(s_Deleting, 16, 1);
    const pkg::ParsedPackage s_ParsedDeleting = pkg::ParsePatchPackage(s_Deleting);
    REQUIRE(s_ParsedDeleting.ok);
    REQUIRE(s_ParsedDeleting.deletions == std::vector<uint64_t> {0x33});
    CHECK_FALSE(np::IsOwnSafehouseExitRpkg(s_Deleting));

    // The mod's content in a version-2 package, the game's own kind.
    std::vector<uint8_t> s_Version2 = WithHeaderBytes(OwnPackage(), 4, {1, 0, 0, 0, 0, 0, 0, 0, 0});
    s_Version2[0] = '2';
    s_Version2[1] = 'K';
    REQUIRE(pkg::ParsePatchPackage(s_Version2).ok);
    CHECK_FALSE(np::IsOwnSafehouseExitRpkg(s_Version2));

    // Larger than any version of the mod's.
    const std::vector<uint8_t> s_Large =
        fixtures::BuildPatchRpkg(np::kReplanJsonHash, "JSON", Patched() + std::string(1u << 20, ' '));
    REQUIRE(pkg::ParsePatchPackage(s_Large).ok);
    CHECK_FALSE(np::IsOwnSafehouseExitRpkg(s_Large));

    // Empty, cut, garbage.
    std::vector<uint8_t> s_Cut = OwnPackage();
    s_Cut.resize(s_Cut.size() - 10);
    CHECK_FALSE(np::IsOwnSafehouseExitRpkg(s_Cut));
    CHECK_FALSE(np::IsOwnSafehouseExitRpkg(pkg::BuildPatchPackage({})));
    CHECK_FALSE(np::IsOwnSafehouseExitRpkg({}));
    CHECK_FALSE(np::IsOwnSafehouseExitRpkg(std::vector<uint8_t>(100, 0)));
}

TEST_CASE("safehouse exit: the two packages are never taken for each other") {
    CHECK_FALSE(np::IsOwnMenuRpkg(OwnPackage()));
    CHECK_FALSE(np::IsOwnMenuRpkg(np::MenuPackage(std::vector<np::MenuFile> {
        {np::kRestartJsonHash, np::PatchedRestartJson()}, {np::kReplanJsonHash, Patched()}})));
    CHECK_FALSE(np::IsOwnSafehouseExitRpkg(
        np::MenuPackage(std::vector<np::MenuFile> {{np::kRestartJsonHash, np::PatchedRestartJson()}})));
}

TEST_CASE("safehouse exit: the features in package 290 ignore package 291") {
    const std::vector<uint8_t> s_Package = OwnPackage();

    // Restart: 291 neither overrides restart.json nor stops the install.
    const np::PatchScan s_Restart = ScanOf(np::kSafehouseExitPatch, s_Package, np::kRestartJsonHash);
    REQUIRE(s_Restart.scan.ok);
    const np::InstallDecision s_Install = np::DecideInstall(std::vector<np::PatchScan> {Scan(2, true), s_Restart});
    CHECK(s_Install.install);
    CHECK(s_Install.overriddenBy.empty());

    // The shortcut still reads the game's own dashboard.json.
    const np::PatchScan s_Dashboard = ScanOf(np::kSafehouseExitPatch, s_Package, np::kDashboardJsonHash);
    const np::MenuSource s_Source = np::DecideMenuSource(std::vector<np::PatchScan> {Scan(4, true), s_Dashboard},
                                                         np::kPauseRestartPatch, "dashboard.json");
    CHECK(s_Source.ok);
    CHECK(s_Source.patch == 4);

    // An unreadable 291 does not stop them either.
    const std::vector<np::PatchScan> s_Bad {Scan(2, true), Scan(np::kSafehouseExitPatch, false, false, false)};
    CHECK(np::DecideInstall(s_Bad).install);
    CHECK(np::DecideMenuSource(s_Bad, np::kPauseRestartPatch, "dashboard.json").ok);

    // Their raise to 290 leaves it out.
    const std::vector<int> s_Others {1, 2, 3, 4, np::kSafehouseExitPatch};
    CHECK(pkg::DecideRaise(0, 4, 0, np::kPauseRestartPatch, s_Others, false).outcome ==
          pkg::RaiseDecision::Outcome::Raised);
}

TEST_CASE("safehouse exit: where the current replan.json comes from") {
    const auto s_Decide = [](const std::vector<np::PatchScan>& p_Scans) {
        return np::DecideMenuSource(p_Scans, np::kSafehouseExitPatch, "replan.json");
    };

    // The mod's own 291 and anything above it are ignored.
    CHECK(s_Decide({Scan(1, false), Scan(2, true), Scan(290, false), Scan(291, true), Scan(300, true)}).patch == 2);

    // A 290 holding replan.json (another mod's) is the newest version.
    CHECK(s_Decide({Scan(2, true), Scan(290, true)}).patch == 290);

    // NoPenalty's own 290 does not hold it.
    const np::PatchScan s_Own =
        ScanOf(290, np::MenuPackage(std::vector<np::MenuFile> {{np::kRestartJsonHash, np::PatchedRestartJson()}}),
               np::kReplanJsonHash);
    REQUIRE(s_Own.scan.ok);
    CHECK(s_Decide({Scan(2, true), s_Own}).patch == 2);

    // None holds it: a failure naming the file.
    const np::MenuSource s_None = s_Decide({Scan(1, false), Scan(300, true)});
    CHECK_FALSE(s_None.ok);
    CHECK(s_None.reason.find("holds replan.json") != std::string::npos);
}

TEST_CASE("safehouse exit: the raise to 291 never mounts a 290 the game leaves out") {
    using Outcome = pkg::RaiseDecision::Outcome;
    const auto s_Raise = [](int p_Level, const std::vector<int>& p_Others) {
        return pkg::DecideRaise(0, p_Level, 0, np::kSafehouseExitPatch, p_Others, false);
    };

    // NoPenalty's own 290 is not in the list; patch300 stays unmounted.
    pkg::RaiseDecision s_Decision = s_Raise(4, {1, 2, 3, 4, 300});
    CHECK(s_Decision.outcome == Outcome::Raised);
    CHECK(s_Decision.level == 291);

    // A 290 that is not NoPenalty's is.
    s_Decision = s_Raise(4, {1, 2, 3, 4, 290, 300});
    CHECK(s_Decision.outcome == Outcome::WouldUnlock);
    CHECK(s_Decision.level == 4);
    CHECK(s_Decision.unlocked == std::vector<int> {290});

    // Unless the game's own level mounts it already.
    s_Decision = s_Raise(290, {1, 2, 3, 4, 290, 300});
    CHECK(s_Decision.outcome == Outcome::Raised);
    CHECK(s_Decision.level == 291);
}

TEST_CASE("safehouse exit: every package on disk but the mod's own can stop the raise to 291") {
    using Outcome = pkg::RaiseDecision::Outcome;
    const auto s_Raise = [](int p_Level, const std::vector<np::PatchScan>& p_OnDisk, bool p_MenuPackageInstalled) {
        return pkg::DecideRaise(0, p_Level, 0, np::kSafehouseExitPatch,
                                np::OtherPatchesForSafehouseExit(p_OnDisk, p_MenuPackageInstalled), false);
    };

    // The game's packages, a 290, the mod's 291, and a 300 the game leaves out.
    const std::vector<np::PatchScan> s_Usual {Scan(1, false), Scan(4, true), Scan(290, false), Scan(291, true),
                                              Scan(300, true)};
    CHECK(s_Raise(4, s_Usual, true).outcome == Outcome::Raised);
    CHECK(s_Raise(4, s_Usual, false).unlocked == std::vector<int> {290});
    CHECK(s_Raise(290, s_Usual, false).outcome == Outcome::Raised);

    // Without a 290, nothing stops it.
    CHECK(s_Raise(4, {Scan(2, true), Scan(4, false)}, false).outcome == Outcome::Raised);

    // A stray package stops it, even one that could not be read.
    const std::vector<np::PatchScan> s_Stray {Scan(4, true), Scan(50, false, false, false), Scan(290, false)};
    CHECK(s_Raise(4, s_Stray, true).unlocked == std::vector<int> {50});
}

TEST_CASE("safehouse exit: the mounted packages settle a tentative status but not a failure") {
    using enum np::MountedMenuFile;
    const std::string s_Tentative = "Another mod may replace this part of the pause menu.";
    const std::string s_Failure = "Not working: a more exact reason.";

    CHECK(np::SafehouseExitStatus("", Own).empty());
    CHECK(np::SafehouseExitStatus(s_Tentative, Own).empty());

    const std::string s_Overridden = np::SafehouseExitStatus(s_Tentative, Overridden);
    const std::string s_NotMounted = np::SafehouseExitStatus("", NotMounted);
    CHECK(s_Overridden.find("another mod replaces") != std::string::npos);
    CHECK(s_NotMounted.find("was not mounted") != std::string::npos);

    for (const np::MountedMenuFile s_Mounted : {Own, Overridden, NotMounted}) {
        CHECK(np::SafehouseExitStatus(s_Failure, s_Mounted) == s_Failure);
        // What a check settled on stays at the next one.
        CHECK(np::SafehouseExitStatus(s_Overridden, s_Mounted) == s_Overridden);
        CHECK(np::SafehouseExitStatus(s_NotMounted, s_Mounted) == s_NotMounted);
    }
}

TEST_CASE("safehouse exit: packages above 291 that hold or delete replan.json are listed in order") {
    const std::vector<np::PatchScan> s_Scans {
        Scan(400, true), Scan(300, false, true), Scan(350, false), Scan(291, true),
        Scan(290, true), Scan(2, true),          Scan(292, true),  Scan(500, true, false, false)};
    CHECK(np::ReplanOverriders(s_Scans) == std::vector<int> {292, 300, 400});
    CHECK(np::ReplanOverriders({}).empty());
}

TEST_CASE("safehouse exit: whose replan.json is mounted, in any chain order") {
    using enum np::MountedMenuFile;
    CHECK(Mounted({"../runtime//chunk0patch2.rpkg", "../runtime//chunk0patch291.rpkg"}) == Own);
    CHECK(Mounted({"../runtime//chunk0patch291.rpkg", "../runtime//chunk0patch2.rpkg"}) == Own);
    CHECK(Mounted({"chunk0patch291.rpkg"}) == Own);
    CHECK(Mounted({"..\\Runtime\\CHUNK0PATCH291.RPKG"}) == Own);

    CHECK(Mounted({"../runtime//chunk0patch291.rpkg", "../runtime//chunk0patch300.rpkg"}) == Overridden);
    CHECK(Mounted({"../runtime//chunk0patch300.rpkg", "../runtime//chunk0patch291.rpkg"}) == Overridden);
    CHECK(Mounted({"../runtime//chunk0patch300.rpkg", "../runtime//chunk0patch2.rpkg"}) == Overridden);

    CHECK(Mounted({}) == NotMounted);
    CHECK(Mounted({"../runtime//chunk0patch2.rpkg", "../runtime//chunk0patch290.rpkg"}) == NotMounted);
    // Another chunk's packages, and names that only end alike.
    CHECK(Mounted({"../runtime//chunk1patch300.rpkg", "../runtime//chunk1patch291.rpkg", ""}) == NotMounted);
    CHECK(Mounted({"../runtime//xchunk0patch291.rpkg"}) == NotMounted);

    // The same for the other package's files.
    const std::vector<std::string_view> s_Both {"../runtime//chunk0patch290.rpkg", "../runtime//chunk0patch2.rpkg"};
    CHECK(np::MountedAs(s_Both, np::kPauseRestartPatch) == Own);
}

TEST_CASE("safehouse exit: server responses listing replan.json") {
    CHECK(np::MentionsReplanJson(R"({"blobs":["menusystem/pages/pause/pausemenu/replan.json"]})"));
    CHECK_FALSE(np::MentionsReplanJson(R"({"blobs":["menusystem/pages/pause/pausemenu/replanplaceholder.json"]})"));
    CHECK_FALSE(np::MentionsReplanJson(R"({"blobs":["menusystem/pages/pause/pausemenu/restart.json"]})"));
    CHECK_FALSE(np::MentionsReplanJson(""));
}
