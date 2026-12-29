#pragma once

#include <QDialog>
#include <QSettings>

// La taille et la place d'une grande fenêtre de travail (Camera Raw, Point de fuite), retrouvées à l'ouverture suivante ; la
// première fois, sa taille d'origine (PhotoCraft #17012)
inline void keepWindowPlace(QDialog& dialog, const QString& key)
{
    dialog.restoreGeometry(QSettings().value(key).toByteArray());
    QObject::connect(&dialog, &QDialog::finished, &dialog, [&dialog, key] { QSettings().setValue(key, dialog.saveGeometry()); });
}
