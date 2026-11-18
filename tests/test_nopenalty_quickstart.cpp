#include "doctest.h"

#include "PackageFixtures.h"

#include "QuickStart.h"

#include <cstdint>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr std::string_view kVanillaAccept =
    R"j("accept":[{"link":{"page":"gamemode_evergreen","args":{"locationId":"LOCATION_PARENT_SNUG"}}}])j";
constexpr std::string_view kPatchedAccept =
    R"j("accept":[{"set-menu-context":{"value":{"onpageopened":{"set-selected":{"target":"PLANNING_BUTTON_PLAY"},)j"
    R"j("trigger-input":{"action":"accept"}}}},"link":{"page":"planning","args":{"url":"planning","args":)j"
    R"j({"contractid":"f8ec92c2-4fa2-471e-ae08-545480c746ee"},"contractid":"f8ec92c2-4fa2-471e-ae08-545480c746ee"}}}])j";
// The action an earlier NoPenalty version wrote.
constexpr std::string_view kEarlierAccept =
    R"j("accept":[{"start-contract":{"contractid":"f8ec92c2-4fa2-471e-ae08-545480c746ee"}}])j";

// A dashboard shaped like the game's: the VR tile, then the flat one.
std::string Dashboard(int p_Tiles) {
    std::string s_Out =
        R"j({"children":[{"view":"menu3.basic.MenuTileLarge","actions":{"accept":[{"set-selected":"category_story"}]}})j";

    for (int i = 0; i < p_Tiles; ++i)
        s_Out += R"j(,{"view":"menu3.basic.MenuTileTall","actions":{)j" + std::string(kVanillaAccept) +
                 R"j(,"select":{}}})j";

    return s_Out + "]}";
}

std::istringstream Stream(const std::vector<uint8_t>& p_Bytes) {
    return std::istringstream(std::string(p_Bytes.begin(), p_Bytes.end()));
}

void PutU32(std::vector<uint8_t>& p_Out, size_t p_At, uint32_t p_Value) {
    for (int i = 0; i < 4; ++i)
        p_Out[p_At + i] = static_cast<uint8_t>(p_Value >> (8 * i));
}

uint32_t GetU32(const std::vector<uint8_t>& p_Data, size_t p_At) {
    return p_Data[p_At] | p_Data[p_At + 1] << 8 | p_Data[p_At + 2] << 16 |
           static_cast<uint32_t>(p_Data[p_At + 3]) << 24;
}

// p_V1 (a version-1 package from BuildPatchPackage, no deletions) as the
// game's own version-2 patch package: "2KPR", 9 more header bytes, and
// p_Deletions deleted hashes, with the data offsets moved to match.
std::vector<uint8_t> AsVersion2(const std::vector<uint8_t>& p_V1, const std::vector<uint64_t>& p_Deletions) {
    const uint32_t s_Count = GetU32(p_V1, 4);
    const size_t s_Shift = 9 + p_Deletions.size() * 8;
    std::vector<uint8_t> s_Out = {'2', 'K', 'P', 'R', 1, 0, 0, 0, 0, 0, 0, 0, 0};
    s_Out.insert(s_Out.end(), p_V1.begin() + 4, p_V1.begin() + 16); // counts
    const size_t s_DeletionAt = s_Out.size();
    s_Out.resize(s_Out.size() + 4);
    PutU32(s_Out, s_DeletionAt, static_cast<uint32_t>(p_Deletions.size()));

    for (const uint64_t s_Hash : p_Deletions) {
        for (int i = 0; i < 8; ++i)
            s_Out.push_back(static_cast<uint8_t>(s_Hash >> (8 * i)));
    }

    const size_t s_Index = s_Out.size();
    s_Out.insert(s_Out.end(), p_V1.begin() + 20, p_V1.end());

    for (uint32_t k = 0; k < s_Count; ++k) {
        const size_t s_At = s_Index + k * 20 + 8;
        PutU32(s_Out, s_At, GetU32(s_Out, s_At) + static_cast<uint32_t>(s_Shift));
    }

    return s_Out;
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

} // namespace

