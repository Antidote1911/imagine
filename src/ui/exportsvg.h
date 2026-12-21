// SVG autonome d’Exporter sous. Les formes simples du haut de la pile restent des tracés.
// Les autres calques sont fusionnés et rééchantillonnés selon les réglages de la boîte.
#pragma once

#include "session.h"

struct ExportEncoding;

namespace svgexport {

struct Artwork {
    QImage pixels;
    QByteArray paths;
};
Artwork artwork(const img::Document& doc, const Session::LayerAsset& asset, QRect target, QSize canvas);
QByteArray encode(const Artwork& artwork, QSize source, QRect target, QSize canvas, const ExportEncoding& options,
                  QImage* decoded, QString* error);
// Exportation rapide du document à sa taille d’origine.
QByteArray quick(const img::Document& doc, const QImage& image, const ExportEncoding& options, QString* error);

} // namespace svgexport
