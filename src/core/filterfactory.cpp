#include "filterfactory.h"
#include "parallel.h"
#include "translate.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstring>
#include <string_view>

namespace img::ff {

namespace {

#include "filterfactory_tables.inc"

// ---------------------------------------------------------------- textes de la ressource PARM

void putUtf8(std::string& out, char32_t cp)
{
    if (cp < 0x80) {
        out += static_cast<char>(cp);
    } else if (cp < 0x800) {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

// Windows-1252 de 0x80 à 0x9F (le reste est Latin-1)
constexpr char16_t kCp1252[32] = {0x20AC, 0xFFFD, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160,
                                  0x2039, 0x0152, 0xFFFD, 0x017D, 0xFFFD, 0xFFFD, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022,
                                  0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0xFFFD, 0x017E, 0x0178};
// Mac OS Roman de 0x80 à 0xFF
constexpr char16_t kMacRoman[128] = {
    0x00C4, 0x00C5, 0x00C7, 0x00C9, 0x00D1, 0x00D6, 0x00DC, 0x00E1, 0x00E0, 0x00E2, 0x00E4, 0x00E3, 0x00E5, 0x00E7, 0x00E9, 0x00E8,
    0x00EA, 0x00EB, 0x00ED, 0x00EC, 0x00EE, 0x00EF, 0x00F1, 0x00F3, 0x00F2, 0x00F4, 0x00F6, 0x00F5, 0x00FA, 0x00F9, 0x00FB, 0x00FC,
    0x2020, 0x00B0, 0x00A2, 0x00A3, 0x00A7, 0x2022, 0x00B6, 0x00DF, 0x00AE, 0x00A9, 0x2122, 0x00B4, 0x00A8, 0x2260, 0x00C6, 0x00D8,
    0x221E, 0x00B1, 0x2264, 0x2265, 0x00A5, 0x00B5, 0x2202, 0x2211, 0x220F, 0x03C0, 0x222B, 0x00AA, 0x00BA, 0x03A9, 0x00E6, 0x00F8,
    0x00BF, 0x00A1, 0x00AC, 0x221A, 0x0192, 0x2248, 0x2206, 0x00AB, 0x00BB, 0x2026, 0x00A0, 0x00C0, 0x00C3, 0x00D5, 0x0152, 0x0153,
    0x2013, 0x2014, 0x201C, 0x201D, 0x2018, 0x2019, 0x00F7, 0x25CA, 0x00FF, 0x0178, 0x2044, 0x20AC, 0x2039, 0x203A, 0xFB01, 0xFB02,
    0x2021, 0x00B7, 0x201A, 0x201E, 0x2030, 0x00C2, 0x00CA, 0x00C1, 0x00CB, 0x00C8, 0x00CD, 0x00CE, 0x00CF, 0x00CC, 0x00D3, 0x00D4,
    0xF8FF, 0x00D2, 0x00DA, 0x00DB, 0x00D9, 0x0131, 0x02C6, 0x02DC, 0x00AF, 0x02D8, 0x02D9, 0x02DA, 0x00B8, 0x02DD, 0x02DB, 0x02C7};

// Texte d'un champ de taille fixe : chaîne C (Windows, Windows-1252) ou chaîne Pascal (Mac OS, Mac OS Roman).
// Fins de ligne CR, LF ou CR LF : un saut de ligne ; autres caractères de contrôle retirés.
std::string fieldText(const uint8_t* p, size_t size, bool mac)
{
    size_t from = 0, to = 0;
    if (mac) {
        from = 1;
        to = std::min<size_t>(1 + p[0], size);
    } else {
        while (to < size && p[to]) ++to;
    }
    std::string out;
    for (size_t i = from; i < to; ++i) {
        const uint8_t c = p[i];
        if (c == '\r' || c == '\n') {
            if (c == '\n' && i > from && p[i - 1] == '\r') continue;
            out += '\n';
        } else if (c < 0x20 || c == 0x7F) {
            continue;
        } else if (c < 0x80) {
            out += static_cast<char>(c);
        } else {
            putUtf8(out, mac ? kMacRoman[c - 0x80] : c < 0xA0 ? kCp1252[c - 0x80] : c);
        }
    }
    while (!out.empty() && (out.back() == ' ' || out.back() == '\n')) out.pop_back();
    return out;
}

// Formule : chaîne C de 1024 octets au plus ; faux si elle n'est pas terminée (ce n'est pas une ressource PARM)
bool formulaText(const uint8_t* p, std::string& out)
{
    const void* end = std::memchr(p, 0, kMaxFormula + 1);
    if (!end) return false;
    out.assign(reinterpret_cast<const char*>(p), static_cast<size_t>(static_cast<const uint8_t*>(end) - p));
    return true;
}

constexpr uint32_t kParmSize = 0x2068;         // Photoshop (Filter Factory, FilterFoundry depuis 1.7)
constexpr uint32_t kParmSizePremiere = 0x206C; // Premiere (Filter Factory, Transition Factory)
constexpr uint32_t kParmSigMac = 0x1C68;       // Filter Factory pour Mac OS, FilterFoundry avant 1.7

uint32_t read32(const uint8_t* p, bool big)
{
    return big ? (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3]
               : (uint32_t(p[3]) << 24) | (uint32_t(p[2]) << 16) | (uint32_t(p[1]) << 8) | p[0];
}

// Une ressource PARM à cet endroit : signature (taille de la structure) et « standalone » à 1
std::optional<Parm> parseParm(const uint8_t* p, size_t avail, bool big)
{
    const uint32_t sig = read32(p, big);
    if (read32(p + 4, big) != 1 || (sig != kParmSize && sig != kParmSizePremiere && sig != kParmSigMac)) return std::nullopt;
    const bool premiere = sig == kParmSizePremiere;
    if (avail < (premiere ? kParmSizePremiere : kParmSize)) return std::nullopt;
    const bool mac = big; // les ressources de Mac OS sont gros-boutistes, avec des chaînes Pascal
    Parm parm;
    const size_t base = premiere ? 12 : 8; // Premiere : « singleExpression » avant les valeurs
    for (int i = 0; i < 8; ++i) parm.val[i] = static_cast<int>(std::min<uint32_t>(255, read32(p + base + 4 * i, big)));
    parm.popDialog = read32(p + base + 32, big) != 0;
    for (int i = 0; i < 4; ++i) parm.mapUsed[i] = read32(p + base + 48 + 4 * i, big) != 0;
    for (int i = 0; i < 8; ++i) parm.ctlUsed[i] = read32(p + base + 64 + 4 * i, big) != 0;
    size_t at = base + 96;
    std::array<std::string, 4> formula;
    if (premiere) {
        // Titre, auteur, nom du module, copyright ; formules dans l'ordre B, V, R, A (ou une seule, la quatrième)
        parm.title = fieldText(p + at, 256, mac);
        parm.author = fieldText(p + at + 256, 256, mac);
        parm.copyright = fieldText(p + at + 768, 256, mac);
        parm.category = "Filter Factory"; // Premiere n'a pas de catégorie
        at += 1024;
    } else {
        parm.category = fieldText(p + at, 252, mac);
        at += 252 + 4; // iProtected : sans effet ici
        parm.title = fieldText(p + at, 256, mac);
        parm.copyright = fieldText(p + at + 256, 256, mac);
        parm.author = fieldText(p + at + 512, 256, mac);
        at += 768;
    }
    for (int i = 0; i < 4; ++i, at += 256) parm.mapLabel[i] = fieldText(p + at, 256, mac);
    for (int i = 0; i < 8; ++i, at += 256) parm.ctlLabel[i] = fieldText(p + at, 256, mac);
    for (int i = 0; i < 4; ++i, at += 1024)
        if (!formulaText(p + at, formula[i])) return std::nullopt;
    if (premiere) {
        if (read32(p + 8, big) != 0) parm.formula = {formula[3], formula[3], formula[3], formula[3]};
        else parm.formula = {formula[2], formula[1], formula[0], formula[3]};
    } else {
        parm.formula = formula;
    }
    return parm;
}

// ---------------------------------------------------------------- langage

enum class Op : uint8_t {
    Num, Var, Neg, Not, BitNot,
    Add, Sub, Mul, Div, Mod, Shl, Shr, Lt, Le, Gt, Ge, Eq, Ne, And, Xor, Or, LAnd, LOr,
    Cond, Comma, Fn
};

enum class Fn : uint8_t { Src, Rad, Ctl, Val, Map, Min, Max, Abs, Add, Sub, Dif, Rnd, Mix, Scl, Sqr, Sin, Cos, Tan, R2x, R2y, C2d, C2m, Get, Put, Cnv, Rst, Pow };

struct FnInfo {
    const char* name;
    Fn fn;
    int args;
};
// Fonctions de Filter Factory, puis celles ajoutées par FilterFoundry (synonymes de Premiere, sqrt, pow)
constexpr FnInfo kFunctions[] = {
    {"src", Fn::Src, 3},  {"rad", Fn::Rad, 3},  {"ctl", Fn::Ctl, 1},  {"val", Fn::Val, 3},  {"map", Fn::Map, 2},  {"min", Fn::Min, 2},
    {"max", Fn::Max, 2},  {"abs", Fn::Abs, 1},  {"add", Fn::Add, 3},  {"sub", Fn::Sub, 3},  {"dif", Fn::Dif, 2},  {"rnd", Fn::Rnd, 2},
    {"mix", Fn::Mix, 4},  {"scl", Fn::Scl, 5},  {"sqr", Fn::Sqr, 1},  {"sin", Fn::Sin, 1},  {"cos", Fn::Cos, 1},  {"tan", Fn::Tan, 1},
    {"r2x", Fn::R2x, 2},  {"r2y", Fn::R2y, 2},  {"c2d", Fn::C2d, 2},  {"c2m", Fn::C2m, 2},  {"get", Fn::Get, 1},  {"put", Fn::Put, 2},
    {"cnv", Fn::Cnv, 10}, {"rst", Fn::Rst, 1},  {"pow", Fn::Pow, 2},  {"sqrt", Fn::Sqr, 1}, {"cnv0", Fn::Cnv, 10}, {"src0", Fn::Src, 3},
    {"rad0", Fn::Rad, 3}, {"cnv1", Fn::Cnv, 10}, {"src1", Fn::Src, 3}, {"rad1", Fn::Rad, 3}};

// Variables de plusieurs lettres de FilterFoundry : un synonyme d'une variable d'une lettre, ou une constante
struct NamedVar {
    const char* name;
    char alias; // 0 : constante
    int32_t value;
};
constexpr NamedVar kNamedVars[] = {
    // umin, umax, vmin, vmax, dmin, dmax : les valeurs de Filter Factory (images de référence de FilterFoundry,
    // d_minmax et iuv_minmax), pas celles de FilterFoundry
    {"rmax", 'R', 0}, {"gmax", 'G', 0}, {"bmax", 'B', 0}, {"amax", 'A', 0}, {"cmax", 'C', 0}, {"imax", 0, 255}, {"umax", 0, 255},
    {"vmax", 0, 255}, {"dmax", 0, 1024}, {"mmax", 'M', 0}, {"pmax", 'Z', 0}, {"xmax", 'X', 0}, {"ymax", 'Y', 0}, {"zmax", 'Z', 0},
    {"rmin", 0, 0},   {"gmin", 0, 0},   {"bmin", 0, 0},   {"amin", 0, 0},   {"cmin", 0, 0},   {"imin", 0, 0},   {"umin", 0, 0},
    {"vmin", 0, 0},   {"dmin", 0, 0},   {"mmin", 0, 0},   {"pmin", 0, 0},   {"xmin", 0, 0},   {"ymin", 0, 0},   {"zmin", 0, 0},
    {"r0", 'r', 0},   {"g0", 'g', 0},   {"b0", 'b', 0},   {"a0", 'a', 0},   {"c0", 'c', 0},   {"i0", 'i', 0},   {"u0", 'u', 0},
    {"v0", 'v', 0},   {"d0", 'd', 0},   {"m0", 'm', 0},   {"r1", 'r', 0},   {"g1", 'g', 0},   {"b1", 'b', 0},   {"a1", 'a', 0},
    {"c1", 'c', 0},   {"i1", 'i', 0},   {"u1", 'u', 0},   {"v1", 'v', 0},   {"d1", 'd', 0},   {"m1", 'm', 0},   {"tmin", 0, 0},
    {"tmax", 0, 1},   {"total", 0, 1}};

constexpr std::string_view kSpecialVars = "rgbaciuvxyzpdmXYZDMRGBACIUV";

struct Node {
    Op op = Op::Num;
    Fn fn = Fn::Src;
    uint8_t count = 0; // enfants
    int32_t value = 0; // Num : la valeur ; Var : la lettre
    int32_t first = 0; // premier enfant dans Code::kids
};

} // namespace

struct Program::Code {
    std::vector<Node> nodes;
    std::vector<int32_t> kids;
    std::array<int32_t, 4> root{};
    bool uses[128] = {}; // variables d'une lettre lues
};

namespace {

struct Token {
    enum Kind { End, Num, Var, Func, NamedVar, Op, LParen, RParen, Comma, Colon, Question } kind = End;
    int32_t value = 0;
    const FnInfo* func = nullptr;
    const struct NamedVar* named = nullptr;
    std::string_view op;
    size_t pos = 0;
};

class Parser {
public:
    Parser(std::string_view text, Program::Code& code) : s_(text), code_(code) {}

    // Rend l'indice du nœud racine, ou -1 et le message dans error_
    int32_t parse()
    {
        advance();
        if (failed()) return -1;
        if (tok_.kind == Token::End) return error(img::translate("core", "formule vide"));
        const int32_t root = comma(false);
        if (failed()) return -1;
        if (tok_.kind != Token::End) return error(img::translate("core", "texte inattendu"));
        return root;
    }
    bool failed() const { return !error_.empty(); }
    const std::string& message() const { return error_; }
    size_t position() const { return errorPos_; }
    bool ctl[8] = {}, map[4] = {}, stateful = false;

private:
    std::string_view s_;
    Program::Code& code_;
    size_t p_ = 0;
    Token tok_;
    std::string error_;
    size_t errorPos_ = 0;
    int depth_ = 0;

    int32_t error(std::string msg)
    {
        if (error_.empty()) {
            error_ = std::move(msg);
            errorPos_ = tok_.pos;
        }
        return -1;
    }

    // ------------------------------------------------ lexique (celui de FilterFoundry)
    void advance()
    {
        if (failed()) return;
        for (;;) {
            while (p_ < s_.size() && (s_[p_] == ' ' || s_[p_] == '\t' || s_[p_] == '\n' || s_[p_] == '\r')) ++p_;
            if (p_ + 1 < s_.size() && s_[p_] == '/' && s_[p_ + 1] == '/') {
                while (p_ < s_.size() && s_[p_] != '\n' && s_[p_] != '\r') ++p_;
                continue;
            }
            break;
        }
        tok_ = Token{};
        tok_.pos = p_;
        if (p_ >= s_.size()) return;
        const char c = s_[p_];
        const auto isDigit = [](char ch) { return ch >= '0' && ch <= '9'; };
        const auto isAlpha = [](char ch) { return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z'); };
        const auto isHex = [&](char ch) { return isDigit(ch) || (ch >= 'a' && ch <= 'f') || (ch >= 'A' && ch <= 'F'); };
        if (c == '0' && p_ + 2 < s_.size() && (s_[p_ + 1] == 'x' || s_[p_ + 1] == 'X') && isHex(s_[p_ + 2])) {
            uint32_t v = 0;
            for (p_ += 2; p_ < s_.size() && isHex(s_[p_]); ++p_) {
                const char h = s_[p_];
                v = v * 16 + static_cast<uint32_t>(isDigit(h) ? h - '0' : (h | 0x20) - 'a' + 10);
            }
            tok_.kind = Token::Num;
            tok_.value = static_cast<int32_t>(v);
            return;
        }
        if (isDigit(c)) {
            uint32_t v = 0; // modulo 2³² au-delà
            for (; p_ < s_.size() && isDigit(s_[p_]); ++p_) v = v * 10 + static_cast<uint32_t>(s_[p_] - '0');
            tok_.kind = Token::Num;
            tok_.value = static_cast<int32_t>(v);
            return;
        }
        if (isAlpha(c)) {
            size_t e = p_ + 1;
            while (e < s_.size() && (isAlpha(s_[e]) || isDigit(s_[e]))) ++e;
            const std::string_view word = s_.substr(p_, e - p_);
            if (word.size() == 1) {
                ++p_;
                if (c == 't') { // le temps de Premiere : toujours 0
                    tok_.kind = Token::Num;
                    return;
                }
                if (kSpecialVars.find(c) == std::string_view::npos) {
                    error(img::arg(img::translate("core", "variable « %1 » inconnue"), std::string(1, c)));
                    return;
                }
                tok_.kind = Token::Var;
                tok_.value = c;
                return;
            }
            p_ = e;
            for (const FnInfo& f : kFunctions)
                if (word == f.name) {
                    tok_.kind = Token::Func;
                    tok_.func = &f;
                    return;
                }
            for (const struct NamedVar& v : kNamedVars)
                if (word == v.name) {
                    tok_.kind = Token::NamedVar;
                    tok_.named = &v;
                    return;
                }
            error(img::arg(img::translate("core", "nom « %1 » inconnu"), std::string(word)));
            return;
        }
        static constexpr std::string_view kTwo[] = {"<<", ">>", "<=", ">=", "==", "!=", "&&", "||"};
        for (std::string_view two : kTwo)
            if (s_.substr(p_, 2) == two) {
                tok_.kind = Token::Op;
                tok_.op = two;
                p_ += 2;
                return;
            }
        ++p_;
        switch (c) {
        case '(': tok_.kind = Token::LParen; return;
        case ')': tok_.kind = Token::RParen; return;
        case ',': tok_.kind = Token::Comma; return;
        case ':': tok_.kind = Token::Colon; return;
        case '?': tok_.kind = Token::Question; return;
        default: break;
        }
        if (std::string_view("!~+-*/%<>&^|").find(c) != std::string_view::npos) {
            tok_.kind = Token::Op;
            tok_.op = s_.substr(p_ - 1, 1);
            return;
        }
        error(img::arg(img::translate("core", "caractère « %1 » interdit"), std::string(1, c)));
    }

    // ------------------------------------------------ arbre
    int32_t node(Op op, std::initializer_list<int32_t> kids, int32_t value = 0, Fn fn = Fn::Src)
    {
        Node n;
        n.op = op;
        n.fn = fn;
        n.value = value;
        n.count = static_cast<uint8_t>(kids.size());
        n.first = static_cast<int32_t>(code_.kids.size());
        for (int32_t k : kids) code_.kids.push_back(k);
        code_.nodes.push_back(n);
        return static_cast<int32_t>(code_.nodes.size() - 1);
    }

    bool isOp(std::string_view op) const { return tok_.kind == Token::Op && tok_.op == op; }

    // Priorités de FilterFoundry (parser.y), de la plus faible à la plus forte : « , » ; « ? : » (à droite) ;
    // « && || » ; « & ^ | » ; « == != » ; « < <= > >= » ; « << >> » ; « + - » ; « * / % » ; opérateurs unaires.
    // Dans les arguments d'une fonction, la virgule sépare les arguments ; entre parenthèses, c'est l'opérateur.
    int32_t comma(bool args)
    {
        int32_t lhs = ternary(args);
        while (!failed() && !args && tok_.kind == Token::Comma) {
            advance();
            const int32_t rhs = ternary(args);
            if (failed()) return -1;
            lhs = node(Op::Comma, {lhs, rhs});
        }
        return failed() ? -1 : lhs;
    }

    int32_t ternary(bool args)
    {
        const int32_t cond = binary(0);
        if (failed() || tok_.kind != Token::Question) return failed() ? -1 : cond;
        advance();
        const int32_t yes = comma(args);
        if (failed()) return -1;
        if (tok_.kind != Token::Colon) return error(img::translate("core", "« : » attendu"));
        advance();
        const int32_t no = ternary(args);
        if (failed()) return -1;
        return node(Op::Cond, {cond, yes, no});
    }

    int32_t binary(int level)
    {
        struct Level {
            std::string_view ops[4];
            Op codes[4];
        };
        static const Level kLevels[] = {
            {{"&&", "||"}, {Op::LAnd, Op::LOr}},
            {{"&", "^", "|"}, {Op::And, Op::Xor, Op::Or}},
            {{"==", "!="}, {Op::Eq, Op::Ne}},
            {{"<", "<=", ">", ">="}, {Op::Lt, Op::Le, Op::Gt, Op::Ge}},
            {{"<<", ">>"}, {Op::Shl, Op::Shr}},
            {{"+", "-"}, {Op::Add, Op::Sub}},
            {{"*", "/", "%"}, {Op::Mul, Op::Div, Op::Mod}},
        };
        if (level == static_cast<int>(std::size(kLevels))) return unary();
        int32_t lhs = binary(level + 1);
        for (;;) {
            if (failed()) return -1;
            const Level& l = kLevels[level];
            int found = -1;
            for (int i = 0; i < 4 && !l.ops[i].empty(); ++i)
                if (isOp(l.ops[i])) found = i;
            if (found < 0) return lhs;
            advance();
            const int32_t rhs = binary(level + 1);
            if (failed()) return -1;
            lhs = node(l.codes[found], {lhs, rhs});
        }
    }

    int32_t unary()
    {
        if (tok_.kind == Token::Op && (tok_.op == "-" || tok_.op == "+" || tok_.op == "!" || tok_.op == "~")) {
            const char op = tok_.op[0];
            if (++depth_ > 1000) return error(img::translate("core", "formule trop imbriquée"));
            advance();
            const int32_t operand = unary();
            --depth_;
            if (failed()) return -1;
            if (op == '+') return operand;
            return node(op == '-' ? Op::Neg : op == '!' ? Op::Not : Op::BitNot, {operand});
        }
        return primary();
    }

    int32_t primary()
    {
        switch (tok_.kind) {
        case Token::Num: {
            const int32_t v = tok_.value;
            advance();
            return node(Op::Num, {}, v);
        }
        case Token::Var: {
            const int32_t v = tok_.value;
            code_.uses[v] = true;
            advance();
            return node(Op::Var, {}, v);
        }
        case Token::NamedVar: {
            const struct NamedVar* v = tok_.named;
            advance();
            if (!v->alias) return node(Op::Num, {}, v->value);
            code_.uses[static_cast<int>(v->alias)] = true;
            return node(Op::Var, {}, v->alias);
        }
        case Token::LParen: {
            if (++depth_ > 100) return error(img::translate("core", "trop de parenthèses ou d'appels imbriqués"));
            advance();
            const int32_t inside = comma(false);
            --depth_;
            if (failed()) return -1;
            if (tok_.kind != Token::RParen) return error(img::translate("core", "« ) » attendue"));
            advance();
            return inside;
        }
        case Token::Func: {
            const FnInfo* f = tok_.func;
            advance();
            if (failed()) return -1;
            if (tok_.kind != Token::LParen) return error(img::arg(img::translate("core", "« ( » attendue après « %1 »"), f->name));
            if (++depth_ > 100) return error(img::translate("core", "trop de parenthèses ou d'appels imbriqués"));
            advance();
            std::vector<int32_t> args;
            for (int i = 0; i < f->args; ++i) {
                if (i > 0) {
                    if (failed()) return -1;
                    if (tok_.kind != Token::Comma)
                        return error(img::arg(img::arg(img::translate("core", "« %1 » demande %2 arguments"), f->name), std::to_string(f->args)));
                    advance();
                }
                args.push_back(comma(true));
                if (failed()) return -1;
            }
            --depth_;
            if (tok_.kind != Token::RParen)
                return error(img::arg(img::arg(img::translate("core", "« %1 » demande %2 arguments"), f->name), std::to_string(f->args)));
            advance();
            // Curseurs lus : un numéro constant désigne le sien, un numéro calculé peut les lire tous
            const Node& first = code_.nodes[static_cast<size_t>(args[0])];
            const bool constant = first.op == Op::Num;
            if (f->fn == Fn::Ctl || f->fn == Fn::Val) {
                if (!constant) std::fill(std::begin(ctl), std::end(ctl), true);
                else if (first.value >= 0 && first.value < 8) ctl[first.value] = true;
            } else if (f->fn == Fn::Map) {
                if (!constant) std::fill(std::begin(map), std::end(map), true);
                else if (first.value >= 0 && first.value < 4) map[first.value] = true;
            } else if (f->fn == Fn::Rnd || f->fn == Fn::Rst || f->fn == Fn::Put) {
                stateful = true;
            }
            Node n;
            n.op = Op::Fn;
            n.fn = f->fn;
            n.count = static_cast<uint8_t>(args.size());
            n.first = static_cast<int32_t>(code_.kids.size());
            for (int32_t k : args) code_.kids.push_back(k);
            code_.nodes.push_back(n);
            return static_cast<int32_t>(code_.nodes.size() - 1);
        }
        case Token::End: return error(img::translate("core", "la formule s'arrête trop tôt"));
        default: return error(img::translate("core", "texte inattendu"));
        }
    }
};

// ---------------------------------------------------------------- calcul (règles de Filter Factory 3.0.4)

inline int32_t wrap(int64_t v) { return static_cast<int32_t>(static_cast<uint32_t>(static_cast<uint64_t>(v))); }
inline int32_t add32(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) + static_cast<uint32_t>(b)); }
inline int32_t sub32(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) - static_cast<uint32_t>(b)); }
inline int32_t mul32(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(b)); }
inline int32_t div32(int32_t a, int32_t b) { return b == 0 ? 0 : (a == INT32_MIN && b == -1) ? INT32_MIN : a / b; }
inline int32_t mod32(int32_t a, int32_t b) { return b == 0 || b == -1 ? 0 : a % b; }
inline int32_t abs32(int32_t a) { return a < 0 ? sub32(0, a) : a; }
inline int32_t shl32(int32_t a, int32_t n) { return static_cast<int32_t>(static_cast<uint32_t>(a) << (n & 31)); }

