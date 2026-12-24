#include "doctest.h"

#include "PackageFixtures.h"

#include "DialogText.h"
#include "QuickStart.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

constexpr uint32_t kAbortHalf = 0x6D596178;
constexpr uint32_t kAbortAll = 0xE5145CD1;
constexpr uint32_t kEnable = 0xEED30145;
constexpr uint32_t kDisable = 0xDBE92BFA;
constexpr uint32_t kOther = 0x12345678;

using Texts = std::vector<std::pair<uint32_t, std::string>>;

void Put(std::string& p_Out, uint32_t p_Value) {
    for (int i = 0; i < 4; ++i)
        p_Out += static_cast<char>(static_cast<uint8_t>(p_Value >> (8 * i)));
}

std::string File(const std::vector<Texts>& p_Languages) {
    std::string s_Table(1, '\0');
    std::string s_Data;

    for (const Texts& s_Texts : p_Languages) {
        Put(s_Table, static_cast<uint32_t>(1 + 4 * p_Languages.size() + s_Data.size()));
        Put(s_Data, static_cast<uint32_t>(s_Texts.size()));

        for (const auto& [s_Id, s_Text] : s_Texts) {
            const std::string s_Stored = np::EncryptGameText(s_Text);
            Put(s_Data, s_Id);
            Put(s_Data, static_cast<uint32_t>(s_Stored.size()));
            s_Data += s_Stored + '\0';
        }
    }

    return s_Table + s_Data;
}

const std::string kAbortGame = "Are you sure you want to abort your current Campaign? This will reset the Campaign "
                               "Progress, cost half of your Merces, and you will lose all Freelancer Tools.";
const std::string kAbortAllGame = "Are you sure you want to abort your current Campaign? <br>This will reset the "
                                  "Campaign Progress, cost all of your Merces, and you will lose all Freelancer Tools.";
const std::string kEnableGame = "Are you sure you want to enable Hardcore Mode? This will remove ALL of your currently "
                                "owned Freelancer Tools. Check your intel for more information on Hardcore Mode.";
const std::string kDisableGame = "Are you sure you want to disable Hardcore Mode? This will remove ALL of your "
                                 "currently owned Freelancer Tools.";
const std::string kAbortNew = "Are you sure you want to abort your current Campaign? This will reset the Campaign "
                              "Progress. You will keep your Merces and Freelancer Tools.";
const std::string kEnableNew = "Are you sure you want to enable Hardcore Mode? You will keep your Freelancer Tools. "
                               "Check your intel for more information on Hardcore Mode.";
const std::string kDisableNew = "Are you sure you want to disable Hardcore Mode? You will keep your Freelancer Tools.";

const Texts kEnglish = {{kOther, "Merces"},
                        {kAbortHalf, kAbortGame},
                        {kAbortAll, kAbortAllGame},
                        {kEnable, kEnableGame},
                        {kDisable, kDisableGame}};
const Texts kGerman = {{kOther, "Merces"}, {kAbortHalf, "Kampagne wirklich abbrechen?"}};

constexpr np::DialogTextOptions kBoth {true, true};

} // namespace

TEST_CASE("dialog text: the cipher matches the game's") {
    // "Are you " as the game's text file stores it.
    CHECK(np::EncryptGameText("Are you ") == std::string("\x8D"
                                                         "\xD1"
                                                         "\x34"
                                                         "\x93"
                                                         "\x31"
                                                         "\x1E"
                                                         "\xB8"
                                                         "\xBE",
                                                         8));
    CHECK(np::DecryptGameText(np::EncryptGameText("Yes")) == "Yes");
    CHECK(np::EncryptGameText("12345678").size() == 8);
    CHECK(np::EncryptGameText("123456789").size() == 16);
    CHECK(np::DecryptGameText("1234567").empty());
}

