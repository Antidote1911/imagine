#pragma once

// Etat d'un objet dynamique lié, d'après la date de modification de son fichier (smartobjects.cpp) : la date lue
// à la dernière mise à jour est gardée dans l'objet ; une autre date veut dire que le fichier a changé depuis.

#include <QString>

#include <cstdint>

namespace img {
struct SmartObject;
}

enum class LinkState { Embedded, UpToDate, Modified, Missing, Library };

LinkState linkState(const img::SmartObject& sm);
int64_t linkedFileStamp(const QString& path); // 0 : fichier introuvable
