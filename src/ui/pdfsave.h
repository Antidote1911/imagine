// Fichier › Enregistrer sous… et Enregistrer une copie… au format PDF : le document aplati sur du blanc, à sa taille
// d'impression ; les calques de forme et de texte simples du haut de la pile restent des tracés, et le texte se
// sélectionne. Un document qui a des plans de travail donne une page par plan. Les tons directs
// s'impriment par-dessus, chacun dans son encre, et un document Multicouche n'est que ses encres (règles de PhotoCraft).
#pragma once

#include "core/pdfwriter.h"
#include "core/pdfx.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

#include "core/paperimage.h"

namespace img {
class Document;
}

struct PdfSaveResult {
    QByteArray bytes; // vide : error dit pourquoi
    QString error;
    QStringList warnings; // ce que le PDF ne garde pas
};
// Ajoute le tracé, plein, de cette couleur
void addPdfPath(std::vector<img::PdfPath>& out, const class QPainterPath& path, img::PdfColor color);
// Une page de l'image aplatie, et son profil si embed est vrai
img::PdfImagePage pdfPageOf(img::PaperImage image, double dpi, bool embed = true);
// Ce qu'il faut savoir des tons directs écrits dans un PDF ; vide sans eux
QStringList pdfInkWarnings(const std::vector<img::PdfPlate>& plates);
// embed faux : sans le profil ICC du document
PdfSaveResult documentToPdf(const img::Document& doc, bool embed = true);
// Le même document en PDF/X, pour l'imprimeur ; title : son nom
PdfSaveResult documentToPdfX(const img::Document& doc, const img::PdfXOptions& options, const QString& title);
// Le rectangle r de l'image aplatie, seul : une page de pixels, dans le mode du document, et ses tons directs ; sans autres
// métadonnées que la description de ces encres
QByteArray imageToPdf(const img::Document& doc, img::Rect r, bool embed = true);
