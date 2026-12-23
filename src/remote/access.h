// Les options du pilotage externe, communes à « imagine --control », « imagine-cli serve » et « imagine-cli mcp ».
#pragma once

#include "workspace.h"

namespace remote {

struct Access {
    QString token, tokenPath;     // --control-token, --control-token-file
    QStringList readRoots;        // --automation-read-root, dans l'ordre
    QString writeRoot;            // --automation-write-root (nul : aucun)

    // Le jeton d'un serveur : donné, lu dans son fichier (créé s'il manque), ou neuf. Vide, avec error, s'il est refusé ;
    // announce : la ligne à montrer à qui a lancé le programme, vide quand il connaît déjà le jeton
    QString serverToken(QString& announce, QString& error) const;
    QString clientToken(QString& error) const; // jamais créé
};

} // namespace remote