int32_t cosFF(int32_t x)
{
    const int32_t res = kCos[(x < 0 ? static_cast<uint32_t>(0) - static_cast<uint32_t>(x) : static_cast<uint32_t>(x)) & 1023];
    return res >= 0 ? res / 32 : res / 32 - 1;
}

int32_t tanFF(int32_t x)
{
    const auto absMask = [](int32_t v) { return (v < 0 ? static_cast<uint32_t>(0) - static_cast<uint32_t>(v) : static_cast<uint32_t>(v)) & 1023; };
    const int32_t c = kCos[absMask(x)];
    const int32_t s = kCos[absMask(sub32(x, 256))];
    if (c == 0) return 0;
    return (s << 10) / c;
}

int32_t sqrFF(int32_t x)
{
    int32_t b = x;
    if (b > 1) {
        const int32_t c = b;
        b >>= 1;
        int32_t a = 2;
        while (b > a) {
            a = c / b;
            b = (b + a) >> 1;
        }
    }
    return b;
}

int32_t r2xFF(int32_t d, int32_t m) { return wrap((static_cast<int64_t>(m) * kCos[d & 1023] + 8191) >> 14); }

// Angle de (x, y) : -512 à 512, sens de Filter Factory
int32_t c2dFF(int32_t x, int32_t y)
{
    int32_t a = y, b = x, flags = 0;
    if (a < 0) a = sub32(0, a), flags |= 4;
    if (b < 0) b = sub32(0, b), flags |= 3;
    if (a > b) {
        flags ^= 1;
        std::swap(a, b);
    }
    if (a > 0) {
        a = shl32(a, 10) / b;
        if (a != 0) a = (static_cast<int32_t>(kC2d[a - 1]) << 9) / 205888; // 205888 / 65536 : π
    }
    if (flags & 1) a = 256 - a;
    if (flags & 2) a += 256;
    if (flags & 4) a = -a;
    return a;
}

