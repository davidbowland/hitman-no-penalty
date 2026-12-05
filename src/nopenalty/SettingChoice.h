#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <string_view>

namespace np {

// One choice of a [settings] dropdown (NpSetting::choices).
struct SettingChoice {
    std::string_view value; // the ini value
    const char* label;      // shown in the overlay
};

// The index of p_Text among p_Choices' values (ASCII case-insensitive, surrounding spaces and tabs ignored), or
// nullopt.
std::optional<size_t> ChoiceIndex(std::span<const SettingChoice> p_Choices, std::string_view p_Text);

} // namespace np
