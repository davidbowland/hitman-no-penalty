#pragma once

#include <cstddef>
#include <string>
#include <string_view>

// The safehouse's Abort Campaign and hardcore confirmations, reworded to say what is kept (settings
// keep_on_abort_campaign and keep_tools_on_hardcore_toggle). Unlike the pause menu's messages (ExitPrompt.h) they do
// not go through the game's text lookup, so the mod puts a copy of the game's current text file (kDialogTextHash) with
// new English messages in its menu patch package. Pure logic; MenuPackageGlue.cpp does the file parts.
//
// Text file (LOCR) layout, as the game stores it:
//   version u8 (0) | offset u32 per language, up to the first language's data
//   per language: count u32 | count entries: text ID u32 | size u32 | size bytes, XTEA-encrypted, zero-padded to a
//   multiple of 8 | 0 u8
namespace np {

// Larger than the game's file (about 76 KB). Keeps the mod's menu package under IsOwnMenuRpkg's limit.
inline constexpr size_t kMaxDialogTextSize = size_t(512) << 10;

struct DialogTextOptions {
    bool keepOnAbort = false;  // keep_on_abort_campaign: the abort messages
    bool keepOnToggle = false; // keep_tools_on_hardcore_toggle: the hardcore messages

    bool Any() const { return keepOnAbort || keepOnToggle; }
};

struct DialogTextPatch {
    bool ok = false;
    std::string error; // why not, when !ok
    std::string data;  // the whole changed file, when ok
    size_t replaced = 0;
};

// p_File with the messages p_Options asks for replaced. Only a message whose text is still the English one the mod
// knows is replaced; every other text is kept byte for byte. Not ok when nothing was replaced, or when p_File does not
// have exactly the layout above.
DialogTextPatch PatchDialogText(std::string_view p_File, const DialogTextOptions& p_Options);

// p_File is a text file changed by the mod, any version: one of the messages above holds kDialogTextMarker.
bool IsPatchedDialogText(std::string_view p_File);

// In every message the mod writes and none of the game's. A reworded message must keep it, or the mod would take its
// own earlier package for another mod's.
inline constexpr std::string_view kDialogTextMarker = "You will keep your ";

// A text as the file stores it (encrypted and padded), and back (without the padding; empty when the size is not a
// multiple of 8).
std::string EncryptGameText(std::string_view p_Text);
std::string DecryptGameText(std::string_view p_Stored);

} // namespace np