// Distance √(x² + y²) de Filter Factory, pour x, y positifs
int32_t c2mFF(int32_t x, int32_t y)
{
    int32_t a = x, b = y, k;
    if (a == b) {
        k = 27146; // (√2 − 1) × 65536
    } else {
        if (a > b) std::swap(a, b);
        k = kC2m[shl32(a, 10) / b];
    }
    return wrap((static_cast<int64_t>(k) * b >> 16) + b);
}

struct Rng { // rnd et rst de Filter Factory (Knuth, sous-soustractif)
    uint16_t index1 = 0, index2 = 0;
    uint32_t table[56] = {};
    uint32_t seed = 0, seedSave = 1;

    void fill(uint32_t s)
    {
        uint32_t mj = 161803398u - (s & 0x7fff), mk = 1;
        table[55] = mj;
        int ii = 0;
        for (int i = 1; i <= 54; ++i) {
            if ((ii += 21) >= 55) ii -= 55;
            table[ii] = mk;
            mk = mj - mk;
            mj = table[ii];
        }
        for (int k = 1; k <= 4; ++k) {
            ii = 30;
            for (int i = 1; i <= 55; ++i) {
                if ((ii += 1) >= 55) ii -= 55;
                table[i] -= table[1 + ii];
            }
        }
        seedSave = s;
    }

