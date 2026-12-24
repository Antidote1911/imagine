// Fichier › Enregistrer sous… et Enregistrer une copie… au format PDF : le document aplati sur du blanc, à sa taille
// d'impression ; les calques de forme et de texte simples du haut de la pile restent des tracés, et le texte se
// sélectionne. Un document qui a des plans de travail donne une page par plan (règles de PhotoCraft).
#pragma once

#include "core/pdfwriter.h"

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
// embed faux : sans le profil ICC du document
PdfSaveResult documentToPdf(const img::Document& doc, bool embed = true);
// Le rectangle r de l'image aplatie, seul : une page de pixels, dans le mode du document et sans métadonnées
QByteArray imageToPdf(const img::Document& doc, img::Rect r, bool embed = true);
