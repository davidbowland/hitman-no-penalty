#include "Text.h"

namespace np {

std::string ToLower(std::string_view p_Text) {
    std::string s_Out(p_Text);

    for (char& s_Char : s_Out) {
        if (s_Char >= 'A' && s_Char <= 'Z')
            s_Char = static_cast<char>(s_Char - 'A' + 'a');
    }

    return s_Out;
}

std::string SingleLine(std::string_view p_Text, size_t p_MaxChars) {
    std::string s_Out;
    s_Out.reserve(p_Text.size() < p_MaxChars ? p_Text.size() : p_MaxChars);

    for (size_t i = 0; i < p_Text.size() && i < p_MaxChars; ++i) {
        const unsigned char s_Char = static_cast<unsigned char>(p_Text[i]);
        s_Out.push_back(s_Char < 0x20 || s_Char == 0x7F ? ' ' : static_cast<char>(s_Char));
    }

    if (p_Text.size() > p_MaxChars)
        s_Out += "... (" + std::to_string(p_Text.size()) + " chars)";

    return s_Out;
}

std::string_view Trim(std::string_view p_Text) {
    while (!p_Text.empty() && (p_Text.back() == '\r' || p_Text.back() == ' ' || p_Text.back() == '\t'))
        p_Text.remove_suffix(1);

    while (!p_Text.empty() && (p_Text.front() == ' ' || p_Text.front() == '\t'))
        p_Text.remove_prefix(1);

    return p_Text;
}

} // namespace np