    int32_t next(int32_t a, int32_t b)
    {
        if (seed != seedSave) {
            fill(seed);
            index1 = 0;
            index2 = 31;
        }
        if (++index1 == 56) index1 = 1;
        if (++index2 == 56) index2 = 1;
        const uint32_t mj = table[index1] - table[index2];
        table[index1] = mj;
        const int32_t range = sub32(b, a);
        if (range < 0) return 0;
        const uint32_t ua = static_cast<uint32_t>(a);
        switch (range) {
        case 255: case 127: case 63: case 31: case 15: case 7: case 3: case 1: return static_cast<int32_t>(ua + (mj & static_cast<uint32_t>(range)));
        case 0: return a;
        default: return static_cast<int32_t>(ua + mj % (static_cast<uint32_t>(range) + 1));
        }
    }
};

constexpr int kCells = 256;

struct Context {
    const Program::Code* code = nullptr;
    const uint8_t* in = nullptr;
    int w = 0, h = 0, planes = 4;
    std::array<int, 8> ctl{};
    int32_t var[128] = {};
    int32_t cell[kCells] = {};
    Rng rng;

    int32_t pixel(int32_t x, int32_t y, int32_t z) const
    {
        if (z < 0 || z >= planes) return 0;
        x = std::clamp(x, 0, w - 1);
        y = std::clamp(y, 0, h - 1);
        return in[(static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)) * 4 + static_cast<size_t>(z)];
    }

    int32_t eval(int32_t n)
    {
        const Node& node = code->nodes[static_cast<size_t>(n)];
        const int32_t* k = code->kids.data() + node.first;
        switch (node.op) {
        case Op::Num: return node.value;
        case Op::Var: return var[node.value];
        case Op::Neg: return sub32(0, eval(k[0]));
        case Op::Not: return !eval(k[0]);
        case Op::BitNot: return ~eval(k[0]);
        case Op::Add: { const int32_t a = eval(k[0]); return add32(a, eval(k[1])); }
        case Op::Sub: { const int32_t a = eval(k[0]); return sub32(a, eval(k[1])); }
        case Op::Mul: { const int32_t a = eval(k[0]); return mul32(a, eval(k[1])); }
        case Op::Div: { const int32_t b = eval(k[1]); return b ? div32(eval(k[0]), b) : 0; } // diviseur d'abord, comme FilterFoundry
        case Op::Mod: { const int32_t b = eval(k[1]); return b ? mod32(eval(k[0]), b) : 0; }
        case Op::Shl: { const int32_t a = eval(k[0]); return shl32(a, eval(k[1])); }
        case Op::Shr: { const int32_t a = eval(k[0]); return a >> (eval(k[1]) & 31); }
        case Op::Lt: { const int32_t a = eval(k[0]); return a < eval(k[1]); }
        case Op::Le: { const int32_t a = eval(k[0]); return a <= eval(k[1]); }
        case Op::Gt: { const int32_t a = eval(k[0]); return a > eval(k[1]); }
        case Op::Ge: { const int32_t a = eval(k[0]); return a >= eval(k[1]); }
        case Op::Eq: { const int32_t a = eval(k[0]); return a == eval(k[1]); }
        case Op::Ne: { const int32_t a = eval(k[0]); return a != eval(k[1]); }
        case Op::And: { const int32_t a = eval(k[0]); return a & eval(k[1]); }
        case Op::Xor: { const int32_t a = eval(k[0]); return a ^ eval(k[1]); }
        case Op::Or: { const int32_t a = eval(k[0]); return a | eval(k[1]); }
        // Filter Factory évalue toujours tous les opérandes (images de référence de FilterFoundry, conditional_eval) :
        // un put() dans la branche écartée agit quand même
        case Op::LAnd: { const int32_t a = eval(k[0]); const int32_t b = eval(k[1]); return a && b; }
        case Op::LOr: { const int32_t a = eval(k[0]); const int32_t b = eval(k[1]); return a || b; }
        case Op::Cond: { const int32_t c = eval(k[0]); const int32_t a = eval(k[1]); const int32_t b = eval(k[2]); return c ? a : b; }
        case Op::Comma: eval(k[0]); return eval(k[1]);
        case Op::Fn: return call(node.fn, k, node.count);
        }
        return 0;
    }

    int32_t call(Fn fn, const int32_t* k, int count)
    {
        int32_t a[10];
        for (int i = 0; i < count; ++i) a[i] = eval(k[i]); // de gauche à droite
        const int32_t X = var['X'], Y = var['Y'];
        switch (fn) {
        case Fn::Src: return pixel(a[0], a[1], a[2]);
        case Fn::Rad: {
            int32_t x = add32(X >> 1, r2xFF(a[0], a[1]));
            x = x < 0 ? 0 : x >= X ? X - 1 : x;
            int32_t y = add32(Y >> 1, r2xFF(sub32(a[0], 256), a[1]));
            y = y < 0 ? 0 : y >= Y ? Y - 1 : y;
            return pixel(x, y, a[2]);
        }
        case Fn::Ctl: return a[0] >= 0 && a[0] <= 7 ? ctl[static_cast<size_t>(a[0])] : 0;
        case Fn::Val:
            if (a[0] < 0 || a[0] > 7) return 0;
            return add32(mul32(ctl[static_cast<size_t>(a[0])], sub32(a[2], a[1])) / 255, a[1]);
        case Fn::Map: {
            if (a[0] < 0 || a[0] > 3) return 0;
            const int32_t H = ctl[static_cast<size_t>(a[0]) * 2], L = ctl[static_cast<size_t>(a[0]) * 2 + 1];
            const int32_t n = std::clamp(a[1], 0, 255);
            if (H == L) return n < H ? 0 : 255;
            if (L > H) { // courbe descendante : comptée depuis H (image de référence map1 de FilterFoundry)
                if (n <= H) return 255;
                if (n >= L) return 0;
                return 255 - (n - H) * 255 / (L - H);
            } else {
                if (n <= L) return 0;
                if (n >= H) return 255;
            }
            return (n - L) * 255 / (H - L);
        }
        case Fn::Min: return std::min(a[0], a[1]);
        case Fn::Max: return std::max(a[0], a[1]);
        case Fn::Abs: return abs32(a[0]);
        case Fn::Add: return std::min(add32(a[0], a[1]), a[2]);
        case Fn::Sub: return std::max(abs32(sub32(a[0], a[1])), a[2]);
        case Fn::Dif: return abs32(sub32(a[0], a[1]));
        case Fn::Rnd: return rng.next(a[0], a[1]);
        case Fn::Mix:
            if (a[3] == 0) return 0;
            return add32(div32(mul32(a[0], a[2]), a[3]), div32(mul32(a[1], sub32(a[3], a[2])), a[3]));
        case Fn::Scl:
            if (a[2] == a[1]) return 0;
            return add32(a[3], div32(mul32(sub32(a[4], a[3]), sub32(a[0], a[1])), sub32(a[2], a[1])));
        case Fn::Sqr: return sqrFF(a[0]);
        case Fn::Sin: return cosFF(sub32(a[0], 256));
        case Fn::Cos: return cosFF(a[0]);
        case Fn::Tan: return tanFF(a[0]);
        case Fn::R2x: return r2xFF(a[0], a[1]);
        case Fn::R2y: return r2xFF(sub32(a[0], 256), a[1]);
        case Fn::C2d: return c2dFF(a[0], a[1]);
        case Fn::C2m: return c2mFF(abs32(a[0]), abs32(a[1]));
        case Fn::Get: return a[0] >= 0 && a[0] < kCells ? cell[a[0]] : a[0];
        case Fn::Put:
            if (a[1] >= 0 && a[1] < kCells) cell[a[1]] = a[0];
            return a[0];
        case Fn::Cnv: {
            if (a[9] == 0) return 0;
            const int32_t x = var['x'], y = var['y'], z = var['z'];
            int32_t total = 0;
            for (int j = 0; j < 3; ++j)
                for (int i = 0; i < 3; ++i) total = add32(total, mul32(a[j * 3 + i], pixel(x + i - 1, y + j - 1, z)));
            return div32(total, a[9]);
        }
        case Fn::Rst:
            rng.seed = static_cast<uint32_t>(a[0]);
            rng.seedSave = rng.seed + 1;
            return 0;
        case Fn::Pow: { // FilterFoundry : arrondi au plus proche
            const double p = std::pow(static_cast<double>(a[0]), static_cast<double>(a[1]));
            if (!std::isfinite(p)) return 0;
            const double f = std::floor(p);
            return wrap(static_cast<int64_t>(std::clamp(p - f >= 0.5 ? f + 1 : f, -9.2e18, 9.2e18)));
        }
        }
        return 0;
    }

    void start(int width, int height, int nplanes)
    {
        w = width, h = height, planes = nplanes;
        var['X'] = w, var['Y'] = h, var['Z'] = planes;
        var['D'] = 1024;
        var['R'] = var['G'] = var['B'] = var['A'] = var['C'] = 255;
        var['I'] = var['U'] = var['V'] = 255;
        var['M'] = c2mFF(w >> 1, h >> 1);
    }

    // Un pixel : (x, y) dans la zone filtrée, résultat dans o[0..3]
    void evalPixel(int32_t x, int32_t y, uint8_t* o)
    {
        const uint8_t* p = in + (static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)) * 4;
        var['x'] = x, var['y'] = y;
        const int32_t r = p[0], g = planes > 1 ? p[1] : 0, b = planes > 2 ? p[2] : 0;
        var['r'] = r, var['g'] = g, var['b'] = b, var['a'] = planes > 3 ? p[3] : 0;
        const bool* uses = code->uses;
        if (uses['i']) var['i'] = (76 * r + 150 * g + 29 * b) / 256;
        if (uses['u']) var['u'] = (-19 * r - 37 * g + 56 * b) / 256;
        if (uses['v']) var['v'] = (78 * r - 65 * g - 13 * b) / 256;
        if (uses['d']) var['d'] = c2dFF(x - var['X'] / 2, y - var['Y'] / 2);
        if (uses['m']) var['m'] = c2mFF(abs32(x + ((-var['X']) >> 1)), abs32(y + ((-var['Y']) >> 1)));
        for (int k = 0; k < planes; ++k) {
            var['C'] = 255;
            var['c'] = p[k];
            var['z'] = var['p'] = k;
            const int32_t f = eval(code->root[static_cast<size_t>(k)]);
            o[k] = static_cast<uint8_t>(std::clamp(f, 0, 255));
        }
        if (planes == 1) o[1] = o[2] = o[0];
        if (planes < 4) o[3] = p[3];
    }
};

} // namespace

