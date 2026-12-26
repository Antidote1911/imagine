// Lecture d'un PDF, ou d'un fichier Illustrator (.ai) qui contient un PDF : les règles de PhotoCraft
// (crates/io/src/pdf_import.rs). Chaque page est rendue en pixels par PDFium et devient un plan de travail transparent
// « Page N » ; les plans sont côte à côte, à 80 px l'un de l'autre.
#pragma once

#include "document.h"
#include "pdfwriter.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace img {

// Le glyphe d'une police que l'EPS nomme sans la contenir, pris dans une autre : contour et chasse en cadratins, y vers le haut.
// Rien si aucune police n'a ce caractère. Appelé dans le fil de la lecture
struct ReplacementGlyph {
    std::vector<PdfPathElement> path;
    double width = 0;
};
using ReplacementFont = std::function<std::optional<ReplacementGlyph>(const std::string& postScriptName, char32_t c)>;

struct PdfImportOptions {
    double dpi = 300;
    int firstPage = 0, lastPage = 0; // à partir de 1 ; 0 : la première, la dernière
    std::string pageName = "Page %1"; // nom d'un plan de travail et de son calque
    ReplacementFont fonts;    // EPS seulement
    bool singlePage = false; // un dépôt page par page ne signale pas les autres pages comme omises
};

struct PdfImportResult {
    Document doc{1, 1};
    std::string error;                 // vide : lu
    bool cancelled = false;
    std::vector<std::string> warnings; // ce qui n'a pas pu être lu tel quel
};

// Cette version d'Imagine contient le lecteur de PDF
bool pdfImportAvailable();
// Nombre de pages sans les rendre, ou 0 si le PDF est illisible.
int pdfPageCount(const uint8_t* data, size_t size);
// Les annotations de texte de la première page (PhotoCraft #11796) : positions en points depuis le coin haut gauche de la page
// telle qu'elle s'affiche, et la hauteur de cette page. Faux : PDF illisible. Les annotations masquées et les états de
// révision (/State) n'en sont pas
bool readPdfNotes(const uint8_t* data, size_t size, std::vector<Note>& notes, double& pageHeight);
struct PdfPageRange {
    int first, count, requested;
};
PdfPageRange pdfPageRange(int total, int first, int last);
bool isPdf(const uint8_t* data, size_t size);
// Résolution la plus haute, au plus requested, où chaque page (largeur et hauteur en points) tient dans 8192 px de côté
// et 64 millions de pixels, et toutes les pages dans 200 millions
double pdfEffectiveDpi(double requested, const std::vector<std::pair<double, double>>& sizes);
// progress : avancement de 0 à 1 ; faux arrête la lecture
PdfImportResult importPdf(const uint8_t* data, size_t size, const PdfImportOptions& options, const std::function<bool(float)>& progress = {});
// Un EPS, ou un .ai enregistré sans PDF (crates/io/src/eps_import.rs) : son programme devient une page de la taille de sa
// boîte englobante (core/postscript.h), lue comme un PDF. Le choix des pages d'un PDF ne le concerne pas
PdfImportResult importEps(const uint8_t* data, size_t size, const PdfImportOptions& options, const std::function<bool(float)>& progress = {});

} // namespace img
