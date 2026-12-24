// Polices qui voyagent avec un document : le dossier « Document Fonts » à côté du fichier ouvert contient celles de ses
// textes, utilisables sans installation jusqu'à la fermeture d'Imagine (PhotoCraft #5464).
#pragma once

#include <QStringList>

namespace documentfonts {

struct Loaded {
    QStringList families; // celles du dossier, triées
    QStringList notes;    // ce qui n'a pas pu être chargé, à dire à l'ouverture
};

// Charge les polices du dossier voisin de path. Seuls comptent les fichiers de police posés directement dans ce dossier et
// qui restent, liens suivis, dans celui du document. Un fichier déjà chargé et inchangé ne l'est pas deux fois.
Loaded load(const QString& path);

} // namespace documentfonts
