#include "DialogText.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace np {

namespace {

constexpr std::array<uint32_t, 4> kKey = {0x53527737, 0x7506499E, 0xBD39AEE3, 0xA59E7268};
constexpr uint32_t kDelta = 0x9E3779B9;
constexpr uint32_t kRounds = 32;
constexpr size_t kBlockBytes = 8;

struct Message {
    uint32_t id;
    bool DialogTextOptions::* option;
    std::string_view prefix; // the game's English text starts with it
    std::string_view text;
};

constexpr std::string_view kAbortText = "Are you sure you want to abort your current Campaign? This will reset the "
                                        "Campaign Progress. You will keep your Merces and Freelancer Tools.";

constexpr std::array<Message, 4> kMessages = {{
    // "... cost half of your Merces, and you will lose all Freelancer Tools."
    {0x6D596178, &DialogTextOptions::keepOnAbort, "Are you sure you want to abort your current ", kAbortText},
    // "... cost all of your Merces, and you will lose all Freelancer Tools."
    {0xE5145CD1, &DialogTextOptions::keepOnAbort, "Are you sure you want to abort your current ", kAbortText},
    {0xEED30145, &DialogTextOptions::keepOnToggle,
     "Are you sure you want to enable Hardcore Mode? This will remove ALL of your currently owned Freelancer Tools.",
     "Are you sure you want to enable Hardcore Mode? You will keep your Freelancer Tools. Check your intel for more "
     "information on Hardcore Mode."},
    {0xDBE92BFA, &DialogTextOptions::keepOnToggle,
     "Are you sure you want to disable Hardcore Mode? This will remove ALL of your currently owned Freelancer Tools.",
     "Are you sure you want to disable Hardcore Mode? You will keep your Freelancer Tools."},
}};

const Message* MessageOf(uint32_t p_Id) {
    const auto s_It = std::ranges::find(kMessages, p_Id, &Message::id);
    return s_It == kMessages.end() ? nullptr : &*s_It;
}

uint32_t GetU32(std::string_view p_Data, size_t p_At) {
    uint32_t s_Value = 0;

    for (size_t i = 0; i < 4; ++i)
        s_Value |= static_cast<uint32_t>(static_cast<uint8_t>(p_Data[p_At + i])) << (8 * i);

    return s_Value;
}

void PutU32(std::string& p_Out, uint32_t p_Value) {
    for (int i = 0; i < 4; ++i)
        p_Out += static_cast<char>(static_cast<uint8_t>(p_Value >> (8 * i)));
}

struct Entry {
    uint32_t id = 0;
    std::string stored;
};

using Language = std::vector<Entry>;

// The file's languages, or empty when any part of it is not as DialogText.h says.
std::optional<std::vector<Language>> Parse(std::string_view p_File) {
    if (p_File.size() < 5 || p_File.size() > kMaxDialogTextSize || p_File[0] != 0)
        return std::nullopt;

    const uint32_t s_First = GetU32(p_File, 1);

    if (s_First < 5 || s_First > p_File.size() || (s_First - 1) % 4 != 0)
        return std::nullopt;

    std::vector<Language> s_Languages;
    size_t s_At = s_First;

    for (size_t s_Table = 1; s_Table < s_First; s_Table += 4) {
        if (GetU32(p_File, s_Table) != s_At || p_File.size() - s_At < 4)
            return std::nullopt;

        const uint32_t s_Count = GetU32(p_File, s_At);
        s_At += 4;
        Language s_Language;

        for (uint32_t i = 0; i < s_Count; ++i) {
            if (p_File.size() - s_At < 8)
                return std::nullopt;

            const uint32_t s_Id = GetU32(p_File, s_At);
            const uint32_t s_Size = GetU32(p_File, s_At + 4);
            s_At += 8;

            // The text and its closing 0.
            if (s_Size >= p_File.size() - s_At || p_File[s_At + s_Size] != 0)
                return std::nullopt;

            s_Language.push_back({s_Id, std::string(p_File.substr(s_At, s_Size))});
            s_At += size_t(s_Size) + 1;
        }

        s_Languages.push_back(std::move(s_Language));
    }

    if (s_At != p_File.size())
        return std::nullopt;

    return s_Languages;
}

std::string Serialize(const std::vector<Language>& p_Languages) {
    std::string s_Table(1, '\0');
    std::string s_Data;
    const size_t s_First = 1 + 4 * p_Languages.size();

    for (const Language& s_Language : p_Languages) {
        PutU32(s_Table, static_cast<uint32_t>(s_First + s_Data.size()));
        PutU32(s_Data, static_cast<uint32_t>(s_Language.size()));

        for (const Entry& s_Entry : s_Language) {
            PutU32(s_Data, s_Entry.id);
            PutU32(s_Data, static_cast<uint32_t>(s_Entry.stored.size()));
            s_Data += s_Entry.stored;
            s_Data += '\0';
        }
    }

    return s_Table + s_Data;
}

} // namespace

