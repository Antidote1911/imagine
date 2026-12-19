// Lecture d'un nombre décimal écrit avec un point, quelle que soit la langue du programme : strtod et snprintf
// suivent la langue réglée par Qt (virgule en français), std::from_chars non.
#pragma once

#include <charconv>
#include <cmath>
#include <string_view>

namespace img {

// Tout le texte doit être lu. Accepte un signe + ou -, comme strtod ; au-delà des doubles : l'infini, ou 0.
inline bool parseDecimal(std::string_view text, double& value)
{
    std::string_view t = text;
    if (t.size() > 1 && t.front() == '+' && t[1] != '-' && t[1] != '+') t.remove_prefix(1);
    if (t.empty()) return false;
    const char* end = t.data() + t.size();
    const auto [ptr, ec] = std::from_chars(t.data(), end, value);
    if (ptr != end) return false;
    if (ec == std::errc::result_out_of_range) {
        const size_t e = t.find_first_of("eE");
        const bool tiny = e != std::string_view::npos && e + 1 < t.size() && t[e + 1] == '-';
        value = tiny ? 0.0 : (t.front() == '-' ? -HUGE_VAL : HUGE_VAL);
        return true;
    }
    return ec == std::errc();
}

} // namespace img
