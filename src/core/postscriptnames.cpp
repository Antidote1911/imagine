// Les noms de glyphes que tout interpréteur PostScript connaît : StandardEncoding, ISOLatin1Encoding, et les chaînes standard
// du format CFF (porté de craft-libs, crates/ps/src/read : encodings.rs et cff_strings.rs).
#include "postscriptfont.h"

#include <algorithm>
#include <charconv>
#include <iterator>

namespace img::ps {

namespace {
// Codes 32 à 126
constexpr const char* kAscii[] = {
    "space", "exclam", "quotedbl", "numbersign", "dollar", "percent", "ampersand", "quoteright", "parenleft", "parenright", "asterisk", "plus",
    "comma", "hyphen", "period", "slash", "zero", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine", "colon", "semicolon",
    "less", "equal", "greater", "question", "at", "A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M", "N", "O", "P", "Q", "R", "S", "T",
    "U", "V", "W", "X", "Y", "Z", "bracketleft", "backslash", "bracketright", "asciicircum", "underscore", "quoteleft", "a", "b", "c", "d", "e", "f",
    "g", "h", "i", "j", "k", "l", "m", "n", "o", "p", "q", "r", "s", "t", "u", "v", "w", "x", "y", "z", "braceleft", "bar", "braceright",
    "asciitilde",
};
struct Code {
    uint8_t code;
    const char* name;
};
constexpr Code kStandardHigh[] = {
    {161, "exclamdown"}, {162, "cent"}, {163, "sterling"}, {164, "fraction"}, {165, "yen"}, {166, "florin"}, {167, "section"}, {168, "currency"},
    {169, "quotesingle"}, {170, "quotedblleft"}, {171, "guillemotleft"}, {172, "guilsinglleft"}, {173, "guilsinglright"}, {174, "fi"}, {175, "fl"},
    {177, "endash"}, {178, "dagger"}, {179, "daggerdbl"}, {180, "periodcentered"}, {182, "paragraph"}, {183, "bullet"}, {184, "quotesinglbase"},
    {185, "quotedblbase"}, {186, "quotedblright"}, {187, "guillemotright"}, {188, "ellipsis"}, {189, "perthousand"}, {191, "questiondown"},
    {193, "grave"}, {194, "acute"}, {195, "circumflex"}, {196, "tilde"}, {197, "macron"}, {198, "breve"}, {199, "dotaccent"}, {200, "dieresis"},
    {202, "ring"}, {203, "cedilla"}, {205, "hungarumlaut"}, {206, "ogonek"}, {207, "caron"}, {208, "emdash"}, {225, "AE"}, {227, "ordfeminine"},
    {232, "Lslash"}, {233, "Oslash"}, {234, "OE"}, {235, "ordmasculine"}, {241, "ae"}, {245, "dotlessi"}, {248, "lslash"}, {249, "oslash"},
    {250, "oe"}, {251, "germandbls"},
};
// Codes 144 à 255
constexpr const char* kLatin1High[] = {
    "dotlessi", "grave", "acute", "circumflex", "tilde", "macron", "breve", "dotaccent", "dieresis", ".notdef", "ring", "cedilla", ".notdef",
    "hungarumlaut", "ogonek", "caron", "space", "exclamdown", "cent", "sterling", "currency", "yen", "brokenbar", "section", "dieresis", "copyright",
    "ordfeminine", "guillemotleft", "logicalnot", "hyphen", "registered", "macron", "degree", "plusminus", "twosuperior", "threesuperior", "acute",
    "mu", "paragraph", "periodcentered", "cedilla", "onesuperior", "ordmasculine", "guillemotright", "onequarter", "onehalf", "threequarters",
    "questiondown", "Agrave", "Aacute", "Acircumflex", "Atilde", "Adieresis", "Aring", "AE", "Ccedilla", "Egrave", "Eacute", "Ecircumflex",
    "Edieresis", "Igrave", "Iacute", "Icircumflex", "Idieresis", "Eth", "Ntilde", "Ograve", "Oacute", "Ocircumflex", "Otilde", "Odieresis",
    "multiply", "Oslash", "Ugrave", "Uacute", "Ucircumflex", "Udieresis", "Yacute", "Thorn", "germandbls", "agrave", "aacute", "acircumflex",
    "atilde", "adieresis", "aring", "ae", "ccedilla", "egrave", "eacute", "ecircumflex", "edieresis", "igrave", "iacute", "icircumflex", "idieresis",
    "eth", "ntilde", "ograve", "oacute", "ocircumflex", "otilde", "odieresis", "divide", "oslash", "ugrave", "uacute", "ucircumflex", "udieresis",
    "yacute", "thorn", "ydieresis",
};
// ZapfDingbats : code PostScript, nom du glyphe et caractère Unicode. Pour les ornements 128 à 141,
// prendre U+2768 à U+2775 au lieu des anciens codes privés. Correspondances vérifiées avec Ghostscript et groff.
struct Dingbat {
    uint8_t code;
    std::string_view name;
    char32_t character;
};
constexpr Dingbat kDingbats[] = {
    {33, "a1", 0x2701}, {34, "a2", 0x2702}, {35, "a202", 0x2703}, {36, "a3", 0x2704}, {37, "a4", 0x260E}, {38, "a5", 0x2706},
    {39, "a119", 0x2707}, {40, "a118", 0x2708}, {41, "a117", 0x2709}, {42, "a11", 0x261B}, {43, "a12", 0x261E}, {44, "a13", 0x270C},
    {45, "a14", 0x270D}, {46, "a15", 0x270E}, {47, "a16", 0x270F}, {48, "a105", 0x2710}, {49, "a17", 0x2711}, {50, "a18", 0x2712},
    {51, "a19", 0x2713}, {52, "a20", 0x2714}, {53, "a21", 0x2715}, {54, "a22", 0x2716}, {55, "a23", 0x2717}, {56, "a24", 0x2718},
    {57, "a25", 0x2719}, {58, "a26", 0x271A}, {59, "a27", 0x271B}, {60, "a28", 0x271C}, {61, "a6", 0x271D}, {62, "a7", 0x271E},
    {63, "a8", 0x271F}, {64, "a9", 0x2720}, {65, "a10", 0x2721}, {66, "a29", 0x2722}, {67, "a30", 0x2723}, {68, "a31", 0x2724},
    {69, "a32", 0x2725}, {70, "a33", 0x2726}, {71, "a34", 0x2727}, {72, "a35", 0x2605}, {73, "a36", 0x2729}, {74, "a37", 0x272A},
    {75, "a38", 0x272B}, {76, "a39", 0x272C}, {77, "a40", 0x272D}, {78, "a41", 0x272E}, {79, "a42", 0x272F}, {80, "a43", 0x2730},
    {81, "a44", 0x2731}, {82, "a45", 0x2732}, {83, "a46", 0x2733}, {84, "a47", 0x2734}, {85, "a48", 0x2735}, {86, "a49", 0x2736},
    {87, "a50", 0x2737}, {88, "a51", 0x2738}, {89, "a52", 0x2739}, {90, "a53", 0x273A}, {91, "a54", 0x273B}, {92, "a55", 0x273C},
    {93, "a56", 0x273D}, {94, "a57", 0x273E}, {95, "a58", 0x273F}, {96, "a59", 0x2740}, {97, "a60", 0x2741}, {98, "a61", 0x2742},
    {99, "a62", 0x2743}, {100, "a63", 0x2744}, {101, "a64", 0x2745}, {102, "a65", 0x2746}, {103, "a66", 0x2747}, {104, "a67", 0x2748},
    {105, "a68", 0x2749}, {106, "a69", 0x274A}, {107, "a70", 0x274B}, {108, "a71", 0x25CF}, {109, "a72", 0x274D}, {110, "a73", 0x25A0},
    {111, "a74", 0x274F}, {112, "a203", 0x2750}, {113, "a75", 0x2751}, {114, "a204", 0x2752}, {115, "a76", 0x25B2}, {116, "a77", 0x25BC},
    {117, "a78", 0x25C6}, {118, "a79", 0x2756}, {119, "a81", 0x25D7}, {120, "a82", 0x2758}, {121, "a83", 0x2759}, {122, "a84", 0x275A},
    {123, "a97", 0x275B}, {124, "a98", 0x275C}, {125, "a99", 0x275D}, {126, "a100", 0x275E}, {128, "a89", 0x2768}, {129, "a90", 0x2769},
    {130, "a93", 0x276A}, {131, "a94", 0x276B}, {132, "a91", 0x276C}, {133, "a92", 0x276D}, {134, "a205", 0x276E}, {135, "a85", 0x276F},
    {136, "a206", 0x2770}, {137, "a86", 0x2771}, {138, "a87", 0x2772}, {139, "a88", 0x2773}, {140, "a95", 0x2774}, {141, "a96", 0x2775},
    {161, "a101", 0x2761}, {162, "a102", 0x2762}, {163, "a103", 0x2763}, {164, "a104", 0x2764}, {165, "a106", 0x2765}, {166, "a107", 0x2766},
    {167, "a108", 0x2767}, {168, "a112", 0x2663}, {169, "a111", 0x2666}, {170, "a110", 0x2665}, {171, "a109", 0x2660}, {172, "a120", 0x2460},
    {173, "a121", 0x2461}, {174, "a122", 0x2462}, {175, "a123", 0x2463}, {176, "a124", 0x2464}, {177, "a125", 0x2465}, {178, "a126", 0x2466},
    {179, "a127", 0x2467}, {180, "a128", 0x2468}, {181, "a129", 0x2469}, {182, "a130", 0x2776}, {183, "a131", 0x2777}, {184, "a132", 0x2778},
    {185, "a133", 0x2779}, {186, "a134", 0x277A}, {187, "a135", 0x277B}, {188, "a136", 0x277C}, {189, "a137", 0x277D}, {190, "a138", 0x277E},
    {191, "a139", 0x277F}, {192, "a140", 0x2780}, {193, "a141", 0x2781}, {194, "a142", 0x2782}, {195, "a143", 0x2783}, {196, "a144", 0x2784},
    {197, "a145", 0x2785}, {198, "a146", 0x2786}, {199, "a147", 0x2787}, {200, "a148", 0x2788}, {201, "a149", 0x2789}, {202, "a150", 0x278A},
    {203, "a151", 0x278B}, {204, "a152", 0x278C}, {205, "a153", 0x278D}, {206, "a154", 0x278E}, {207, "a155", 0x278F}, {208, "a156", 0x2790},
    {209, "a157", 0x2791}, {210, "a158", 0x2792}, {211, "a159", 0x2793}, {212, "a160", 0x2794}, {213, "a161", 0x2192}, {214, "a163", 0x2194},
    {215, "a164", 0x2195}, {216, "a196", 0x2798}, {217, "a165", 0x2799}, {218, "a192", 0x279A}, {219, "a166", 0x279B}, {220, "a167", 0x279C},
    {221, "a168", 0x279D}, {222, "a169", 0x279E}, {223, "a170", 0x279F}, {224, "a171", 0x27A0}, {225, "a172", 0x27A1}, {226, "a173", 0x27A2},
    {227, "a162", 0x27A3}, {228, "a174", 0x27A4}, {229, "a175", 0x27A5}, {230, "a176", 0x27A6}, {231, "a177", 0x27A7}, {232, "a178", 0x27A8},
    {233, "a179", 0x27A9}, {234, "a193", 0x27AA}, {235, "a180", 0x27AB}, {236, "a199", 0x27AC}, {237, "a181", 0x27AD}, {238, "a200", 0x27AE},
    {239, "a182", 0x27AF}, {241, "a201", 0x27B1}, {242, "a183", 0x27B2}, {243, "a184", 0x27B3}, {244, "a197", 0x27B4}, {245, "a185", 0x27B5},
    {246, "a194", 0x27B6}, {247, "a198", 0x27B7}, {248, "a186", 0x27B8}, {249, "a195", 0x27B9}, {250, "a187", 0x27BA}, {251, "a188", 0x27BB},
    {252, "a189", 0x27BC}, {253, "a190", 0x27BD}, {254, "a191", 0x27BE},
};
// La police Symbol : codes 32 à 126, puis 160 à 229
constexpr const char* kSymbolLow[] = {
    "space", "exclam", "universal", "numbersign", "existential", "percent", "ampersand", "suchthat", "parenleft", "parenright", "asteriskmath",
    "plus", "comma", "minus", "period", "slash", "zero", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine", "colon", "semicolon",
    "less", "equal", "greater", "question", "congruent", "Alpha", "Beta", "Chi", "Delta", "Epsilon", "Phi", "Gamma", "Eta", "Iota", "theta1", "Kappa",
    "Lambda", "Mu", "Nu", "Omicron", "Pi", "Theta", "Rho", "Sigma", "Tau", "Upsilon", "sigma1", "Omega", "Xi", "Psi", "Zeta", "bracketleft",
    "therefore", "bracketright", "perpendicular", "underscore", "radicalex", "alpha", "beta", "chi", "delta", "epsilon", "phi", "gamma", "eta",
    "iota", "phi1", "kappa", "lambda", "mu", "nu", "omicron", "pi", "theta", "rho", "sigma", "tau", "upsilon", "omega1", "omega", "xi", "psi", "zeta",
    "braceleft", "bar", "braceright", "similar",
};
constexpr const char* kSymbolHigh[] = {
    "Euro", "Upsilon1", "minute", "lessequal", "fraction", "infinity", "florin", "club", "diamond", "heart", "spade", "arrowboth", "arrowleft",
    "arrowup", "arrowright", "arrowdown", "degree", "plusminus", "second", "greaterequal", "multiply", "proportional", "partialdiff", "bullet",
    "divide", "notequal", "equivalence", "approxequal", "ellipsis", "arrowvertex", "arrowhorizex", "carriagereturn", "aleph", "Ifraktur", "Rfraktur",
    "weierstrass", "circlemultiply", "circleplus", "emptyset", "intersection", "union", "propersuperset", "reflexsuperset", "notsubset",
    "propersubset", "reflexsubset", "element", "notelement", "angle", "gradient", "registerserif", "copyrightserif", "trademarkserif", "product",
    "radical", "dotmath", "logicalnot", "logicaland", "logicalor", "arrowdblboth", "arrowdblleft", "arrowdblup", "arrowdblright", "arrowdbldown",
    "lozenge", "angleleft", "registersans", "copyrightsans", "trademarksans", "summation",
};
static_assert(std::size(kSymbolLow) == 95 && std::size(kSymbolHigh) == 70);
// Chaînes 0 à 228 et 379 à 390 du format CFF
constexpr const char* kCffNames[] = {
    ".notdef", "space", "exclam", "quotedbl", "numbersign", "dollar", "percent", "ampersand", "quoteright", "parenleft", "parenright", "asterisk",
    "plus", "comma", "hyphen", "period", "slash", "zero", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine", "colon",
    "semicolon", "less", "equal", "greater", "question", "at", "A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M", "N", "O", "P", "Q",
    "R", "S", "T", "U", "V", "W", "X", "Y", "Z", "bracketleft", "backslash", "bracketright", "asciicircum", "underscore", "quoteleft", "a", "b", "c",
    "d", "e", "f", "g", "h", "i", "j", "k", "l", "m", "n", "o", "p", "q", "r", "s", "t", "u", "v", "w", "x", "y", "z", "braceleft", "bar",
    "braceright", "asciitilde", "exclamdown", "cent", "sterling", "fraction", "yen", "florin", "section", "currency", "quotesingle", "quotedblleft",
    "guillemotleft", "guilsinglleft", "guilsinglright", "fi", "fl", "endash", "dagger", "daggerdbl", "periodcentered", "paragraph", "bullet",
    "quotesinglbase", "quotedblbase", "quotedblright", "guillemotright", "ellipsis", "perthousand", "questiondown", "grave", "acute", "circumflex",
    "tilde", "macron", "breve", "dotaccent", "dieresis", "ring", "cedilla", "hungarumlaut", "ogonek", "caron", "emdash", "AE", "ordfeminine",
    "Lslash", "Oslash", "OE", "ordmasculine", "ae", "dotlessi", "lslash", "oslash", "oe", "germandbls", "onesuperior", "logicalnot", "mu",
    "trademark", "Eth", "onehalf", "plusminus", "Thorn", "onequarter", "divide", "brokenbar", "degree", "thorn", "threequarters", "twosuperior",
    "registered", "minus", "eth", "multiply", "threesuperior", "copyright", "Aacute", "Acircumflex", "Adieresis", "Agrave", "Aring", "Atilde",
    "Ccedilla", "Eacute", "Ecircumflex", "Edieresis", "Egrave", "Iacute", "Icircumflex", "Idieresis", "Igrave", "Ntilde", "Oacute", "Ocircumflex",
    "Odieresis", "Ograve", "Otilde", "Scaron", "Uacute", "Ucircumflex", "Udieresis", "Ugrave", "Yacute", "Ydieresis", "Zcaron", "aacute",
    "acircumflex", "adieresis", "agrave", "aring", "atilde", "ccedilla", "eacute", "ecircumflex", "edieresis", "egrave", "iacute", "icircumflex",
    "idieresis", "igrave", "ntilde", "oacute", "ocircumflex", "odieresis", "ograve", "otilde", "scaron", "uacute", "ucircumflex", "udieresis",
    "ugrave", "yacute", "ydieresis", "zcaron",
};
constexpr const char* kCffTail[] = {
    "001.000", "001.001", "001.002", "001.003", "Black", "Bold", "Book", "Light", "Medium", "Regular", "Roman", "Semibold",
};
static_assert(std::size(kAscii) == 95 && std::size(kLatin1High) == 112 && std::size(kCffNames) == 229 && std::size(kCffTail) == 12);

// Le caractère des noms courants de l'Adobe Glyph List, dans l'ordre des noms
struct Named {
    std::string_view name;
    char16_t c;
};
constexpr Named kUnicode[] = {
    {"AE", 0xC6}, {"Aacute", 0xC1}, {"Abreve", 0x102}, {"Acaron", 0x1CD}, {"Acircumflex", 0xC2}, {"Adieresis", 0xC4}, {"Adotaccent", 0x226},
    {"Agrave", 0xC0}, {"Alpha", 0x391}, {"Amacron", 0x100}, {"Aogonek", 0x104}, {"Aring", 0xC5}, {"Atilde", 0xC3}, {"Bdotaccent", 0x1E02},
    {"Beta", 0x392}, {"Cacute", 0x106}, {"Ccaron", 0x10C}, {"Ccedilla", 0xC7}, {"Ccircumflex", 0x108}, {"Cdotaccent", 0x10A}, {"Chi", 0x3A7},
    {"Dcaron", 0x10E}, {"Dcedilla", 0x1E10}, {"Dcroat", 0x110}, {"Ddotaccent", 0x1E0A}, {"Delta", 0x394}, {"Eacute", 0xC9}, {"Ebreve", 0x114},
    {"Ecaron", 0x11A}, {"Ecedilla", 0x228}, {"Ecircumflex", 0xCA}, {"Edieresis", 0xCB}, {"Edotaccent", 0x116}, {"Egrave", 0xC8}, {"Emacron", 0x112},
    {"Eng", 0x14A}, {"Eogonek", 0x118}, {"Epsilon", 0x395}, {"Eta", 0x397}, {"Eth", 0xD0}, {"Etilde", 0x1EBC}, {"Euro", 0x20AC},
    {"Fdotaccent", 0x1E1E}, {"Gacute", 0x1F4}, {"Gamma", 0x393}, {"Gbreve", 0x11E}, {"Gcaron", 0x1E6}, {"Gcedilla", 0x122}, {"Gcircumflex", 0x11C},
    {"Gcommaaccent", 0x122}, {"Gdotaccent", 0x120}, {"Gmacron", 0x1E20}, {"Hbar", 0x126}, {"Hcaron", 0x21E}, {"Hcedilla", 0x1E28},
    {"Hcircumflex", 0x124}, {"Hdieresis", 0x1E26}, {"Hdotaccent", 0x1E22}, {"Iacute", 0xCD}, {"Ibreve", 0x12C}, {"Icaron", 0x1CF},
    {"Icircumflex", 0xCE}, {"Idieresis", 0xCF}, {"Idotaccent", 0x130}, {"Ifraktur", 0x2111}, {"Igrave", 0xCC}, {"Imacron", 0x12A}, {"Iogonek", 0x12E},
    {"Iota", 0x399}, {"Itilde", 0x128}, {"Jcircumflex", 0x134}, {"Kacute", 0x1E30}, {"Kappa", 0x39A}, {"Kcaron", 0x1E8}, {"Kcedilla", 0x136},
    {"Kcommaaccent", 0x136}, {"Lacute", 0x139}, {"Lambda", 0x39B}, {"Lcaron", 0x13D}, {"Lcedilla", 0x13B}, {"Lcommaaccent", 0x13B}, {"Lslash", 0x141},
    {"Macute", 0x1E3E}, {"Mdotaccent", 0x1E40}, {"Mu", 0x39C}, {"Nacute", 0x143}, {"Ncaron", 0x147}, {"Ncedilla", 0x145}, {"Ncommaaccent", 0x145},
    {"Ndotaccent", 0x1E44}, {"Ngrave", 0x1F8}, {"Ntilde", 0xD1}, {"Nu", 0x39D}, {"OE", 0x152}, {"Oacute", 0xD3}, {"Obreve", 0x14E}, {"Ocaron", 0x1D1},
    {"Ocircumflex", 0xD4}, {"Odieresis", 0xD6}, {"Odotaccent", 0x22E}, {"Ograve", 0xD2}, {"Ohungarumlaut", 0x150}, {"Omacron", 0x14C},
    {"Omega", 0x3A9}, {"Omicron", 0x39F}, {"Oogonek", 0x1EA}, {"Oslash", 0xD8}, {"Otilde", 0xD5}, {"Pacute", 0x1E54}, {"Pdotaccent", 0x1E56},
    {"Phi", 0x3A6}, {"Pi", 0x3A0}, {"Psi", 0x3A8}, {"Racute", 0x154}, {"Rcaron", 0x158}, {"Rcedilla", 0x156}, {"Rcommaaccent", 0x156},
    {"Rdotaccent", 0x1E58}, {"Rfraktur", 0x211C}, {"Rho", 0x3A1}, {"Sacute", 0x15A}, {"Scaron", 0x160}, {"Scedilla", 0x15E}, {"Scircumflex", 0x15C},
    {"Scommaaccent", 0x218}, {"Sdotaccent", 0x1E60}, {"Sigma", 0x3A3}, {"Tau", 0x3A4}, {"Tcaron", 0x164}, {"Tcedilla", 0x162},
    {"Tcommaaccent", 0x21A}, {"Tdotaccent", 0x1E6A}, {"Theta", 0x398}, {"Thorn", 0xDE}, {"Uacute", 0xDA}, {"Ubreve", 0x16C}, {"Ucaron", 0x1D3},
    {"Ucircumflex", 0xDB}, {"Udieresis", 0xDC}, {"Ugrave", 0xD9}, {"Uhungarumlaut", 0x170}, {"Umacron", 0x16A}, {"Uogonek", 0x172},
    {"Upsilon", 0x3A5}, {"Upsilon1", 0x3D2}, {"Uring", 0x16E}, {"Utilde", 0x168}, {"Vtilde", 0x1E7C}, {"Wacute", 0x1E82}, {"Wcircumflex", 0x174},
    {"Wdieresis", 0x1E84}, {"Wdotaccent", 0x1E86}, {"Wgrave", 0x1E80}, {"Xdieresis", 0x1E8C}, {"Xdotaccent", 0x1E8A}, {"Xi", 0x39E}, {"Yacute", 0xDD},
    {"Ycircumflex", 0x176}, {"Ydieresis", 0x178}, {"Ydotaccent", 0x1E8E}, {"Ygrave", 0x1EF2}, {"Ymacron", 0x232}, {"Ytilde", 0x1EF8},
    {"Zacute", 0x179}, {"Zcaron", 0x17D}, {"Zcircumflex", 0x1E90}, {"Zdotaccent", 0x17B}, {"Zeta", 0x396}, {"aacute", 0xE1}, {"abreve", 0x103},
    {"acaron", 0x1CE}, {"acircumflex", 0xE2}, {"acute", 0xB4}, {"adieresis", 0xE4}, {"adotaccent", 0x227}, {"ae", 0xE6}, {"agrave", 0xE0},
    {"aleph", 0x2135}, {"alpha", 0x3B1}, {"amacron", 0x101}, {"ampersand", 0x26}, {"angle", 0x2220}, {"angleleft", 0x2329}, {"angleright", 0x232A},
    {"aogonek", 0x105}, {"approxequal", 0x2248}, {"aring", 0xE5}, {"arrowboth", 0x2194}, {"arrowdblboth", 0x21D4}, {"arrowdbldown", 0x21D3},
    {"arrowdblleft", 0x21D0}, {"arrowdblright", 0x21D2}, {"arrowdblup", 0x21D1}, {"arrowdown", 0x2193}, {"arrowleft", 0x2190}, {"arrowright", 0x2192},
    {"arrowup", 0x2191}, {"asciicircum", 0x5E}, {"asciitilde", 0x7E}, {"asterisk", 0x2A}, {"asteriskmath", 0x2217}, {"at", 0x40}, {"atilde", 0xE3},
    {"backslash", 0x5C}, {"bar", 0x7C}, {"bdotaccent", 0x1E03}, {"beta", 0x3B2}, {"braceleft", 0x7B}, {"braceright", 0x7D}, {"bracketleft", 0x5B},
    {"bracketright", 0x5D}, {"breve", 0x2D8}, {"brokenbar", 0xA6}, {"bullet", 0x2022}, {"cacute", 0x107}, {"caron", 0x2C7},
    {"carriagereturn", 0x21B5}, {"ccaron", 0x10D}, {"ccedilla", 0xE7}, {"ccircumflex", 0x109}, {"cdotaccent", 0x10B}, {"cedilla", 0xB8},
    {"cent", 0xA2}, {"chi", 0x3C7}, {"circlemultiply", 0x2297}, {"circleplus", 0x2295}, {"circumflex", 0x2C6}, {"club", 0x2663}, {"colon", 0x3A},
    {"comma", 0x2C}, {"congruent", 0x2245}, {"copyright", 0xA9}, {"copyrightsans", 0xA9}, {"copyrightserif", 0xA9}, {"currency", 0xA4},
    {"dagger", 0x2020}, {"daggerdbl", 0x2021}, {"dcaron", 0x10F}, {"dcedilla", 0x1E11}, {"dcroat", 0x111}, {"ddotaccent", 0x1E0B}, {"degree", 0xB0},
    {"delta", 0x3B4}, {"diamond", 0x2666}, {"dieresis", 0xA8}, {"divide", 0xF7}, {"dollar", 0x24}, {"dotaccent", 0x2D9}, {"dotlessi", 0x131},
    {"dotmath", 0x22C5}, {"eacute", 0xE9}, {"ebreve", 0x115}, {"ecaron", 0x11B}, {"ecedilla", 0x229}, {"ecircumflex", 0xEA}, {"edieresis", 0xEB},
    {"edotaccent", 0x117}, {"egrave", 0xE8}, {"eight", 0x38}, {"element", 0x2208}, {"ellipsis", 0x2026}, {"emacron", 0x113}, {"emdash", 0x2014},
    {"emptyset", 0x2205}, {"endash", 0x2013}, {"eng", 0x14B}, {"eogonek", 0x119}, {"epsilon", 0x3B5}, {"equal", 0x3D}, {"equivalence", 0x2261},
    {"estimated", 0x212E}, {"eta", 0x3B7}, {"eth", 0xF0}, {"etilde", 0x1EBD}, {"exclam", 0x21}, {"exclamdown", 0xA1}, {"existential", 0x2203},
    {"fdotaccent", 0x1E1F}, {"ff", 0xFB00}, {"ffi", 0xFB03}, {"ffl", 0xFB04}, {"fi", 0xFB01}, {"five", 0x35}, {"fl", 0xFB02}, {"florin", 0x192},
    {"four", 0x34}, {"fraction", 0x2044}, {"gacute", 0x1F5}, {"gamma", 0x3B3}, {"gbreve", 0x11F}, {"gcaron", 0x1E7}, {"gcedilla", 0x123},
    {"gcircumflex", 0x11D}, {"gcommaaccent", 0x123}, {"gdotaccent", 0x121}, {"germandbls", 0xDF}, {"gmacron", 0x1E21}, {"gradient", 0x2207},
    {"grave", 0x60}, {"greater", 0x3E}, {"greaterequal", 0x2265}, {"guillemotleft", 0xAB}, {"guillemotright", 0xBB}, {"guilsinglleft", 0x2039},
    {"guilsinglright", 0x203A}, {"hbar", 0x127}, {"hcaron", 0x21F}, {"hcedilla", 0x1E29}, {"hcircumflex", 0x125}, {"hdieresis", 0x1E27},
    {"hdotaccent", 0x1E23}, {"heart", 0x2665}, {"hungarumlaut", 0x2DD}, {"hyphen", 0x2D}, {"iacute", 0xED}, {"ibreve", 0x12D}, {"icaron", 0x1D0},
    {"icircumflex", 0xEE}, {"idieresis", 0xEF}, {"igrave", 0xEC}, {"imacron", 0x12B}, {"infinity", 0x221E}, {"integral", 0x222B},
    {"intersection", 0x2229}, {"iogonek", 0x12F}, {"iota", 0x3B9}, {"itilde", 0x129}, {"jcaron", 0x1F0}, {"jcircumflex", 0x135}, {"kacute", 0x1E31},
    {"kappa", 0x3BA}, {"kcaron", 0x1E9}, {"kcedilla", 0x137}, {"kcommaaccent", 0x137}, {"lacute", 0x13A}, {"lambda", 0x3BB}, {"lcaron", 0x13E},
    {"lcedilla", 0x13C}, {"lcommaaccent", 0x13C}, {"less", 0x3C}, {"lessequal", 0x2264}, {"logicaland", 0x2227}, {"logicalnot", 0xAC},
    {"logicalor", 0x2228}, {"lozenge", 0x25CA}, {"lslash", 0x142}, {"macron", 0xAF}, {"macute", 0x1E3F}, {"mdotaccent", 0x1E41}, {"minus", 0x2212},
    {"minute", 0x2032}, {"mu", 0xB5}, {"multiply", 0xD7}, {"nacute", 0x144}, {"nbspace", 0xA0}, {"ncaron", 0x148}, {"ncedilla", 0x146},
    {"ncommaaccent", 0x146}, {"ndotaccent", 0x1E45}, {"ngrave", 0x1F9}, {"nine", 0x39}, {"nonbreakingspace", 0xA0}, {"notelement", 0x2209},
    {"notequal", 0x2260}, {"notsubset", 0x2284}, {"ntilde", 0xF1}, {"nu", 0x3BD}, {"numbersign", 0x23}, {"oacute", 0xF3}, {"obreve", 0x14F},
    {"ocaron", 0x1D2}, {"ocircumflex", 0xF4}, {"odieresis", 0xF6}, {"odotaccent", 0x22F}, {"oe", 0x153}, {"ogonek", 0x2DB}, {"ograve", 0xF2},
    {"ohungarumlaut", 0x151}, {"omacron", 0x14D}, {"omega", 0x3C9}, {"omega1", 0x3D6}, {"omicron", 0x3BF}, {"one", 0x31}, {"onehalf", 0xBD},
    {"onequarter", 0xBC}, {"onesuperior", 0xB9}, {"oogonek", 0x1EB}, {"ordfeminine", 0xAA}, {"ordmasculine", 0xBA}, {"oslash", 0xF8},
    {"otilde", 0xF5}, {"pacute", 0x1E55}, {"paragraph", 0xB6}, {"parenleft", 0x28}, {"parenright", 0x29}, {"partialdiff", 0x2202},
    {"pdotaccent", 0x1E57}, {"percent", 0x25}, {"period", 0x2E}, {"periodcentered", 0xB7}, {"perpendicular", 0x22A5}, {"perthousand", 0x2030},
    {"phi", 0x3C6}, {"phi1", 0x3D5}, {"pi", 0x3C0}, {"plus", 0x2B}, {"plusminus", 0xB1}, {"product", 0x220F}, {"propersubset", 0x2282},
    {"propersuperset", 0x2283}, {"proportional", 0x221D}, {"psi", 0x3C8}, {"question", 0x3F}, {"questiondown", 0xBF}, {"quotedbl", 0x22},
    {"quotedblbase", 0x201E}, {"quotedblleft", 0x201C}, {"quotedblright", 0x201D}, {"quoteleft", 0x2018}, {"quoteright", 0x2019},
    {"quotesinglbase", 0x201A}, {"quotesingle", 0x27}, {"racute", 0x155}, {"radical", 0x221A}, {"radicalex", 0x203E}, {"rcaron", 0x159},
    {"rcedilla", 0x157}, {"rcommaaccent", 0x157}, {"rdotaccent", 0x1E59}, {"reflexsubset", 0x2286}, {"reflexsuperset", 0x2287}, {"registered", 0xAE},
    {"registersans", 0xAE}, {"registerserif", 0xAE}, {"rho", 0x3C1}, {"ring", 0x2DA}, {"sacute", 0x15B}, {"scaron", 0x161}, {"scedilla", 0x15F},
    {"scircumflex", 0x15D}, {"scommaaccent", 0x219}, {"sdotaccent", 0x1E61}, {"second", 0x2033}, {"section", 0xA7}, {"semicolon", 0x3B},
    {"seven", 0x37}, {"sfthyphen", 0xAD}, {"sigma", 0x3C3}, {"sigma1", 0x3C2}, {"similar", 0x223C}, {"six", 0x36}, {"slash", 0x2F}, {"space", 0x20},
    {"spade", 0x2660}, {"sterling", 0xA3}, {"suchthat", 0x220B}, {"summation", 0x2211}, {"tau", 0x3C4}, {"tcaron", 0x165}, {"tcedilla", 0x163},
    {"tcommaaccent", 0x21B}, {"tdieresis", 0x1E97}, {"tdotaccent", 0x1E6B}, {"therefore", 0x2234}, {"theta", 0x3B8}, {"theta1", 0x3D1},
    {"thorn", 0xFE}, {"three", 0x33}, {"threequarters", 0xBE}, {"threesuperior", 0xB3}, {"tilde", 0x2DC}, {"trademark", 0x2122},
    {"trademarksans", 0x2122}, {"trademarkserif", 0x2122}, {"two", 0x32}, {"twosuperior", 0xB2}, {"uacute", 0xFA}, {"ubreve", 0x16D},
    {"ucaron", 0x1D4}, {"ucircumflex", 0xFB}, {"udieresis", 0xFC}, {"ugrave", 0xF9}, {"uhungarumlaut", 0x171}, {"umacron", 0x16B},
    {"underscore", 0x5F}, {"union", 0x222A}, {"universal", 0x2200}, {"uogonek", 0x173}, {"upsilon", 0x3C5}, {"uring", 0x16F}, {"utilde", 0x169},
    {"vtilde", 0x1E7D}, {"wacute", 0x1E83}, {"wcircumflex", 0x175}, {"wdieresis", 0x1E85}, {"wdotaccent", 0x1E87}, {"weierstrass", 0x2118},
    {"wgrave", 0x1E81}, {"wring", 0x1E98}, {"xdieresis", 0x1E8D}, {"xdotaccent", 0x1E8B}, {"xi", 0x3BE}, {"yacute", 0xFD}, {"ycircumflex", 0x177},
    {"ydieresis", 0xFF}, {"ydotaccent", 0x1E8F}, {"yen", 0xA5}, {"ygrave", 0x1EF3}, {"ymacron", 0x233}, {"yring", 0x1E99}, {"ytilde", 0x1EF9},
    {"zacute", 0x17A}, {"zcaron", 0x17E}, {"zcircumflex", 0x1E91}, {"zdotaccent", 0x17C}, {"zero", 0x30}, {"zeta", 0x3B6},
};
static_assert(std::ranges::is_sorted(kUnicode, {}, &Named::name));

std::array<std::string_view, 256> base()
{
    std::array<std::string_view, 256> v;
    v.fill(".notdef");
    for (size_t i = 0; i < std::size(kAscii); ++i) v[32 + i] = kAscii[i];
    return v;
}
} // namespace

const std::array<std::string_view, 256>& standardEncoding()
{
    static const auto table = [] {
        auto v = base();
        for (const Code& c : kStandardHigh) v[c.code] = c.name;
        return v;
    }();
    return table;
}

const std::array<std::string_view, 256>& isoLatin1Encoding()
{
    static const auto table = [] {
        auto v = base();
        v[45] = "minus"; // la seule différence avec Standard au-dessous de 128
        for (size_t i = 0; i < std::size(kLatin1High); ++i) v[144 + i] = kLatin1High[i];
        return v;
    }();
    return table;
}

const std::array<std::string_view, 256>& symbolEncoding()
{
    static const auto table = [] {
        std::array<std::string_view, 256> v;
        v.fill(".notdef");
        for (size_t i = 0; i < std::size(kSymbolLow); ++i) v[32 + i] = kSymbolLow[i];
        for (size_t i = 0; i < std::size(kSymbolHigh); ++i) v[160 + i] = kSymbolHigh[i];
        v[241] = "angleright";
        v[242] = "integral";
        return v;
    }();
    return table;
}

const std::array<std::string_view, 256>& dingbatsEncoding()
{
    static const auto table = [] {
        std::array<std::string_view, 256> v;
        v.fill(".notdef");
        v[32] = "space";
        for (const Dingbat& d : kDingbats) v[d.code] = d.name;
        return v;
    }();
    return table;
}

uint8_t dingbatsCode(char32_t character)
{
    const auto it = std::ranges::find(kDingbats, character, &Dingbat::character);
    return it == std::end(kDingbats) ? 0 : it->code;
}

char32_t glyphUnicode(std::string_view name, bool dingbats)
{
    if (const size_t dot = name.find('.'); dot != std::string_view::npos) name = name.substr(0, dot); // « a.sc » : une variante de a
    if (dingbats && name.starts_with('a')) {
        const auto mark = std::ranges::find(kDingbats, name, &Dingbat::name);
        if (mark != std::end(kDingbats)) return mark->character;
    }
    if (name.size() == 1 && static_cast<uint8_t>(name[0]) < 128) return static_cast<char32_t>(name[0]);
    const auto it = std::ranges::lower_bound(kUnicode, name, {}, &Named::name);
    if (it != std::end(kUnicode) && it->name == name) return it->c;
    // uniXXXX, uXXXX à uXXXXXX
    const std::string_view hex = name.starts_with("uni") && name.size() == 7 ? name.substr(3) : name.starts_with("u") && name.size() >= 5 && name.size() <= 7 ? name.substr(1) : "";
    uint32_t v = 0;
    const auto r = std::from_chars(hex.data(), hex.data() + hex.size(), v, 16);
    const bool valid = !hex.empty() && r.ec == std::errc() && r.ptr == hex.data() + hex.size() && v <= 0x10FFFF && (v < 0xD800 || v > 0xDFFF);
    return valid ? static_cast<char32_t>(v) : 0;
}

// Les noms du jeu expert (229 à 378) sont donnés « sid230 » : il suffit qu'ils soient constants dans une même police
std::string cffStandardString(size_t sid)
{
    if (sid < std::size(kCffNames)) return kCffNames[sid];
    if (sid >= 379 && sid - 379 < std::size(kCffTail)) return kCffTail[sid - 379];
    return "sid" + std::to_string(sid);
}

} // namespace img::ps