TEST_CASE("quick start: the actions name the safehouse contract and the Freelancer page") {
    CHECK(np::FreelancerTileAccept() == kVanillaAccept);
    CHECK(np::SafehouseStartAccept() == kPatchedAccept);
    CHECK(np::SafehouseStartAccept().find(np::kSafehouseContractId) != std::string_view::npos);
    CHECK(np::EarlierSafehouseStartAccept() == kEarlierAccept);
}

TEST_CASE("quick start: the safehouse starts through its planning page, never by a bare start-contract") {
    // A bare start-contract by id keeps the previous contract's starting
    // location and suit, so 47 can start far from the house. The planning
    // page sets them up, and its Play is pressed once it opens.
    const std::string_view s_Accept = np::SafehouseStartAccept();
    CHECK(s_Accept.find("start-contract") == std::string_view::npos);
    CHECK(s_Accept.find(R"j("link":{"page":"planning")j") != std::string_view::npos);
    CHECK(s_Accept.find(R"j("onpageopened":{"set-selected":{"target":"PLANNING_BUTTON_PLAY"},)j"
                        R"j("trigger-input":{"action":"accept"}})j") != std::string_view::npos);
    // The contract id in the page's args and in its url's args.
    const std::string s_Id = std::string(R"j("contractid":")j") + std::string(np::kSafehouseContractId) + "\"";
    CHECK(s_Accept.find(s_Id) != std::string_view::npos);
    CHECK(s_Accept.find(s_Id, s_Accept.find(s_Id) + 1) != std::string_view::npos);
    // Braces and brackets balance (one action object in one array).
    int s_Depth = 0;
    bool s_Negative = false;

    for (const char c : s_Accept) {
        s_Depth += (c == '{' || c == '[') ? 1 : (c == '}' || c == ']') ? -1 : 0;
        s_Negative = s_Negative || s_Depth < 0;
    }

    CHECK(s_Depth == 0);
    CHECK_FALSE(s_Negative);
}

TEST_CASE("quick start: FNV-1a 64 and the vanilla fingerprint") {
    CHECK(np::Fnv1a64("") == 0xCBF29CE484222325ull);
    CHECK(np::Fnv1a64("a") == 0xAF63DC4C8601EC8Cull);
    CHECK(np::Fnv1a64("foobar") == 0x85944171F73967E8ull);

    // Not the game's file: wrong size, or the right size with other bytes.
    CHECK_FALSE(np::IsVanillaDashboard(Dashboard(2)));
    CHECK_FALSE(np::IsVanillaDashboard(std::string(np::kVanillaDashboardSize, ' ')));
    CHECK_FALSE(np::IsVanillaDashboard(""));
}

TEST_CASE("quick start: both Freelancer tiles go to the safehouse") {
    const std::optional<std::string> s_Patched = np::PatchDashboardJson(Dashboard(2));
    REQUIRE(s_Patched.has_value());
    CHECK(s_Patched->find(kVanillaAccept) == std::string::npos);

    size_t s_Count = 0;

    for (size_t s_At = s_Patched->find(kPatchedAccept); s_At != std::string::npos;
         s_At = s_Patched->find(kPatchedAccept, s_At + 1))
        ++s_Count;

    CHECK(s_Count == 2);
    // Everything else is unchanged.
    std::string s_Back = *s_Patched;

    for (size_t s_At = s_Back.find(kPatchedAccept); s_At != std::string::npos; s_At = s_Back.find(kPatchedAccept))
        s_Back.replace(s_At, kPatchedAccept.size(), kVanillaAccept);

    CHECK(s_Back == Dashboard(2));
    CHECK(s_Patched->size() == Dashboard(2).size() - 2 * (kVanillaAccept.size() - kPatchedAccept.size()));
}

