#pragma once
#include <string_view>

namespace ghnexia {

inline bool OptedIn(std::string_view value) noexcept
{
    constexpr std::string_view whitespace = " \t\r\n";
    const size_t first = value.find_first_not_of(whitespace);
    return first != std::string_view::npos && value[first] == '1' &&
           value.find_first_not_of(whitespace, first + 1) == std::string_view::npos;
}

} // namespace ghnexia
