// Panneaux Styles de caractères et Styles de paragraphes (Fenêtre › Styles de caractères / de paragraphes) : des
// réglages nommés, gardés dans le document. Un style de caractère retient les réglages du panneau Caractère, un style
// de paragraphe ceux du panneau Paragraphe ; « Style de paragraphe de base » est le style de paragraphe par défaut.
// Un calque de texte retient le nom de ses styles ; ses réglages qui en diffèrent sont des remplacements (« + »).
#pragma once

#include "textlayer.h"

#include <string>
#include <vector>

namespace img {

class Document;

struct TextStyle {
    std::string name;
    TextContent settings; // seuls les réglages du panneau Caractère (ou Paragraphe) comptent
    bool operator==(const TextStyle&) const = default;
};

struct TextStyles {
    std::vector<TextStyle> character, paragraph;
    TextContent basicParagraph; // « Style de paragraphe de base »
    bool operator==(const TextStyles&) const = default;
    bool empty() const { return character.empty() && paragraph.empty() && basicParagraph == TextContent{}; }
};

const TextStyle* findTextStyle(const TextStyles& styles, bool paragraph, const std::string& name);
// t avec le style name (vide : Aucun, ou le style de paragraphe de base) ; un nom inconnu ne change que l'association
TextContent withTextStyle(const TextStyles& styles, const TextContent& t, bool paragraph, const std::string& name);
// t avec le style de caractère name sur les octets [from, to[ (vide : Aucun, les réglages restent)
TextContent withCharacterStyle(const TextStyles& styles, const TextContent& t, const std::string& name, size_t from, size_t to);
// De même pour le style de paragraphe des paragraphes touchés par [from, to[
TextContent withParagraphStyle(const TextStyles& styles, const TextContent& t, const std::string& name, size_t from, size_t to);
// t dont chaque paragraphe reprend les réglages de son propre style
TextContent withoutParagraphOverrides(const TextStyles& styles, const TextContent& t);
// Le calque a-t-il des réglages qui diffèrent de son style (le « + » du panneau) ?
bool textStyleOverridden(const TextStyles& styles, const TextContent& t, bool paragraph);
// « <base> n » : le premier numéro libre
std::string nextTextStyleName(const TextStyles& styles, bool paragraph, const std::string& base);

// Créer un style d'après les réglages de from ; faux si le nom est déjà pris
bool createTextStyle(Document& doc, bool paragraph, const std::string& name, const TextContent& from);
// Appliquer le style aux calques de texte donnés (Effacer le remplacement : le même style à nouveau)
bool applyTextStyle(Document& doc, bool paragraph, const std::string& name, const std::vector<int>& layers);
// Effacer le remplacement des paragraphes : chacun reprend les réglages de son style
bool clearParagraphOverrides(Document& doc, const std::vector<int>& layers);
// Redéfinir le style d'après les réglages de from ; les calques qui l'utilisent le reprennent
bool redefineTextStyle(Document& doc, bool paragraph, const std::string& name, const TextContent& from);
// Options du style : nouveau nom et réglages ; les calques qui l'utilisent suivent
bool setTextStyle(Document& doc, bool paragraph, const std::string& name, const TextStyle& style);
// Supprimer : les calques qui l'utilisaient gardent leurs réglages, sans style
bool deleteTextStyle(Document& doc, bool paragraph, const std::string& name);
// Dupliquer (PhotoCraft, type.*Style.duplicate) : la copie, nommée copyName (« copyName 1 »… s'il est pris), juste après
// sa source ; name vide en paragraphe : le style de paragraphe de base. Rend le nom de la copie, vide si name est inconnu.
std::string duplicateTextStyle(Document& doc, bool paragraph, const std::string& name, const std::string& copyName);

// Texte › Enregistrer / Charger les styles de texte par défaut (PhotoCraft) : les réglages de caractère du premier
// caractère d'un calque de texte et ceux de son premier paragraphe, puce comprise
struct DefaultTypeStyles {
    CharStyle character;
    ParaStyle paragraph;
    TextContent::List list = TextContent::List::None;
};
DefaultTypeStyles defaultTypeStylesOf(const TextContent& t);
// t dont tout le texte et tous les paragraphes les prennent
TextContent withDefaultTypeStyles(const TextContent& t, const DefaultTypeStyles& d);

std::vector<uint8_t> encodeTextStyles(const TextStyles& styles);
std::optional<TextStyles> decodeTextStyles(const uint8_t* data, size_t size);

} // namespace img