// ---------------------------------------------------------------- lecture des fichiers

std::optional<Parm> readPlugin(const std::vector<uint8_t>& bytes, std::string* error)
{
    // Comme FilterFoundry : la ressource est cherchée dans tout le fichier, sans charger le code
    for (size_t off = 0; off + 8 <= bytes.size(); ++off) {
        const uint8_t* p = bytes.data() + off;
        if (p[4] != 1 && p[7] != 1) continue; // « standalone » vaut 1 (petit- ou gros-boutiste)
        for (const bool big : {false, true})
            if (auto parm = parseParm(p, bytes.size() - off, big)) return parm;
    }
    if (error) *error = img::translate("core", "ce n'est pas un filtre de Filter Factory (aucune ressource PARM : les modules .8bf compilés ne sont pas pris en charge)");
    return std::nullopt;
}

bool looksLikeSettings(const std::vector<uint8_t>& bytes)
{
    static constexpr std::string_view kHeader = "%RGB-1.0";
    return bytes.size() > kHeader.size() && std::equal(kHeader.begin(), kHeader.end(), bytes.begin()) &&
           (bytes[kHeader.size()] == '\r' || bytes[kHeader.size()] == '\n');
}

std::optional<Parm> readSettings(const std::vector<uint8_t>& bytes, bool premiere, std::string* error)
{
    const auto bad = [error](std::string msg) -> std::optional<Parm> {
        if (error) *error = std::move(msg);
        return std::nullopt;
    };
    if (!looksLikeSettings(bytes)) return bad(img::translate("core", "ce n'est pas un fichier de réglages de Filter Factory (« %RGB-1.0 » manquant)"));
    Parm parm;
    parm.settings = true;
    std::string line, expr;
    int lineNo = 0, done = 0;
    // Lignes terminées par CR, LF ou CR LF ; « \r » : saut de ligne, « \\ » : barre oblique inverse (règles de
    // FilterFoundry) ; une ligne vide termine une formule. La fin du fichier vaut une fin de ligne.
    const auto endLine = [&]() -> bool {
        if (lineNo >= 1 && lineNo <= 8) {
            parm.val[static_cast<size_t>(lineNo - 1)] = std::clamp(std::atoi(line.c_str()), 0, 255);
        } else if (lineNo > 8) {
            if (!line.empty()) {
                expr += line;
            } else {
                const int slot = premiere && (done == 0 || done == 2) ? 2 - done : done;
                parm.formula[static_cast<size_t>(slot)] = expr;
                expr.clear();
                ++done;
            }
        }
        ++lineNo;
        line.clear();
        return done < 4;
    };
    for (size_t i = 0; i < bytes.size() && done < 4; ++i) {
        char c = static_cast<char>(bytes[i]);
        if (c == '\r' || c == '\n') {
            if (c == '\r' && i + 1 < bytes.size() && bytes[i + 1] == '\n') ++i;
            if (!endLine()) break;
            continue;
        }
        if (c == '\\' && i + 1 < bytes.size()) {
            c = static_cast<char>(bytes[++i]);
            if (c == 'r') c = '\n';
        }
        line += c;
        if (expr.size() + line.size() > static_cast<size_t>(kMaxFormula)) return bad(img::translate("core", "une formule dépasse 1 023 caractères"));
    }
    if (done < 4 && !line.empty()) endLine();                // dernière ligne sans fin de ligne
    if (done < 4 && lineNo > 8 && !expr.empty()) endLine(); // dernière formule sans ligne vide après elle
    if (done < 4) return bad(img::translate("core", "il manque des formules (quatre attendues : R, V, B, A)"));
    return parm;
}

