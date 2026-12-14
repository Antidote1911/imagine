// Mise en page et rendu des calques de texte (Qt). Le cœur garde le texte et son style (core/textlayer.h) ; ici on
// place les caractères, on dessine leurs pixels dans le calque et on situe le point d'insertion pour la saisie.
// Les positions des caractères sont des indices dans le QString du texte (UTF-16).
#pragma once

#include "core/layer.h"
#include "core/mask.h"
#include "core/path.h"

#include <QFont>
#include <QRectF>
#include <QString>
#include <QTextLayout>

#include <memory>
#include <vector>

// Famille de la police système, telle qu'elle est installée : sans thème de bureau, Qt nomme « Sans Serif », un alias
// qu'aucune famille ne porte (une police par défaut qui serait elle-même « manquante »)
QString defaultFontFamily();
QFont textFont(const img::TextContent& t);

// Mise en page dans l'espace du texte (avant la matrice du calque)
struct TextLayoutInfo {
    // Une ligne (ou une colonne, en texte vertical) : ses caractères [start, end[, la position de chaque point
    // d'insertion (abscisse en horizontal, ordonnée en vertical), la ligne de base (ordonnée) ou l'axe de la colonne
    // (abscisse), la hauteur au-dessus et au-dessous
    struct Line {
        int start = 0, end = 0;
        std::vector<double> carets;
        double base = 0, ascent = 0, descent = 0;
        double origin = 0; // début de la ligne (abscisse) ou de la colonne (ordonnée)
        QTextLayout* layout = nullptr; // horizontal : la mise en page Qt du paragraphe
        int qtLine = 0;
    };
    std::vector<Line> lines;
    QRectF bounds; // encre approchée de tout le texte
    bool vertical = false;
    std::vector<std::unique_ptr<QTextLayout>> layouts;
    QString text;
    QFont font;
    std::vector<QRectF> glyphs; // vertical : la case de chaque caractère
    // Texte de paragraphe : lignes (ou colonnes) qui tiennent dans le cadre ; les suivantes ne sont pas dessinées,
    // comme dans Photoshop
    int shownLines = 0;
};

std::unique_ptr<TextLayoutInfo> layoutText(const img::TextContent& t);
// Point d'insertion avant le caractère index : son segment (haut et bas en horizontal, gauche et droite en vertical)
QLineF caretLine(const TextLayoutInfo& info, int index);
// Indice le plus proche d'un point de l'espace du texte
int hitText(const TextLayoutInfo& info, QPointF p);
// Rectangles de la plage [from, to[ (surbrillance de la sélection)
std::vector<QRectF> textRangeRects(const TextLayoutInfo& info, int from, int to);
// Dessin du texte (espace du texte) avec painter, dans sa couleur ou dans color
void paintText(QPainter& painter, const img::TextContent& t, const TextLayoutInfo& info, const QColor* color = nullptr);
// Les pixels du calque d'après son texte
void renderTextLayer(img::Layer& layer);
// Contours des caractères, dans le document (Créer un tracé de travail, Convertir en forme). Dans chaque caractère,
// le premier contour s'ajoute et les suivants s'excluent : les creux (o, a, e) restent vides
img::Path textOutline(const img::TextContent& t);
// Conversions de Photoshop : texte de point en texte de paragraphe (le cadre entoure le texte) et inversement
// (les retours à la ligne automatiques deviennent des retours forcés)
img::TextContent toParagraphText(const img::TextContent& t);
img::TextContent toPointText(const img::TextContent& t);
// Masque du texte (outils Masque de texte), à la taille du document
img::Mask textMask(const img::TextContent& t, int width, int height);
