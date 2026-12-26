// PDF/X (ISO 15930), le PDF qu'un imprimeur demande : PDF/X-1a:2001, PDF/X-3:2002 et PDF/X-4:2008 (PhotoCraft io::pdf::pdfx).
// Le document aplati est une seule image sur une seule page, dans les encres de la condition de sortie ou marquée de son
// propre profil ICC, avec le profil de sortie, les zones de rogne et de fond perdu et l'identité que la norme demande.
#pragma once

#include "color.h"

#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>

namespace img {

class Document;

enum class PdfXStandard { X1a2001, X3_2002, X4 };
inline constexpr PdfXStandard kPdfXStandards[] = {PdfXStandard::X1a2001, PdfXStandard::X3_2002, PdfXStandard::X4};
inline constexpr double kPdfXMaxBleed = 50; // mm

const char* pdfXId(PdfXStandard s);   // « x1a2001 », « x3-2002 », « x4-2008 » : étapes d'action
const char* pdfXName(PdfXStandard s); // « PDF/X-1a:2001 »
std::optional<PdfXStandard> pdfXFromId(std::string_view id); // « x1a », « x3 » et « x4 » aussi
// Un profil ICC de cette version peut-il entrer dans le fichier ? La version 2 toujours, la 4 en PDF/X-4 seulement
bool pdfXTakesIcc(PdfXStandard s, int major);
// Les couleurs peuvent-elles rester dans le profil du document ? Le PDF/X-1a n'a que des encres
bool pdfXKeepsIccColor(PdfXStandard s);

int iccMajor(const IccProfile& p);
// Ce profil décrit-il les couleurs de ce mode ? Un lien entre appareils ou un profil abstrait n'a pas d'espace de couleur à lui
bool describesColor(const IccProfilePtr& p, ColorMode mode);
// 32 chiffres hexadécimaux tirés des pixels, des valeurs d'Info et de l'heure (deux passes FNV-1a)
std::string pdfFileId(const uint8_t* data, size_t size, std::initializer_list<std::string_view> info, uint64_t salt);
// Le profil d'une imprimante, avec ses tables dans les deux sens : ce qu'une condition de sortie demande
bool pdfXTakesOutput(const IccProfilePtr& p);

struct PdfXOptions {
    PdfXStandard standard = PdfXStandard::X1a2001;
    std::string output = "working-cmyk"; // « document », « working-cmyk », un profil intégré ou un fichier
    IccProfilePtr profile;               // celui que la boîte a montré ; vide : output le dit
    bool convert = true;                 // faux : les couleurs gardent le profil du document, que l'imprimeur convertit
    double bleedMm = 0;                  // le fond perdu déjà dans le document, de chaque côté
};
IccProfilePtr pdfXOutput(const Document& doc, const PdfXOptions& o);

enum class PdfXProblem { None, Mode, NoTrim, NoOutput, OutputKind, OutputVersion, Source, SourceVersion, Convert };
// Ce qui empêche d'écrire ce document ainsi
PdfXProblem pdfXProblem(const Document& doc, const PdfXOptions& o);
// Les valeurs du document vont-elles telles quelles dans le fichier ?
bool pdfXKeepsNumbers(const Document& doc, const PdfXOptions& o);

struct PdfXResult {
    std::string bytes; // vide : problem dit pourquoi
    PdfXProblem problem = PdfXProblem::None;
    std::string from, to; // les profils d'une conversion ; vides sans elle
};
// title : le nom du document ; seconds : l'heure d'écriture (UTC, depuis 1970)
PdfXResult documentPdfX(const Document& doc, const PdfXOptions& o, const std::string& title, int64_t seconds);

} // namespace img
