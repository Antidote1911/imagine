// Ouvrir et enregistrer pour imagine-cli, avec les lecteurs et les écrivains du programme (src/ui/documentio.h) : les options
// d'export, les avertissements de photocraft-cli (ce que le fichier ne garde pas) et les refus de remplacer un fichier source.
#pragma once

#include "args.h"
#include "core/document.h"

#include <QDateTime>
#include <QSet>

#include <optional>
#include <utility>

namespace cli {

void print(const QString& line); // sortie standard
void complain(const QString& line); // sortie d'erreur

// Les avertissements « warning: … », chacun une fois par exécution
class Warnings {
public:
    void say(const QStringList& lines);
    bool seen(const QString& line) const { return seen_.contains(line); }
    QStringList fresh(const QStringList& lines); // ceux qui n'ont pas été dits, désormais retenus
private:
    QSet<QString> seen_;
};

struct PdfPages {
    double dpi = 300;
    int first = 0, last = 0; // à partir de 1 ; 0 : toutes
};
PdfPages pdfPages(const Args& args); // Error si --pdf-pages est refusé

img::Document open(const QString& path, QStringList& warnings, const PdfPages& pdf = {});
QStringList missingFontWarnings(const img::Document& doc);
// Le texte que son cadre coupe, avec le nom du calque (PhotoCraft #28290) ; vide : il tient
QString cutTextWarning(const img::Layer& layer);

// L'extension que lit le nom, celles que cette version écrit
QString suffixOf(const QString& path);
bool canWrite(const QString& suffix);
QString writeSuffix(const QString& path, const QString& format); // le format qu'écrira save
// Le format garde-t-il tout le document ? La règle d'Enregistrer sous (PhotoCraft save_as_keeps, #26060)
bool keepsAll(const img::Document& doc, const QString& path, const QString& format);
QString lossyNotice();
// Les images qu'un traitement ouvre dans un dossier, dans l'ordre de leurs noms
QStringList imagesIn(const QString& dir);
// Écrit doc (son format : format, sinon l'extension de path) d'un coup ; les dossiers qui manquent sont créés. Rend ce que
// le fichier ne garde pas, et l'avis d'un dossier non mis sur disque (PhotoCraft #5420), que folder reçoit à part s'il est donné
// Un fichier qu'une autre application change pendant ce temps garde sa version : Error. known : ce qu'était path à la lecture du
// document ; sinon, ce qu'il est au départ
using Stamp = std::optional<std::pair<qint64, QDateTime>>; // Session::fileStampOf
QStringList save(const img::Document& doc, const QString& path, const QString& format, const Args& args, QString* folder = nullptr, const Stamp& known = {});

// Le même fichier, quel que soit le chemin (relatif, lien symbolique ou physique)
bool sameFile(const QString& a, const QString& b);
// Où un fichier s'écrirait : ses dossiers existants résolus ; le même texte pour le même endroit
QString destination(const QString& path);
bool sameDestination(const QString& a, const QString& b);
void refuseOverwriting(const Args& args, const QString& input, const QString& output); // sauf --in-place

} // namespace cli
