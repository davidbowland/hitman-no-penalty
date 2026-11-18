#include "PauseRestart.h"

#include <algorithm>
#include <cctype>

namespace np {

namespace {

constexpr std::string_view kVanilla =
    R"j({"$if":{"$condition":{"$or":[{"$and":["$not $eq({$currentcontractcontext}.ContractType,elusive)",)j"
    R"j("$not $eq({$currentcontractcontext}.ContractType,arcade)",)j"
    R"j("$not $eq({$currentcontractcontext}.ContractType,evergreen)"]},"$isallowedtorestart"]},)j"
    R"j("$then":{"$include":{"$path":"menusystem/pages/pause/pausemenu/restartnoconditions.json"}}}})j";

constexpr std::string_view kClause = R"j({"$and":["$eq({$currentcontractcontext}.ContractType,evergreen)",)j"
                                     R"j("$not $eq({$currentcontractcontext}.ContractLocation,LOCATION_SNUG)"]})j";

constexpr std::string_view kOrPrefix = R"({"$if":{"$condition":{"$or":[)";

} // namespace

std::string_view VanillaRestartJson() {
    return kVanilla;
}

std::string_view FreelancerRestartClause() {
    return kClause;
}

std::optional<std::string> PatchRestartJson(std::string_view p_Vanilla) {
    if (p_Vanilla.substr(0, kOrPrefix.size()) != kOrPrefix || p_Vanilla.find(kClause) != std::string_view::npos)
        return std::nullopt;

    // Find the "]" closing the "$or" array, skipping strings and nested brackets.
    int s_Depth = 1;
    bool s_InString = false;
    bool s_Escaped = false;

    for (size_t i = kOrPrefix.size(); i < p_Vanilla.size(); ++i) {
        const char c = p_Vanilla[i];

        if (s_InString) {
            if (s_Escaped)
                s_Escaped = false;
            else if (c == '\\')
                s_Escaped = true;
            else if (c == '"')
                s_InString = false;

            continue;
        }

        if (c == '"') {
            s_InString = true;
        }
        else if (c == '[' || c == '{') {
            ++s_Depth;
        }
        else if (c == ']' || c == '}') {
            if (--s_Depth == 0) {
                if (c != ']')
                    return std::nullopt;

                const bool s_Empty = i == kOrPrefix.size();
                std::string s_Out(p_Vanilla.substr(0, i));
                s_Out += s_Empty ? "" : ",";
                s_Out += kClause;
                s_Out += p_Vanilla.substr(i);
                return s_Out;
            }
        }
    }

    return std::nullopt;
}

std::string PatchedRestartJson() {
    return PatchRestartJson(kVanilla).value_or(std::string());
}

std::optional<int> Chunk0PatchNumber(std::string_view p_FileName) {
    return pkg::ChunkPatchNumber(0, p_FileName);
}

NewestHolder FindNewestHolder(std::span<const PatchScan> p_Scans, int p_OwnPatch) {
    NewestHolder s_Holder;

    for (const PatchScan& s_Patch : p_Scans) {
        if (s_Patch.number >= p_OwnPatch)
            continue;

        if (!s_Patch.scan.ok) {
            if (s_Patch.number > s_Holder.unreadable) {
                s_Holder.unreadable = s_Patch.number;
                s_Holder.unreadableError = s_Patch.scan.error;
            }

            continue;
        }

        if ((s_Patch.scan.contains || s_Patch.scan.deletes) && s_Patch.number > s_Holder.patch) {
            s_Holder.patch = s_Patch.number;
            s_Holder.deletes = s_Patch.scan.deletes && !s_Patch.scan.contains;
        }
    }

    return s_Holder;
}

InstallDecision DecideInstall(std::span<const PatchScan> p_Scans) {
    InstallDecision s_Decision;

    for (const PatchScan& s_Patch : p_Scans) {
        if (s_Patch.number > kPauseRestartPatch && s_Patch.scan.ok && s_Patch.scan.contains)
            s_Decision.overriddenBy.push_back(s_Patch.number);
    }

    std::sort(s_Decision.overriddenBy.begin(), s_Decision.overriddenBy.end());
    const NewestHolder s_Holder = FindNewestHolder(p_Scans, kPauseRestartPatch);

    if (s_Holder.unreadable >= kVanillaRestartPatch) {
        s_Decision.reason = "chunk0patch" + std::to_string(s_Holder.unreadable) + ".rpkg could not be read (" +
                            s_Holder.unreadableError + "), so whether it changes restart.json is unknown";
        return s_Decision;
    }

    if (s_Holder.patch < 0) {
        s_Decision.reason = "no chunk0 patch package holds restart.json (expected chunk0patch" +
                            std::to_string(kVanillaRestartPatch) +
                            ".rpkg); the game files differ from what the mod was built against";
        return s_Decision;
    }

    if (s_Holder.patch != kVanillaRestartPatch || s_Holder.deletes) {
        s_Decision.reason = "chunk0patch" + std::to_string(s_Holder.patch) + ".rpkg " +
                            (s_Holder.deletes ? "deletes" : "replaces") + " restart.json after chunk0patch" +
                            std::to_string(kVanillaRestartPatch) +
                            ".rpkg, whose version the mod's copy is based on (a game update changed the menu file; "
                            "the mod needs an update)";
        return s_Decision;
    }

    s_Decision.install = true;
    return s_Decision;
}

bool IsLoggableRestartBody(const MenuScan& p_Scan, std::string_view p_Text) {
    return p_Scan.restartBody && p_Text.size() < 4096 && p_Text.substr(0, 5) == R"({"$if)";
}

