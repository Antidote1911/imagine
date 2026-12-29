#include "numexpr.h"

#include <charconv>
#include <cmath>

namespace img {

namespace {

struct Reader {
    std::string_view rest;

    char next()
    {
        while (!rest.empty() && rest.front() == ' ') rest.remove_prefix(1);
        return rest.empty() ? '\0' : rest.front();
    }
    bool take(char c)
    {
        if (next() != c) return false;
        rest.remove_prefix(1);
        return true;
    }
    std::optional<double> number()
    {
        next();
        double v = 0;
        const auto [end, error] = std::from_chars(rest.data(), rest.data() + rest.size(), v, std::chars_format::fixed);
        if (error != std::errc() || rest.front() == '-' || (rest.front() != '.' && (rest.front() < '0' || rest.front() > '9'))) return std::nullopt;
        rest.remove_prefix(static_cast<size_t>(end - rest.data()));
        return v;
    }
    // Les opérations de priorité least au moins : 1 pour + et -, 2 pour × et ÷, 3 pour la puissance
    std::optional<double> expression(int least, int depth)
    {
        if (depth >= 32) return std::nullopt;
        std::optional<double> left;
        if (take('+')) left = expression(3, depth + 1);
        else if (take('-')) {
            left = expression(3, depth + 1);
            if (left) left = -*left;
        } else if (take('(')) {
            left = expression(0, depth + 1);
            if (!take(')')) return std::nullopt;
        } else left = number();
        while (left) {
            const char op = next();
            const int rank = op == '+' || op == '-' ? 1 : op == '*' || op == '/' ? 2 : op == '^' ? 3 : 0;
            if (!rank || rank < least) break;
            rest.remove_prefix(1);
            const auto right = expression(rank == 3 ? 3 : rank + 1, depth + 1); // 2^3^2 : par la droite
            if (!right || (op == '/' && *right == 0)) return std::nullopt;
            left = op == '+' ? *left + *right : op == '-' ? *left - *right : op == '*' ? *left * *right : op == '/' ? *left / *right : std::pow(*left, *right);
            if (!std::isfinite(*left)) return std::nullopt;
        }
        return left;
    }
};

} // namespace

std::optional<double> evaluateArithmetic(std::string_view text)
{
    if (text.size() > 1024) return std::nullopt;
    Reader r{text};
    const auto v = r.expression(0, 0);
    return v && !r.next() ? v : std::nullopt;
}

} // namespace img
