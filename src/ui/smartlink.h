#pragma once

// État d'un objet dynamique lié, d'après la taille et la date de modification de son fichier (smartobjects.cpp).

#include <QString>

class Session;
namespace img {
struct LinkedFileStamp;
struct SmartObject;
}

enum class LinkState { Embedded, UpToDate, Modified, Missing, Library };

// Avec une session, le panneau Calques et la barre d’état utilisent la dernière observation sans accès au disque.
LinkState linkState(const img::SmartObject& sm, const Session* session = nullptr);
img::LinkedFileStamp linkedFileStamp(const QString& path); // taille négative si le fichier est introuvable
