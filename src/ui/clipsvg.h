// Dessin vectoriel copié dans une autre application (PhotoCraft #11158) : le SVG du presse-papiers, en pixels ou en formes
// modifiables. C'est une donnée venue d'ailleurs : sa taille est bornée, et rien de ce qu'il désigne hors de lui n'est lu.
#pragma once

#include "core/document.h"

#include <QByteArray>
#include <QImage>
#include <QString>

#include <optional>
#include <vector>

class QMimeData;

namespace clipsvg {

// Le format natif, sinon un texte qui commence par « < » (#21018), 16 Mio au plus, sans les images qu'il montre par leur chemin ;
// vide : pas de dessin
struct Drawing {
    QByteArray svg;
    bool lost = false; // une image extérieure a été retirée
};
Drawing copied(const QMimeData* data);
bool offered(const QMimeData* data); // pour griser Coller, sans lire le dessin

bool masked(const QByteArray& svg); // une découpe, un masque ou un filtre, que Qt peut ignorer sans le dire
QImage pixels(const QByteArray& svg, QString* why = nullptr); // un pixel par unité ; vide : illisible, trop grand ou trop long (why)

// Les formes du dessin, placées dans un document de sa taille. why : pourquoi le tracé ou la forme n'est pas possible
std::optional<img::Path> path(const QByteArray& svg, QString* why, QSize* size); // size : celle du dessin
std::optional<img::Document> shape(const QByteArray& svg, QString* why); // un calque de forme

} // namespace clipsvg
