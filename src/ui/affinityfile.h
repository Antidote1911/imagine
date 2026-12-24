// Documents Affinity (.af, .afphoto, .afdesign, .afpub) dans l'interface : core/affinity.h lit le fichier dans un fil à part, qui
// s'interrompt ; les images incorporées passent par les lecteurs d'Imagine et les textes se dessinent ensuite. Le document
// ouvert ne se réenregistre jamais sur son fichier (Document::sourceReadOnly).
#pragma once

#include "core/document.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <functional>

namespace affinityfile {

bool isSuffix(const QString& suffix); // « af », « afphoto », « afdesign », « afpub »
QStringList patterns();               // « *.af »… pour les boîtes Ouvrir et Importer
bool matches(const QByteArray& head); // par la signature
// Appelé dans le fil de l'appelant tant que dure la lecture ; faux l'arrête, avec une erreur vide
using Wait = std::function<bool()>;
bool decode(const QByteArray& bytes, img::Document& doc, QString& error, QStringList* warnings = nullptr, const Wait& wait = {});
bool read(const QString& path, img::Document& doc, QString& error, QStringList* warnings = nullptr, const Wait& wait = {});
// Pourquoi un document réduit à son aperçu ne sert pas d'image à importer, à empiler ou à traiter
QString previewRefusal();

} // namespace affinityfile