TEST_CASE("quick start: a dashboard with another number of tiles, or already patched, is not changed") {
    CHECK_FALSE(np::PatchDashboardJson(Dashboard(0)).has_value());
    CHECK_FALSE(np::PatchDashboardJson(Dashboard(1)).has_value());
    CHECK_FALSE(np::PatchDashboardJson(Dashboard(3)).has_value());
    CHECK_FALSE(np::PatchDashboardJson(*np::PatchDashboardJson(Dashboard(2)) + std::string(kVanillaAccept) +
                                       std::string(kVanillaAccept))
                    .has_value());
    CHECK_FALSE(np::PatchDashboardJson("").has_value());
}

TEST_CASE("quick start: where the current dashboard.json comes from") {
    // IOI's chunk0patch1 to 4, with patch4 holding it; the mod's own 290 and
    // another mod's 300 are ignored.
    const std::vector<np::PatchScan> s_Deck {Scan(1, false), Scan(2, false),  Scan(3, true),
                                             Scan(4, true),  Scan(290, true), Scan(300, true)};
    const np::MenuSource s_Source = np::DecideMenuSource(s_Deck, np::kPauseRestartPatch, "dashboard.json");
    CHECK(s_Source.ok);
    CHECK(s_Source.patch == 4);
    CHECK(s_Source.reason.empty());

    // Order does not matter.
    const std::vector<np::PatchScan> s_Shuffled {Scan(4, true), Scan(1, false), Scan(3, true)};
    CHECK(np::DecideMenuSource(s_Shuffled, np::kPauseRestartPatch, "dashboard.json").patch == 4);

    // A newer patch deleting it.
    const std::vector<np::PatchScan> s_Deleted {Scan(4, true), Scan(5, false, true)};
    const np::MenuSource s_Del = np::DecideMenuSource(s_Deleted, np::kPauseRestartPatch, "dashboard.json");
    CHECK_FALSE(s_Del.ok);
    CHECK(s_Del.reason.find("chunk0patch5.rpkg deletes dashboard.json") != std::string::npos);

    // Deleted and re-added in the same patch: held.
    const std::vector<np::PatchScan> s_Readded {Scan(4, true), Scan(5, true, true)};
    CHECK(np::DecideMenuSource(s_Readded, np::kPauseRestartPatch, "dashboard.json").patch == 5);

    // None holds it.
    const std::vector<np::PatchScan> s_None {Scan(1, false), Scan(2, false)};
    const np::MenuSource s_Missing = np::DecideMenuSource(s_None, np::kPauseRestartPatch, "dashboard.json");
    CHECK_FALSE(s_Missing.ok);
    CHECK(s_Missing.reason.find("no chunk0 patch package holds dashboard.json") != std::string::npos);

    // An unreadable package newer than the holder may replace it; an older one cannot.
    const std::vector<np::PatchScan> s_NewerBad {Scan(4, true), Scan(5, false, false, false)};
    const np::MenuSource s_Bad = np::DecideMenuSource(s_NewerBad, np::kPauseRestartPatch, "dashboard.json");
    CHECK_FALSE(s_Bad.ok);
    CHECK(s_Bad.reason.find("chunk0patch5.rpkg could not be read (could not open it)") != std::string::npos);

    const std::vector<np::PatchScan> s_OlderBad {Scan(1, false, false, false), Scan(4, true)};
    CHECK(np::DecideMenuSource(s_OlderBad, np::kPauseRestartPatch, "dashboard.json").patch == 4);
}

