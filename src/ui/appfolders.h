// Où le programme garde ses réglages et ses données : les dossiers du système, ou un dossier à côté du programme (mode portable)
#pragma once

#include <QStandardPaths>
#include <QString>

namespace appfolders {

struct Place {
    QString dir;     // le dossier du mode portable ; vide : les dossiers du système
    QString refused; // le dossier demandé, qu'on n'a pas pu écrire
};
// « portable.txt » ou « Imagine.portable » à côté du programme : tout va dans « ImagineData », au même endroit (PhotoCraft #228)
Place resolve(const QString& programDir);
QString programDir(const char* argv0); // avant QApplication

// À appeler avant le premier QSettings
void use(const QString& dir);
// QStandardPaths::writableLocation, dans le dossier portable s'il y en a un
QString writable(QStandardPaths::StandardLocation where);

} // namespace appfolders
