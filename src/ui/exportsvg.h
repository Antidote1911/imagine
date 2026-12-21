// SVG autonome d’Exporter sous. Les formes simples du haut de la pile restent des tracés.
// Les autres calques sont fusionnés et rééchantillonnés selon les réglages de la boîte.
#pragma once

#include "session.h"

namespace svgexport {

struct Artwork {
    QImage pixels;
    QByteArray paths;
};
Artwork artwork(const img::Document& doc, const Session::LayerAsset& asset, QRect target, QSize canvas);
QByteArray encode(const QByteArray& paths, const QByteArray& png, QSize source, QRect target, QSize canvas, bool transparent,
                  const img::Document::FileInfo& metadata, QImage* decoded, QString* error);

} // namespace svgexport