TEST_CASE("quick start: a resource is read back from a version-1 and a version-2 package") {
    std::vector<pkg::PackageResource> s_Resources(3);
    s_Resources[0].hash = 0x0011;
    s_Resources[0].type = "TEMP";
    s_Resources[0].data = {1, 2, 3};
    s_Resources[0].refs = {{0x1F, 0x0099}, {0x80, 0x0098}}; // the info walk must skip its reference table
    s_Resources[1].hash = np::kDashboardJsonHash;
    s_Resources[1].type = "JSON";
    const std::string s_Json = Dashboard(2);
    s_Resources[1].data.assign(s_Json.begin(), s_Json.end());
    s_Resources[2].hash = 0x0022;
    s_Resources[2].type = "JSON";
    s_Resources[2].data = {'{', '}'};
    const std::vector<uint8_t> s_V1 = pkg::BuildPatchPackage(s_Resources);

    for (const std::vector<uint8_t>& s_Package : {s_V1, AsVersion2(s_V1, {0x0033, 0x0044})}) {
        auto s_In = Stream(s_Package);
        const pkg::ResourceRead s_Read = pkg::ReadRpkgResource(s_In, true, np::kDashboardJsonHash, 1 << 20);
        CHECK(s_Read.ok);
        CHECK(s_Read.error.empty());
        CHECK(s_Read.type == "JSON");
        CHECK(s_Read.data == s_Json);

        auto s_In2 = Stream(s_Package);
        const pkg::ResourceRead s_Last = pkg::ReadRpkgResource(s_In2, true, 0x0022, 1 << 20);
        CHECK(s_Last.ok);
        CHECK(s_Last.data == "{}");

        auto s_In3 = Stream(s_Package);
        const pkg::ResourceRead s_Absent = pkg::ReadRpkgResource(s_In3, true, 0x0033, 1 << 20);
        CHECK_FALSE(s_Absent.ok);
        CHECK(s_Absent.error == "the resource is not in the package");

        auto s_In4 = Stream(s_Package);
        const pkg::ResourceRead s_Large = pkg::ReadRpkgResource(s_In4, true, np::kDashboardJsonHash, 100);
        CHECK_FALSE(s_Large.ok);
        CHECK(s_Large.data.empty());
    }
}

TEST_CASE("quick start: bad and cut packages are reported, not read") {
    std::istringstream s_Empty("");
    CHECK_FALSE(pkg::ReadRpkgResource(s_Empty, true, 1, 1 << 20).ok);

    std::istringstream s_Magic("XXXX0000000000000000");
    CHECK(pkg::ReadRpkgResource(s_Magic, true, 1, 1 << 20).error == "not a resource package (bad magic)");

    const std::vector<np::MenuFile> s_Files {{np::kDashboardJsonHash, Dashboard(2)}};
    std::vector<uint8_t> s_Cut = np::MenuPackage(s_Files);
    s_Cut.resize(s_Cut.size() - 10); // data cut short
    auto s_In = Stream(s_Cut);
    const pkg::ResourceRead s_Read = pkg::ReadRpkgResource(s_In, true, np::kDashboardJsonHash, 1 << 20);
    CHECK_FALSE(s_Read.ok);
    CHECK(s_Read.error == "resource data runs past the end of the file");

    std::vector<uint8_t> s_Index = np::MenuPackage(s_Files);
    s_Index.resize(30); // cut inside the index
    auto s_In2 = Stream(s_Index);
    CHECK(pkg::ReadRpkgResource(s_In2, true, np::kDashboardJsonHash, 1 << 20).error ==
          "file shorter than its resource index");
}

