// Le disque derrière core/filestream.h : fichiers lus et écrits par morceaux, sans passer entiers en mémoire.
#pragma once

#include "core/filestream.h"

#include <QByteArray>
#include <QFile>
#include <QIODevice>
#include <QString>

#include <functional>
#include <mutex>

namespace filebands {

// Un fichier ouvert en lecture ; plusieurs fils peuvent lire sa source à la fois
class Input {
public:
    explicit Input(const QString& path) : file(path) {}
    bool open(QString& error);
    img::FileSource source(); // vit aussi longtemps que cet objet
    QString failure() const { return failure_; } // la première lecture refusée par le disque ; vide : aucune

    QFile file;

private:
    std::mutex mutex_;
    QString failure_;
};

// Écrit path d'un coup : fill remplit un fichier temporaire, qui ne prend la place de l'ancien qu'une fois complet. En cas
// d'échec l'ancien reste entier ; error garde ce que fill a dit, sinon ce que dit le disque
// ownerOnly : lisible par l'utilisateur seul, dès sa création
// Les attributs étendus de l'ancien fichier (étiquettes, provenance, listes d'accès) passent au nouveau (PhotoCraft #6603, #7073)
// Réussi, error dit parfois que le dossier n'a pas pu être mis sur disque : le fichier est en place, mais une coupure de courant
// pourrait rendre l'ancien (PhotoCraft #5420)
// Sous un ReplaceScope, le fichier prêt peut attendre à côté : save rend alors vrai sans avoir touché à l'ancien
bool save(const QString& path, QString& error, const std::function<bool(const img::FileSink&)>& fill, bool ownerOnly = false);
// Pour qui veut demander avant de remplacer un fichier changé pendant l'écriture. Dans le fil qui écrit, unchanged est demandé juste
// avant le remplacement ; faux, finish reçoit de quoi l'achever : l'appeler, du fil de l'interface, met le nouveau fichier en place,
// l'oublier le jette
struct Replacing {
    std::function<bool()> unchanged;
    std::function<bool(QString& error)> finish;
};
inline std::function<void(const QString& path)> beforeReplacing; // appelée avant unchanged : pour les essais
class ReplaceScope {
public:
    explicit ReplaceScope(Replacing* r);
    ~ReplaceScope();
    ReplaceScope(const ReplaceScope&) = delete;
    ReplaceScope& operator=(const ReplaceScope&) = delete;

private:
    Replacing* was_;
};
// Cet avis pour le dossier de path, qui vient d'être remplacé ; vide : il est sur disque, ou le système ne sait pas l'y mettre
QString folderNotice(const QString& path);
// Met dir sur disque et rend errno, ou 0 ; les essais la remplacent
inline std::function<int(const QString& dir)> syncFolder;
// Une exportation vient d'écrire path : son dossier est mis sur disque dans un autre fil, une fois l'opération finie, et un échec
// se dit comme pour un enregistrement. Appelable de tout fil ; sans fenêtre, sans effet
void exported(const QString& path);
// L'avis déjà rendu par save ; vide : rien à dire
void exportNoticed(const QString& notice);
inline std::function<void(const QString& notice)> showExportNotice; // posé par la fenêtre, appelé dans le fil principal
inline bool noticesAtOnce = false; // ligne de commande et pilotage : les dossiers d'exported passent avant la réponse
// Les mêmes, de path vers un fichier ouvert ; ceux que le système refuse sont passés
void keepAttributes(const QString& path, int to);

// Un fichier existant, lu et modifié sur place (core/copyfile.h) ; faux s'il ne s'ouvre pas. Rien n'y change avant use
bool edit(const QString& path, QString& error, const std::function<bool(const img::FileSource&, const img::FileSink&, const std::function<bool()>& sync)>& use);

// Un puits qui remplit un tampon de Qt
img::FileSink memorySink(QByteArray& to);

// Un puits dont les size premiers octets passent par edit, qui peut les allonger (un profil, un paquet XMP) ; edit rend
// vide pour refuser. Le reste suit, décalé d'autant
class HeadEditor {
public:
    HeadEditor(const img::FileSink& to, qsizetype size, std::function<QByteArray(const QByteArray&)> edit) : to_(to), size_(size), edit_(std::move(edit)) {}
    img::FileSink sink();
    bool finish() { return done_ || flush(); } // après la dernière écriture

private:
    bool flush();
    const img::FileSink& to_;
    qsizetype size_;
    std::function<QByteArray(const QByteArray&)> edit_;
    QByteArray head_;
    uint64_t shift_ = 0;
    bool done_ = false;
};

} // namespace filebands
