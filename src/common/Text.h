#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace np {

// ASCII lower-case copy of p_Text.
std::string ToLower(std::string_view p_Text);

// The text with control characters (line breaks, tabs) replaced by spaces,
// cut after p_MaxChars characters with a "... (<total> chars)" note.
std::string SingleLine(std::string_view p_Text, size_t p_MaxChars);

// p_Text without its leading spaces and tabs and its trailing CR, spaces and tabs.
std::string_view Trim(std::string_view p_Text);

} // namespace np