std::string EncryptGameText(std::string_view p_Text) {
    std::string s_Padded(p_Text);
    s_Padded.resize((p_Text.size() + kBlockBytes - 1) / kBlockBytes * kBlockBytes, '\0');
    std::string s_Out;

    for (size_t i = 0; i < s_Padded.size(); i += kBlockBytes) {
        uint32_t s_A = GetU32(s_Padded, i);
        uint32_t s_B = GetU32(s_Padded, i + 4);
        uint32_t s_Sum = 0;

        for (uint32_t r = 0; r < kRounds; ++r) {
            s_A += (((s_B << 4) ^ (s_B >> 5)) + s_B) ^ (s_Sum + kKey[s_Sum & 3]);
            s_Sum += kDelta;
            s_B += (((s_A << 4) ^ (s_A >> 5)) + s_A) ^ (s_Sum + kKey[(s_Sum >> 11) & 3]);
        }

        PutU32(s_Out, s_A);
        PutU32(s_Out, s_B);
    }

    return s_Out;
}

std::string DecryptGameText(std::string_view p_Stored) {
    std::string s_Out;

    if (p_Stored.size() % kBlockBytes != 0)
        return s_Out;

    for (size_t i = 0; i < p_Stored.size(); i += kBlockBytes) {
        uint32_t s_A = GetU32(p_Stored, i);
        uint32_t s_B = GetU32(p_Stored, i + 4);
        uint32_t s_Sum = kDelta * kRounds;

        for (uint32_t r = 0; r < kRounds; ++r) {
            s_B -= (((s_A << 4) ^ (s_A >> 5)) + s_A) ^ (s_Sum + kKey[(s_Sum >> 11) & 3]);
            s_Sum -= kDelta;
            s_A -= (((s_B << 4) ^ (s_B >> 5)) + s_B) ^ (s_Sum + kKey[s_Sum & 3]);
        }

        PutU32(s_Out, s_A);
        PutU32(s_Out, s_B);
    }

    s_Out.erase(s_Out.find_last_not_of('\0') + 1);
    return s_Out;
}

DialogTextPatch PatchDialogText(std::string_view p_File, const DialogTextOptions& p_Options) {
    DialogTextPatch s_Patch;
    std::optional<std::vector<Language>> s_Languages = Parse(p_File);

    if (!s_Languages || Serialize(*s_Languages) != p_File) {
        s_Patch.error = "the text file's layout is not the one the mod knows";
        return s_Patch;
    }

    for (Language& s_Language : *s_Languages) {
        for (Entry& s_Entry : s_Language) {
            const Message* s_Message = MessageOf(s_Entry.id);

            if (!s_Message || !(p_Options.*(s_Message->option)) ||
                !DecryptGameText(s_Entry.stored).starts_with(s_Message->prefix))
                continue;

            s_Entry.stored = EncryptGameText(s_Message->text);
            ++s_Patch.replaced;
        }
    }

    if (s_Patch.replaced == 0) {
        s_Patch.error = "none of the messages is in the text file as the mod knows it";
        return s_Patch;
    }

    s_Patch.data = Serialize(*s_Languages);
    s_Patch.ok = true;
    return s_Patch;
}

bool IsPatchedDialogText(std::string_view p_File) {
    const std::optional<std::vector<Language>> s_Languages = Parse(p_File);

    if (!s_Languages)
        return false;

    return std::ranges::any_of(*s_Languages, [](const Language& p_Language) {
        return std::ranges::any_of(p_Language, [](const Entry& p_Entry) {
            return MessageOf(p_Entry.id) &&
                   DecryptGameText(p_Entry.stored).find(kDialogTextMarker) != std::string::npos;
        });
    });
}

} // namespace np