// ---------------------------------------------------------------- programme

Program::~Program() = default;

std::shared_ptr<const Program> Program::compile(const std::array<std::string, 4>& formulas, std::string* error)
{
    std::shared_ptr<Program> p(new Program);
    p->code_ = std::make_unique<Code>();
    const auto channel = [](size_t i) -> std::string { // « V » (vert) est « G » en anglais
        return i == 0 ? "R" : i == 1 ? img::translate("core", "V") : i == 2 ? "B" : "A";
    };
    for (size_t i = 0; i < 4; ++i) {
        if (formulas[i].size() > static_cast<size_t>(kMaxFormula)) {
            if (error) *error = img::arg(img::translate("core", "formule %1 : plus de 1 023 caractères"), channel(i));
            return nullptr;
        }
        Parser parser(formulas[i], *p->code_);
        const int32_t root = parser.parse();
        if (root < 0) {
            if (error)
                *error = img::arg(img::arg(img::arg(img::translate("core", "formule %1, caractère %2 : %3"), channel(i)),
                                           std::to_string(parser.position() + 1)),
                                  parser.message());
            return nullptr;
        }
        p->code_->root[i] = root;
        for (int k = 0; k < 8; ++k) p->ctlUsed_[static_cast<size_t>(k)] = p->ctlUsed_[static_cast<size_t>(k)] || parser.ctl[k];
        for (int k = 0; k < 4; ++k) p->mapUsed_[static_cast<size_t>(k)] = p->mapUsed_[static_cast<size_t>(k)] || parser.map[k];
        p->stateful_ = p->stateful_ || parser.stateful;
    }
    return p;
}

