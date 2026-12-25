#include "postscriptfax.h"

#include <algorithm>
#include <memory>
#include <sstream>

namespace img::ps {

namespace {
// Codes de la recommandation T.4 : longueurs 0 à 63, puis 64 à 1728 par pas de 64
constexpr const char* kWhite =
    "00110101 000111 0111 1000 1011 1100 1110 1111 10011 10100 00111 01000 001000 000011 110100 110101 101010 101011 0100111 0001100 0001000 0010111 "
    "0000011 0000100 0101000 0101011 0010011 0100100 0011000 00000010 00000011 00011010 00011011 00010010 00010011 00010100 00010101 00010110 00010111 "
    "00101000 00101001 00101010 00101011 00101100 00101101 00000100 00000101 00001010 00001011 01010010 01010011 01010100 01010101 00100100 00100101 "
    "01011000 01011001 01011010 01011011 01001010 01001011 00110010 00110011 00110100 "
    "11011 10010 010111 0110111 00110110 00110111 01100100 01100101 01101000 01100111 011001100 011001101 011010010 011010011 011010100 011010101 "
    "011010110 011010111 011011000 011011001 011011010 011011011 010011000 010011001 010011010 011000 010011011";
constexpr const char* kBlack =
    "0000110111 010 11 10 011 0011 0010 00011 000101 000100 0000100 0000101 0000111 00000100 00000111 000011000 0000010111 0000011000 0000001000 "
    "00001100111 00001101000 00001101100 00000110111 00000101000 00000010111 00000011000 000011001010 000011001011 000011001100 000011001101 "
    "000001101000 000001101001 000001101010 000001101011 000011010010 000011010011 000011010100 000011010101 000011010110 000011010111 000001101100 "
    "000001101101 000011011010 000011011011 000001010100 000001010101 000001010110 000001010111 000001100100 000001100101 000001010010 000001010011 "
    "000000100100 000000110111 000000111000 000000100111 000000101000 000001011000 000001011001 000000101011 000000101100 000001011010 000001100110 "
    "000001100111 "
    "0000001111 000011001000 000011001001 000001011011 000000110011 000000110100 000000110101 0000001101100 0000001101101 0000001001010 0000001001011 "
    "0000001001100 0000001001101 0000001110010 0000001110011 0000001110100 0000001110101 0000001110110 0000001110111 0000001010010 0000001010011 "
    "0000001010100 0000001010101 0000001011010 0000001011011 0000001100100 0000001100101";
// 1792 à 2560, pour les deux couleurs
constexpr const char* kLong = "00000001000 00000001100 00000001101 000000010010 000000010011 000000010100 000000010101 000000010110 000000010111 000000011100 000000011101 "
                              "000000011110 000000011111";

constexpr int kBits = 13;
struct Code {
    int16_t run = -1;
    uint8_t length = 0;
};
using Table = std::array<Code, size_t{1} << kBits>;

Table tableOf(const char* codes)
{
    Table t;
    const auto add = [&t](const std::string& code, int run) {
        const int n = static_cast<int>(code.size());
        const size_t first = std::stoul(code, nullptr, 2) << (kBits - n);
        for (size_t i = 0; i < size_t{1} << (kBits - n); ++i) t[first + i] = {static_cast<int16_t>(run), static_cast<uint8_t>(n)};
    };
    std::istringstream own(codes), both(kLong);
    std::string code;
    for (int i = 0; own >> code; ++i) add(code, i < 64 ? i : (i - 63) * 64);
    for (int i = 28; both >> code; ++i) add(code, i * 64);
    return t;
}
} // namespace

Fax::Fax(const FaxParams& p) : p_(p)
{
    ref_.assign(3, static_cast<uint32_t>(p.columns)); // au-dessus de la première ligne, tout est blanc
}

uint32_t Fax::peek(const std::function<int()>& next, int n)
{
    while (have_ < n) {
        const int c = past_ ? -1 : next();
        if (c < 0) past_ += 8;
        bits_ = bits_ << 8 | static_cast<uint64_t>(std::max(c, 0));
        have_ += 8;
    }
    return static_cast<uint32_t>(bits_ >> (have_ - n)) & ((1u << n) - 1);
}

std::string Fax::rest() const
{
    std::string out;
    for (int at = (have_ - past_) / 8 - 1; at >= 0; --at) out.push_back(static_cast<char>(bits_ >> (past_ + at * 8)));
    return out;
}

int Fax::run(const std::function<int()>& next, bool black)
{
    static const auto white = std::make_unique<const Table>(tableOf(kWhite)), dark = std::make_unique<const Table>(tableOf(kBlack));
    size_t total = 0;
    for (;;) {
        const Code c = (black ? *dark : *white)[peek(next, kBits)];
        if (c.run < 0 || have_ - c.length < past_) return -1;
        skip(c.length);
        total += static_cast<size_t>(c.run);
        if (total > p_.columns) return -1;
        if (c.run < 64) return static_cast<int>(total);
    }
}

bool Fax::line1(const std::function<int()>& next)
{
    size_t at = 0;
    for (bool black = false; at < p_.columns; black = !black) {
        const int n = run(next, black);
        if (n < 0) return false;
        at += static_cast<size_t>(n);
        if (at > p_.columns) return false;
        cur_.push_back(static_cast<uint32_t>(at));
        if (cur_.size() > 2 * p_.columns + 4) return false; // des plages vides sans fin
    }
    return true;
}

bool Fax::line2(const std::function<int()>& next)
{
    const auto columns = static_cast<int64_t>(p_.columns);
    int64_t a0 = -1;
    bool black = false;
    size_t b = 0;
    while (a0 < columns) {
        // b1 : le premier changement du dessus, après a0, vers la couleur opposée
        while (b > 0 && ref_[b - 1] > a0) --b;
        while (b + 1 < ref_.size() && ref_[b] < columns && (ref_[b] <= a0 || (b % 2 == 1) != black)) ++b;
        const int64_t b1 = ref_[b], b2 = b + 1 < ref_.size() ? ref_[b + 1] : columns;
        const uint32_t code = peek(next, 7);
        if (have_ <= past_) return false;
        int delta = 0, length = 0;
        if (code >> 6) length = 1;
        else if (code >> 4 == 3) length = 3, delta = 1;
        else if (code >> 4 == 2) length = 3, delta = -1;
        else if (code >> 4 == 1) {
            skip(3);
            const int first = run(next, black), second = first < 0 ? -1 : run(next, !black);
            if (second < 0) return false;
            const int64_t a1 = std::max<int64_t>(a0, 0) + first, a2 = a1 + second;
            if (a2 > columns) return false;
            cur_.push_back(static_cast<uint32_t>(a1));
            cur_.push_back(static_cast<uint32_t>(a2));
            a0 = a2;
            continue;
        } else if (code >> 3 == 1) {
            skip(4);
            a0 = b2;
            continue;
        } else if (code >> 1 == 3) length = 6, delta = 2;
        else if (code >> 1 == 2) length = 6, delta = -2;
        else if (code == 3) length = 7, delta = 3;
        else if (code == 2) length = 7, delta = -3;
        else return false;
        skip(length);
        const int64_t a1 = b1 + delta;
        if (a1 < std::max<int64_t>(a0, 0) || a1 > columns || (a1 == a0 && a1 < columns)) return false;
        cur_.push_back(static_cast<uint32_t>(a1));
        a0 = a1;
        black = !black;
    }
    return true;
}

bool Fax::row(const std::function<int()>& next, std::string& out)
{
    if (p_.byteAlign) skip(have_ % 8);
    const bool enough = p_.rows && done_ >= p_.rows;
    bool two = p_.k < 0;
    if (p_.k < 0) {
        if (p_.endOfBlock && peek(next, 24) == 0x001001) {
            skip(24);
            return false;
        }
    } else {
        // Marques de fin de ligne : des zéros puis un 1 ; deux de suite finissent la page
        int marks = 0;
        while (peek(next, 11) == 0 && have_ > past_) {
            while (peek(next, 1) == 0 && have_ > past_) skip(1);
            if (have_ <= past_) return false;
            skip(1);
            if (p_.k > 0) two = peek(next, 1) == 0, skip(1);
            if (++marks >= 2 && p_.endOfBlock && !enough) {
                while (marks < 6 && peek(next, 12) == 1) { // le reste de la marque de fin de page
                    skip(p_.k > 0 ? 13 : 12);
                    ++marks;
                }
                return false;
            }
        }
    }
    if (enough) return false;
    peek(next, 1);
    if (have_ <= past_) return false;
    cur_.clear();
    if (!(two ? line2(next) : line1(next))) return false;
    // La ligne en bits ; un changement à la même place qu'un autre l'annule
    const size_t bytes = (p_.columns + 7) / 8, start = out.size();
    out.append(bytes, p_.blackIs1 ? '\0' : '\xff');
    for (size_t i = 0; i < cur_.size(); i += 2) {
        const size_t from = cur_[i], to = i + 1 < cur_.size() ? cur_[i + 1] : p_.columns;
        for (size_t x = from; x < to;) {
            if (x % 8 == 0 && to - x >= 8) {
                out[start + x / 8] = p_.blackIs1 ? '\xff' : '\0';
                x += 8;
            } else {
                out[start + x / 8] = static_cast<char>(static_cast<uint8_t>(out[start + x / 8]) ^ 0x80u >> x % 8);
                ++x;
            }
        }
    }
    // Rien que des changements réels, puis de quoi ne jamais dépasser
    ref_.clear();
    for (const uint32_t c : cur_)
        if (!ref_.empty() && ref_.back() == c) ref_.pop_back();
        else ref_.push_back(c);
    while (!ref_.empty() && ref_.back() >= p_.columns) ref_.pop_back();
    ref_.insert(ref_.end(), 3, static_cast<uint32_t>(p_.columns));
    ++done_;
    return true;
}

} // namespace img::ps
