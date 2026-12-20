// Paramètres propres à l’ouverture des fichiers d’appareil photo (par opposition au filtre).
#pragma once
#include "core/rawfile.h"
#include <QByteArray>
#include <QStringList>
#include <optional>
class QWidget;
class Session;

namespace rawio
{
struct Defaults {
    QString profile = QStringLiteral("prophoto-compat");
    img::RawDemosaic method = img::RawDemosaic::Ahd;
    int depth = 16, resolution = 300, sharpen = 0, amount = 1;
    bool cm = false, autoTone = false, interactive = true, readXmp = true, smart = false;
    static Defaults load();
    void save() const;
};
void preferences(QWidget* parent);
bool matches(const QString& path, const QByteArray& format, const QByteArray& data);
// En série, seule la première photo demande les réglages. Ne jamais partager les données du capteur.
struct Recipe {
    img::CameraRaw settings;
    img::RawCrop crop;
};
bool open(const QString& path, const QByteArray& bytes, img::Document& doc, QString& error, QStringList* notes, QWidget* parent,
          bool forceSmart = false, std::optional<Recipe>* series = nullptr);
bool edit(Session* session, QWidget* parent, QString& error);
} // namespace rawio