TEST_CASE("quick start: NoPenalty's package with either or both menu files is its own") {
    const std::string s_Dashboard = *np::PatchDashboardJson(Dashboard(2));
    const std::vector<np::MenuFile> s_Both {{np::kRestartJsonHash, np::PatchedRestartJson()},
                                            {np::kDashboardJsonHash, s_Dashboard}};
    const std::vector<uint8_t> s_Package = np::MenuPackage(s_Both);
    CHECK(np::IsOwnMenuRpkg(s_Package));

    // Both files read back from it.
    auto s_In = Stream(s_Package);
    CHECK(pkg::ReadRpkgResource(s_In, true, np::kDashboardJsonHash, 1 << 20).data == s_Dashboard);
    auto s_In2 = Stream(s_Package);
    CHECK(pkg::ReadRpkgResource(s_In2, true, np::kRestartJsonHash, 1 << 20).data == np::PatchedRestartJson());

    const std::vector<np::MenuFile> s_DashboardOnly {{np::kDashboardJsonHash, s_Dashboard}};
    CHECK(np::IsOwnMenuRpkg(np::MenuPackage(s_DashboardOnly)));

    // The first version's dashboard.json (start-contract by id) is the mod's
    // too, so its package is replaced by the planning-page one.
    std::string s_Earlier = Dashboard(2);

    for (size_t s_At = s_Earlier.find(kVanillaAccept); s_At != std::string::npos; s_At = s_Earlier.find(kVanillaAccept))
        s_Earlier.replace(s_At, kVanillaAccept.size(), kEarlierAccept);

    CHECK(np::IsOwnMenuRpkg(np::MenuPackage(std::vector<np::MenuFile> {{np::kDashboardJsonHash, s_Earlier}})));
    CHECK(np::IsOwnMenuRpkg(np::MenuPackage(std::vector<np::MenuFile> {{np::kRestartJsonHash, np::PatchedRestartJson()},
                                                                       {np::kDashboardJsonHash, s_Earlier}})));
    CHECK(np::MenuPackage(std::vector<np::MenuFile> {{np::kDashboardJsonHash, s_Earlier}}) !=
          np::MenuPackage(s_DashboardOnly));

    // The package of earlier versions (restart.json alone) is the mod's too.
    CHECK(np::IsOwnMenuRpkg(fixtures::BuildPatchRpkg(np::kRestartJsonHash, "JSON", np::PatchedRestartJson())));
    CHECK(np::MenuPackage(std::vector<np::MenuFile> {{np::kRestartJsonHash, np::PatchedRestartJson()}}) ==
          fixtures::BuildPatchRpkg(np::kRestartJsonHash, "JSON", np::PatchedRestartJson()));
}

TEST_CASE("quick start: other packages are not NoPenalty's") {
    // The vanilla files (without the mod's change).
    const std::vector<np::MenuFile> s_Vanilla {{np::kDashboardJsonHash, Dashboard(2)}};
    CHECK_FALSE(np::IsOwnMenuRpkg(np::MenuPackage(s_Vanilla)));
    const std::vector<np::MenuFile> s_VanillaRestart {{np::kRestartJsonHash, std::string(np::VanillaRestartJson())}};
    CHECK_FALSE(np::IsOwnMenuRpkg(np::MenuPackage(s_VanillaRestart)));

    // Another resource alongside.
    const std::vector<np::MenuFile> s_Extra {{np::kDashboardJsonHash, *np::PatchDashboardJson(Dashboard(2))},
                                             {0x0012, "{}"}};
    CHECK_FALSE(np::IsOwnMenuRpkg(np::MenuPackage(s_Extra)));

    // Not JSON, empty, a version-2 package, garbage.
    CHECK_FALSE(np::IsOwnMenuRpkg(
        fixtures::BuildPatchRpkg(np::kDashboardJsonHash, "TEMP", *np::PatchDashboardJson(Dashboard(2)))));
    CHECK_FALSE(np::IsOwnMenuRpkg(pkg::BuildPatchPackage({})));
    const std::vector<np::MenuFile> s_Own {{np::kDashboardJsonHash, *np::PatchDashboardJson(Dashboard(2))}};
    CHECK_FALSE(np::IsOwnMenuRpkg(AsVersion2(np::MenuPackage(s_Own), {})));
    CHECK_FALSE(np::IsOwnMenuRpkg(std::vector<uint8_t>(100, 0)));
}

TEST_CASE("quick start: server responses listing dashboard.json") {
    CHECK(np::MentionsDashboardJson(R"({"blobs":["menusystem/pages/hub/dashboard/dashboard.json"]})"));
    CHECK_FALSE(
        np::MentionsDashboardJson(R"({"blobs":["menusystem/pages/hub/dashboard/category_live/livetiles.json"]})"));
    CHECK_FALSE(np::MentionsDashboardJson(""));
}
