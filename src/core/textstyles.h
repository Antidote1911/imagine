// Panneaux Styles de caractères et Styles de paragraphes (Fenêtre › Styles de caractères / de paragraphes), d'après
// PhotoCraft (crates/doc/src/text_styles.rs) : des réglages nommés, gardés dans le document. Un style ne fixe que
// certains réglages, les autres sont hérités : un caractère prend ceux d'un texte neuf, puis ceux du style de paragraphe
// de base, du style de son paragraphe et de son style de caractère. Un style de paragraphe porte donc aussi des formats de
// caractères. Le texte garde ses réglages complets et le nom de ses styles ; ce qui en diffère est un remplacement
// (« + »), gardé quand le style change ou qu'un autre est appliqué.
#pragma once

#include "textlayer.h"

#include <span>
#include <string>
#include <vector>

namespace img {

class Document;
struct Layer;

struct TextStyle {
    std::string name;
    CharPatch chars; // sans le nom du style
    ParaPatch paras; // style de paragraphe seulement
    bool operator==(const TextStyle&) const = default;
};

struct TextStyles {
    std::vector<TextStyle> character, paragraph;
    TextStyle basic; // « Style de paragraphe de base », sans nom ici
    bool operator==(const TextStyles&) const = default;
    bool empty() const { return character.empty() && paragraph.empty() && basic == TextStyle{}; }
};

const TextStyle* findTextStyle(const TextStyles& styles, bool paragraph, const std::string& name);
// Les réglages que donnent les seuls styles ; un nom vide ou inconnu : Aucun, ou le style de paragraphe de base
ParaStyle resolvedParagraph(const TextStyles& styles, const std::string& paragraph);
CharStyle resolvedCharacter(const TextStyles& styles, const std::string& paragraph, const std::string& character);
// Les remplacements d'un caractère (dans un paragraphe de style paragraph) et d'un paragraphe
CharPatch characterOverrides(const TextStyles& styles, const CharStyle& c, const std::string& paragraph);
ParaPatch paragraphOverrides(const TextStyles& styles, const ParaStyle& p);

// t avec le style name (vide : Aucun, ou le style de paragraphe de base) sur les octets [from, to[, ou les paragraphes
// qu'ils touchent ; les remplacements restent, sauf avec clear (Alt-clic), qui efface aussi ceux des caractères d'un
// paragraphe
TextContent withTextStyle(const TextStyles& styles, const TextContent& t, bool paragraph, const std::string& name, size_t from, size_t to, bool clear = false);
TextContent withTextStyle(const TextStyles& styles, const TextContent& t, bool paragraph, const std::string& name, bool clear = false);
// Effacer le remplacement, au même endroit
TextContent withoutTextOverrides(const TextStyles& styles, const TextContent& t, bool paragraph, size_t from, size_t to);
TextContent withoutTextOverrides(const TextStyles& styles, const TextContent& t, bool paragraph);
// t quand les styles passent de before à now : renommé, il suit ; supprimé, le texte garde son aspect ; sinon les
// réglages hérités changent et les remplacements restent
TextContent followingTextStyles(const TextContent& t, const TextStyles& before, const TextStyles& now);
// Le texte a-t-il des réglages qui diffèrent de ses styles (le « + » du panneau) ?
bool textStyleOverridden(const TextStyles& styles, const TextContent& t, bool paragraph);
// Le style de tout le texte ; rien s'il y en a plusieurs
std::optional<std::string> textStyleOf(const TextContent& t, bool paragraph);
// « <base> n » : le premier numéro libre
std::string nextTextStyleName(const TextStyles& styles, bool paragraph, const std::string& base);

// Créer un style d'après le début de from : ce qui y diffère de ce que donne son paragraphe (style de caractère) ou le style
// de base (style de paragraphe) ; sans from, un style qui ne fixe rien. Faux si le nom est déjà pris
bool createTextStyle(Document& doc, bool paragraph, const std::string& name, const std::optional<TextContent>& from);
// Appliquer le style aux calques de texte donnés
bool applyTextStyle(Document& doc, bool paragraph, const std::string& name, const std::vector<int>& layers, bool clear = false);
bool clearTextOverrides(Document& doc, bool paragraph, const std::vector<int>& layers);
// Redéfinir le style : les remplacements du début de from s'y ajoutent ; les calques qui l'utilisent suivent
bool redefineTextStyle(Document& doc, bool paragraph, const std::string& name, const TextContent& from);
// Options du style : nouveau nom et réglages ; les calques qui l'utilisent suivent
bool setTextStyle(Document& doc, bool paragraph, const std::string& name, const TextStyle& style);
// Supprimer : les calques qui l'utilisaient gardent leur aspect, sans style
bool deleteTextStyle(Document& doc, bool paragraph, const std::string& name);
// Dupliquer (PhotoCraft, type.*Style.duplicate) : la copie, nommée copyName (« copyName 1 »… s'il est pris), juste après
// sa source. En paragraphe (#31495), en fin de liste et nommée copyName + suffix + 1 ; ce nom pris est allongé à son tour,
// avec le numéro suivant. name vide en paragraphe : le style de paragraphe de base. Rend le nom de la copie, vide si name est
// inconnu.
std::string duplicateTextStyle(Document& doc, bool paragraph, const std::string& name, const std::string& copyName, const std::string& suffix = {});

// Texte › Enregistrer / Charger les styles de texte par défaut (PhotoCraft #27923) : les styles nommés de from dont le nom
// manque dans own, et leur ajout à to. Un style de même nom reste comme il est
TextStyles missingTextStyles(const TextStyles& own, const TextStyles& from);
void addMissingTextStyles(TextStyles& to, const TextStyles& from);
// Les styles que nomment les textes de ces calques, dans l'ordre de styles, avec le style de paragraphe de base (PhotoCraft #10500)
TextStyles usedTextStyles(const TextStyles& styles, std::span<const Layer> layers);

std::vector<uint8_t> encodeTextStyles(const TextStyles& styles);
std::optional<TextStyles> decodeTextStyles(const uint8_t* data, size_t size);

} // namespace img
