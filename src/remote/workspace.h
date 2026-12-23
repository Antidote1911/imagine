// Les dossiers que le pilotage externe peut lire et écrire (PhotoCraft crates/automation/src/workspace.rs). Sans dossier
// donné, cette direction est refusée, et écrire ne donne pas le droit de lire.
#pragma once

#include "security.h"

#include <QStringList>

namespace remote {

class Workspace {
public:
    // Les dossiers existants, résolus une fois pour toutes ; faux, avec error : l'un d'eux manque ou n'en est pas un
    bool setRoots(const QStringList& read, const QString& write, QString& error);
    const QStringList& readRoots() const { return readShown_; }
    QString writeRoot() const { return writeShown_; }
    bool canRead() const { return !read_.isEmpty(); }
    bool canWrite() const { return !write_.isEmpty(); }

    // Le fichier ordinaire que nomme path : relatif, avec des « / », cherché dans les dossiers dans l'ordre, ou absolu sous
    // l'un d'eux. Un fichier absent du premier est cherché dans le suivant ; tout autre refus arrête là.
    // writeBack : le dossier où il a été trouvé est aussi celui où l'on écrit
    QString readable(const QString& path, bool* writeBack = nullptr) const;
    // Où path s'écrirait : son dossier existe, et un fichier déjà là est une image ou un document
    QString writable(const QString& path) const;
    // Un dossier d'exportation, créé s'il manque
    QString exportDir(const QString& path) const;

private:
    QStringList read_, readShown_;
    QString write_, writeShown_;
};

} // namespace remote