TEST_CASE("dialog text: the English messages change and everything else is kept") {
    const np::DialogTextPatch s_Patch = np::PatchDialogText(File({kEnglish, kGerman}), kBoth);
    REQUIRE(s_Patch.ok);
    CHECK(s_Patch.replaced == 4);
    CHECK(s_Patch.data == File({{{kOther, "Merces"},
                                 {kAbortHalf, kAbortNew},
                                 {kAbortAll, kAbortNew},
                                 {kEnable, kEnableNew},
                                 {kDisable, kDisableNew}},
                                kGerman}));
}

TEST_CASE("dialog text: each setting changes only its own messages") {
    const np::DialogTextPatch s_Abort = np::PatchDialogText(File({kEnglish}), {true, false});
    CHECK(s_Abort.data == File({{{kOther, "Merces"},
                                 {kAbortHalf, kAbortNew},
                                 {kAbortAll, kAbortNew},
                                 {kEnable, kEnableGame},
                                 {kDisable, kDisableGame}}}));
    const np::DialogTextPatch s_Toggle = np::PatchDialogText(File({kEnglish}), {false, true});
    CHECK(s_Toggle.data == File({{{kOther, "Merces"},
                                  {kAbortHalf, kAbortGame},
                                  {kAbortAll, kAbortAllGame},
                                  {kEnable, kEnableNew},
                                  {kDisable, kDisableNew}}}));
    CHECK_FALSE(np::PatchDialogText(File({kEnglish}), {}).ok);
}

TEST_CASE("dialog text: a file without the known messages is refused") {
    CHECK_FALSE(np::PatchDialogText(File({kGerman}), kBoth).ok);
    CHECK_FALSE(np::PatchDialogText(File({{{kEnable, "Turn on Hardcore Mode?"}}}), kBoth).ok);
}

TEST_CASE("dialog text: a damaged or different layout is refused") {
    const std::string s_File = File({kEnglish, kGerman});

    for (size_t i = 0; i < s_File.size(); ++i)
        CHECK_FALSE(np::PatchDialogText(std::string_view(s_File).substr(0, i), kBoth).ok);

    CHECK_FALSE(np::PatchDialogText(s_File + '\0', kBoth).ok);

    for (const size_t s_At : {size_t(0), size_t(1), size_t(5), size_t(9), size_t(17), size_t(20)}) {
        std::string s_Bad = s_File;
        s_Bad[s_At] = static_cast<char>(0xFF);
        CHECK_FALSE(np::PatchDialogText(s_Bad, kBoth).ok);
    }

    CHECK_FALSE(np::PatchDialogText(std::string(np::kMaxDialogTextSize + 1, '\0'), kBoth).ok);
}

TEST_CASE("dialog text: the mod recognizes its own package, and not one with the game's text") {
    const std::string s_Game = File({kEnglish, kGerman});
    const auto s_Package = [](const std::string& p_Data) {
        return np::MenuPackage(std::vector<np::MenuFile> {{np::kDialogTextHash, p_Data, "LOCR"}});
    };

    for (const np::DialogTextOptions s_Options :
         {kBoth, np::DialogTextOptions {true, false}, np::DialogTextOptions {false, true}}) {
        const np::DialogTextPatch s_Patch = np::PatchDialogText(s_Game, s_Options);
        CHECK(np::IsPatchedDialogText(s_Patch.data));
        CHECK(np::IsOwnMenuRpkg(s_Package(s_Patch.data)));
        CHECK(np::IsOwnMenuRpkg(np::MenuPackage(std::vector<np::MenuFile> {
            {np::kRestartJsonHash, np::PatchedRestartJson()}, {np::kDialogTextHash, s_Patch.data, "LOCR"}})));
        CHECK_FALSE(np::IsOwnMenuRpkg(fixtures::BuildPatchRpkg(np::kDialogTextHash, "JSON", s_Patch.data)));
    }

    CHECK_FALSE(np::IsOwnMenuRpkg(s_Package(s_Game)));
}
