// Noms sur 8 bits d'un fichier .atn : ils sont dans la page de code de l'ordinateur qui l'a écrit, que rien ne dit. Elle se
// déduit des noms que le fichier a aussi en Unicode, sinon des octets eux-mêmes (règles de PhotoCraft #6743, #9698).
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace img {

enum class CodePage { ShiftJis, Gbk, Big5, EucKr, Windows1252, Windows1251, MacRoman };

// Le texte en UTF-8 ; rien si une suite d'octets n'existe pas dans cette page, ou si le système ne la connaît pas
std::optional<std::string> decodePage(std::string_view bytes, CodePage page);
// known : des noms et leur texte connu ; names : les noms à lire, qui ne sont pas en UTF-8 ; hint : les textes Unicode du
// fichier, dont l'écriture désigne la langue. Rien sans nom à lire
std::optional<CodePage> guessPage(const std::vector<std::pair<std::string, std::string>>& known, const std::vector<std::string>& names, const std::string& hint);
// Un nom valable en UTF-8 par hasard, mais tout entier en caractères courants d'une page à deux octets (« 去色 » en GBK)
bool readsAsCommon(std::string_view bytes, CodePage page);

} // namespace img
