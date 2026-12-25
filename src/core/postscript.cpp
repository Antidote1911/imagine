// L'enveloppe des EPS : en-tête du DOS, commentaires DSC, et la conversion en PDF (porté de craft-libs, crates/eps et
// crates/ps/src/read/mod.rs).
#include "postscript.h"

#include "postscriptpdf.h"
#include "postscriptvm.h"
#include "translate.h"

#include <algorithm>
#include <cmath>
#include <exception>
#include <initializer_list>
#include <new>

namespace img {

namespace {
constexpr std::string_view kDosMagic = "\xC5\xD0\xD3\xC6";
constexpr size_t kMaxHeader = 256u << 10; // commentaires d'en-tête lus
constexpr size_t kMaxTrailer = 64u << 10; // et ceux de la fin, pour « (atend) »

using Box = std::array<double, 4>;

bool startsWithAny(std::string_view line, std::initializer_list<const char*> keys)
{
    return std::ranges::any_of(keys, [&](const char* k) { return line.starts_with(k); });
}

std::vector<std::string_view> words(std::string_view s)
{
    std::vector<std::string_view> out;
    for (size_t i = 0; i < s.size() && out.size() < 6;) {
        if (ps::isWs(static_cast<uint8_t>(s[i]))) { ++i; continue; }
        size_t end = i;
        while (end < s.size() && !ps::isWs(static_cast<uint8_t>(s[end]))) ++end;
        out.push_back(s.substr(i, end - i));
        i = end;
    }
    return out;
}

std::optional<Box> parseBox(std::string_view value)
{
    const auto w = words(value);
    if (w.size() != 4) return std::nullopt;
    Box b{};
    for (size_t i = 0; i < 4; ++i) {
        const auto n = ps::parseNumber(w[i]);
        if (!n || !std::isfinite(n->num())) return std::nullopt;
        b[i] = n->num();
    }
    if (!(b[2] > b[0] && b[3] > b[1]) || !std::isfinite(b[2] - b[0]) || !std::isfinite(b[3] - b[1])) return std::nullopt;
    return b;
}

// Les lignes finissent par un retour, un saut, ou les deux
template <class F>
void eachLine(std::string_view s, F f)
{
    for (size_t at = 0; at <= s.size();) {
        const size_t end = std::min(s.find_first_of("\r\n", at), s.size());
        if (!f(s.substr(at, end - at))) return;
        at = end + 1;
    }
}

struct Comments {
    std::optional<Box> box, precise;
    bool illustrator = false;
};

// Une boîte reportée à la fin du fichier, en sautant les documents inclus
std::optional<Box> trailerBox(std::string_view program, std::string_view key)
{
    const std::string_view tail = program.substr(program.size() - std::min(program.size(), kMaxTrailer));
    std::vector<std::string_view> lines;
    eachLine(tail, [&](std::string_view l) {
        lines.push_back(l);
        return true;
    });
    size_t nested = 0;
    for (size_t i = lines.size(); i-- > 0;) {
        if (startsWithAny(lines[i], {"%%EndDocument", "%%EndData", "%%EndBinary", "%%EndResource"})) ++nested;
        else if (startsWithAny(lines[i], {"%%BeginDocument", "%%BeginData", "%%BeginBinary", "%%BeginResource"})) {
            if (!nested) return std::nullopt;
            --nested;
        } else if (!nested && lines[i].starts_with(key))
            if (const auto b = parseBox(lines[i].substr(key.size()))) return b;
    }
    return std::nullopt;
}

Comments readComments(std::string_view program)
{
    constexpr std::string_view kBox = "%%BoundingBox:", kPrecise = "%%HiResBoundingBox:";
    Comments c;
    bool boxAtEnd = false, preciseAtEnd = false;
    // La première des mentions répétées compte
    const auto take = [](std::string_view v, std::optional<Box>& to, bool& atEnd) {
        const auto w = words(v);
        atEnd = atEnd || (!w.empty() && w[0].starts_with("(atend)"));
        if (!to) to = parseBox(v);
    };
    eachLine(program.substr(0, kMaxHeader), [&](std::string_view line) {
        if ((!line.starts_with('%') && !words(line).empty()) ||
            startsWithAny(line, {"%%EndComments", "%%BeginDocument", "%%BeginProlog", "%%BeginSetup", "%%BeginData", "%%BeginBinary", "%%BeginResource", "%%Page:"}))
            return false;
        if (line.starts_with("%AI") || line.starts_with("%%AI") || (line.starts_with("%%Creator:") && line.find("Illustrator") != std::string_view::npos))
            c.illustrator = true;
        if (line.starts_with(kPrecise)) take(line.substr(kPrecise.size()), c.precise, preciseAtEnd);
        else if (line.starts_with(kBox)) take(line.substr(kBox.size()), c.box, boxAtEnd);
        return true;
    });
    if (preciseAtEnd && !c.precise) c.precise = trailerBox(program, kPrecise);
    if (boxAtEnd && !c.box) c.box = trailerBox(program, kBox);
    return c;
}

std::string_view viewOf(const uint8_t* data, size_t size) { return {reinterpret_cast<const char*>(data), size}; }
} // namespace

bool isPostScript(const uint8_t* data, size_t size)
{
    const auto v = viewOf(data, size);
    return v.starts_with("%!") || v.starts_with(kDosMagic);
}

bool isEps(const uint8_t* data, size_t size)
{
    const auto v = viewOf(data, size);
    if (v.starts_with(kDosMagic)) return true;
    if (!v.starts_with("%!")) return false;
    const auto first = v.substr(0, std::min<size_t>(v.find_first_of("\r\n"), 1000));
    return (first.starts_with("%!PS-Adobe") && first.find("EPSF") != std::string_view::npos) || readComments(v).illustrator;
}

std::string_view postScriptSection(std::string_view file)
{
    if (!file.starts_with(kDosMagic)) return file;
    const auto word = [&](size_t at) {
        uint32_t v = 0;
        for (size_t i = 4; i-- > 0;) v = v << 8 | static_cast<uint8_t>(file[at + i]);
        return size_t{v};
    };
    if (file.size() < 12) return {};
    const size_t start = word(4), len = word(8);
    return start > file.size() || len > file.size() - start ? std::string_view() : file.substr(start, len);
}

std::optional<std::array<double, 4>> epsBoundingBox(std::string_view program)
{
    const Comments c = readComments(program);
    return c.precise ? c.precise : c.box;
}

PsConverted epsToPdf(const uint8_t* data, size_t size, const PsLimits& limits, const PsProgress& progress, const ReplacementFont& fonts)
{
    PsConverted out;
    const std::string_view program = postScriptSection(viewOf(data, size));
    if (!program.starts_with("%!")) {
        out.error = program.empty() ? translate("core", "L'en-tête de l'EPS est abîmé.") : translate("core", "Ce fichier ne contient pas de programme PostScript.");
        return out;
    }
    const auto box = epsBoundingBox(program);
    if (!box) {
        out.error = translate("core", "Le fichier PostScript n'indique pas sa boîte englobante (%%BoundingBox).");
        return out;
    }
    out.box = *box;
    try {
        ps::Interp ip(std::string(program), {out.box[0], out.box[1]}, limits, progress);
        ip.out->setPage({out.box[2] - out.box[0], out.box[3] - out.box[1]}, limits.steps);
        ip.replacement = fonts;
        std::string error = ip.run();
        out.steps = ip.steps;
        out.memory = ip.memory;
        out.cancelled = ip.cancelled;
        if (out.cancelled) {
            out.error = std::move(error);
            return out;
        }
        out.warnings = std::move(ip.warnings);
        if (!error.empty()) {
            // Ce qui a été peint avant l'erreur est gardé : le reste de la page est perdu, comme sur une imprimante
            if (!ip.out->painted()) {
                out.error = std::move(error);
                return out;
            }
            out.warnings.push_back(std::move(error));
        }
        out.pdf = ip.out->finish(out.box[2] - out.box[0], out.box[3] - out.box[1]);
    } catch (const ps::Error& e) { // des limites trop basses pour seulement commencer
        out.error = e.message.empty() ? e.name : e.message;
    } catch (const std::bad_alloc&) {
        out.error = translate("core", "Le programme PostScript demande trop de mémoire.");
    } catch (const std::exception& e) { // la lecture tourne dans un autre fil : rien ne doit en sortir
        out.error = e.what();
    }
    return out;
}

} // namespace img
