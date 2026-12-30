// OpenRaster (.ora) : une archive ZIP dont la première entrée, stockée, est « mimetype » = image/openraster, un
// stack.xml (l'arbre des calques), un PNG par calque, mergedimage.png et Thumbnails/thumbnail.png (PhotoCraft
// crates/io/src/ora.rs). Lecture : calques de pixels à toute position, groupes (isolés ou en passe-transmission), noms,
// opacité, visibilité, modes svg:* et krita:*, verrous. Écriture : calques et groupes ; les autres calques deviennent
// leurs pixels, les masques sont appliqués, et ce que le format ne garde pas est signalé.
#pragma once

#include "core/document.h"

#include <QByteArray>
#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>

namespace orafile {

// Les avertissements d'une lecture ou d'une écriture, chacun une fois ; ceux d'un calque sont regroupés (PhotoCraft)
struct Warnings {
    QStringList general;
    QList<QPair<QString, QStringList>> perLayer;
    void note(const QString& m);
    void layer(const QString& name, const QString& m);
    QStringList finish() const;
};

// Un mode de Krita (attribut compositeop d'un .kra, ou krita:<id> dans un ORA) ; approx : la formule de Krita diffère
bool kritaBlend(const QString& id, img::BlendMode& mode, bool& approx);

bool isSuffix(const QString& suffix); // « ora », en minuscules
bool matches(const QByteArray& head); // par l'entrée mimetype
bool decode(const QByteArray& bytes, img::Document& doc, QString& error, QStringList* warnings = nullptr);
bool decode(const std::vector<uint8_t>& bytes, img::Document& doc, QString& error, QStringList* warnings = nullptr);
// Vide en cas d'échec, avec sa raison ; warnings : ce que le fichier ne garde pas
QByteArray encode(const img::Document& doc, QString& error, QStringList* warnings = nullptr);
// Ce que encode ne garderait pas ; rien n'est encodé. Un mode que le format n'a pas compte aussi
QStringList losses(const img::Document& doc);
bool read(const QString& path, img::Document& doc, QString& error, QStringList* warnings = nullptr);
bool write(const QString& path, const img::Document& doc, QString& error, QStringList* warnings = nullptr);

} // namespace orafile
