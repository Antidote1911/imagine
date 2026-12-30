// Paramètres propres à l’ouverture des fichiers d’appareil photo (par opposition au filtre).
#pragma once
#include "core/rawfile.h"
#include <QByteArray>
#include <QList>
#include <QStringList>
#include <functional>
#include <optional>
#include <span>
class QWidget;
class Session;

namespace rawio
{
// Les réglages de départ d'une photo sans réglages à elle (PhotoCraft #17780) : ceux d'usine, le rendu de l'appareil photo
// (core/cameralook.h), ou un paramètre prédéfini importé d'un .xmp de Camera Raw ; pour toutes, ou pour un modèle d'appareil
struct DevelopPreset {
    QString name;
    img::CameraRaw settings;
};
struct CameraDefault {
    QString make, model, opening;
    bool is(const QString& a, const QString& b) const { return make == a && model == b; }
};
inline const QString kFactory = QStringLiteral("factory"), kCamera = QStringLiteral("camera"), kPreset = QStringLiteral("preset:"); // « preset: » puis le nom
struct Defaults {
    QString profile = QStringLiteral("prophoto-compat"); // un profil intégré, ou le chemin d'un profil installé RVB ou CMJN
    bool perceptual = false; // mode de rendu vers le CMJN : Perception, sinon Colorimétrie relative (PhotoCraft #17772)
    img::RawDemosaic method = img::RawDemosaic::Ahd;
    int depth = 16, resolution = 300, sharpen = 0, amount = 1;
    bool cm = false, autoTone = false, interactive = true, readXmp = true, smart = false;
    QString opening = kFactory;
    bool byCamera = false;
    QList<CameraDefault> cameras;
    QList<DevelopPreset> presets;
    const QString& openingFor(const QString& make, const QString& model) const;
    const QString& openingFor(std::span<const uint8_t> bytes) const; // d'après la photo elle-même
    // Lit un .xmp ; du même nom, il remplace l'ancien. Rend la raison d'un refus
    QString importPreset(const QString& path);
    void removePreset(const QString& name); // ce qui le désignait revient aux réglages d'usine
    static Defaults load();
    void save() const;
};
struct OpenCamera { // l'appareil d'une photo RAW ouverte
    QString make, model;
    QStringList serials;
    QString name() const;
};
QList<OpenCamera> openCameras(const QList<Session*>& sessions);
void preferences(QWidget* parent, const QList<OpenCamera>& cameras = {});
bool matches(const QString& path, const QByteArray& format, const QByteArray& data);
// Le fichier est une photo RAW d'après tout son contenu, quel que soit son suffixe
bool isRawFile(const QString& path);
// En série, seule la première photo demande les réglages. Ne jamais partager les données du capteur.
struct Recipe {
    img::CameraRaw settings;
    img::RawCrop crop;
};
// Les étapes de open, que la fenêtre de plusieurs photos reprend une à une : l'image lue sans réglage (ProPhoto, 16 bits) ;
// ses réglages de départ, ceux du fichier .xmp associé (sauf sans sidecar) ou des Paramètres RAW par défaut, pixels n'étant
// demandée que pour les tonalités automatiques ; la netteté de sortie ; le cadrage et le développement
// curve : la courbe des tons de ce rendu, que developInto et CameraRawDialog::opening doivent connaître
// cameraLook : demande le rendu de l'appareil photo ; s'il n'est pas possible, notes le dit et la photo garde celui d'usine
bool decode(std::span<const uint8_t> bytes, img::RawDemosaic method, double dpi, img::Document& doc, QString& error, img::RawCurve& curve, bool cameraLook = false,
            QStringList* notes = nullptr);
bool decode(std::span<const uint8_t> bytes, const Defaults& defaults, double dpi, img::Document& doc, QString& error, img::RawCurve& curve, QStringList* notes = nullptr);
// Le JPEG de l'appareil, à la place des données du capteur que decode n'a pas lues : une image ordinaire, sans développement, et
// la raison dans notes. Faux si le fichier n'en a pas, ou si c'est un DNG abîmé, dont la vignette cacherait l'état (PhotoCraft)
bool openPreview(std::span<const uint8_t> bytes, double dpi, img::Document& doc, QStringList* notes);
Recipe startingRecipe(const QString& path, std::span<const uint8_t> bytes, const std::function<const img::Document*()>& pixels, const Defaults& defaults, bool sidecar,
                      QStringList* notes = nullptr);
void outputSharpening(const Defaults& defaults, img::CameraRaw& settings);
void developInto(img::Document& doc, const Recipe& recipe, const img::RawCurve& curve, float scale = 1); // scale : une image réduite, dont les rayons suivent
bool open(const QString& path, const QByteArray& bytes, img::Document& doc, QString& error, QStringList* notes, QWidget* parent,
          bool forceSmart = false, std::optional<Recipe>* series = nullptr);
// Lus hors du fil de la fenêtre parent, qui répond et dont la boîte Annuler laisse error vide : les octets du fichier ; la photo
// et ses informations
bool readAside(const QString& path, QByteArray& bytes, QString& error, QWidget* parent);
bool openFile(const QString& path, img::Document& doc, QString& error, QStringList* notes, QWidget* parent, std::optional<Recipe>* series = nullptr);
bool edit(Session* session, QWidget* parent, QString& error);
} // namespace rawio
