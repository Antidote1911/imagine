#pragma once

// État d'un objet dynamique lié, d'après la taille et la date de modification de son fichier (smartobjects.cpp).

#include <QString>

#include <vector>

class Session;
namespace img {
class Document;
struct LinkedFileStamp;
struct SmartObject;
}

enum class LinkState { Embedded, UpToDate, Modified, Missing, Library };

// Avec une session, le panneau Calques et la barre d’état utilisent la dernière observation sans accès au disque.
LinkState linkState(const img::SmartObject& sm, const Session* session = nullptr);
img::LinkedFileStamp linkedFileStamp(const QString& path); // taille négative si le fichier est introuvable

// Les calques choisis, pour les commandes des objets dynamiques. Un groupe choisi qui contient un objet : seul le calque actif
// compte (PhotoCraft #18287).
struct SmartPick {
    std::vector<int> layers, smart; // de bas en haut ; ceux qui sont des objets
    int top = -1;                   // le plus haut de layers
    bool mixed = false;             // des objets et d'autres calques
    bool locked = false;            // un des objets est « Tout verrouiller »
};
SmartPick smartPick(const img::Document& doc);