bool Program::run(const uint8_t* in, int w, int h, int planes, const std::array<int, 8>& ctl, int ox, int oy, int ow, int oh, int step,
                  uint8_t* out, const std::atomic<bool>* cancel) const
{
    if (w <= 0 || h <= 0 || ow <= 0 || oh <= 0) return true;
    planes = planes == 1 || planes == 3 ? planes : 4;
    step = std::max(1, step);
    Context base;
    base.code = code_.get();
    base.in = in;
    base.ctl = ctl;
    base.start(w, h, planes);
    const auto row = [&](Context& ctx, int j) {
        const int y = std::clamp(oy + j * step, 0, h - 1);
        uint8_t* o = out + static_cast<size_t>(j) * static_cast<size_t>(ow) * 4;
        for (int i = 0; i < ow; ++i, o += 4) ctx.evalPixel(std::clamp(ox + i * step, 0, w - 1), y, o);
    };
    if (stateful_) {
        // rnd, rst, put : un seul fil, dans l'ordre des lignes, l'état gardé d'un pixel à l'autre (Filter Factory)
        for (int j = 0; j < oh; ++j) {
            if (cancel && *cancel) return false;
            row(base, j);
        }
        return true;
    }
    parallelFor(static_cast<size_t>(oh), [&](size_t j) {
        if (cancel && *cancel) return;
        Context ctx = base;
        row(ctx, static_cast<int>(j));
    });
    return !(cancel && *cancel);
}

} // namespace img::ff