MenuScan ScanMenuText(std::string_view p_Text) {
    MenuScan s_Scan;
    constexpr std::string_view kMenu = "menusystem/";

    s_Scan.restartListed = p_Text.find("pausemenu/restart.json") != std::string_view::npos;
    s_Scan.restartBody = p_Text.find("pausemenu/restartnoconditions.json") != std::string_view::npos &&
                         p_Text.find("$isallowedtorestart") != std::string_view::npos;
    s_Scan.dynamicResources = p_Text.find("dynamic_resources") != std::string_view::npos;

    for (size_t s_At = p_Text.find(kMenu); s_At != std::string_view::npos; s_At = p_Text.find(kMenu, s_At + 1)) {
        ++s_Scan.menuPaths;

        // The path runs to the next quote, comma, bracket or whitespace.
        size_t s_End = s_At;

        while (s_End < p_Text.size() && s_End - s_At < 200) {
            const char c = p_Text[s_End];

            if (c == '"' || c == ',' || c == ']' || c == '}' || c == '\\' || c == '?' || c == '&' || c == '#' ||
                std::isspace(static_cast<unsigned char>(c)))
                break;

            ++s_End;
        }

        const std::string_view s_Path = p_Text.substr(s_At, s_End - s_At);

        if (s_Scan.pausePaths.size() < 16 && s_Path.find("pause") != std::string_view::npos &&
            std::find(s_Scan.pausePaths.begin(), s_Scan.pausePaths.end(), s_Path) == s_Scan.pausePaths.end())
            s_Scan.pausePaths.emplace_back(s_Path);

        if (s_Scan.menuFiles.size() < 16 &&
            std::find(s_Scan.menuFiles.begin(), s_Scan.menuFiles.end(), s_Path) == s_Scan.menuFiles.end())
            s_Scan.menuFiles.emplace_back(s_Path);
    }

    return s_Scan;
}

bool IsPenaltyLookingEvent(std::string_view p_Name) {
    if (p_Name == "ContractFailed")
        return false;

    return p_Name == "CpdSet" || p_Name == "ContractEnd" || p_Name == "ExitInventory" ||
           p_Name.find("Failed") != std::string_view::npos || p_Name.find("Payout") != std::string_view::npos ||
           p_Name.find("Merces") != std::string_view::npos;
}

bool IsRestartEvent(std::string_view p_Name, std::string_view p_Json) {
    return p_Name == "ContractFailed" && p_Json.find("OnRestartLevel") != std::string_view::npos;
}

} // namespace np
