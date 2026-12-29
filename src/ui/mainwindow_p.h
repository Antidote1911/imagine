// Déclarations internes communes aux commandes de la fenêtre principale.
#pragma once

#include "mainwindow.h"

class QMimeData;

namespace mainwindow {

// Formats d'enregistrement : le format d'Imagine garde les calques, les autres enregistrent l'image aplatie.
inline constexpr const char* kNativeSuffix = "imagine";
inline constexpr const char* kPathMime = "application/x-imagine-path";     // composants de tracé copiés

extern const QStringList kBuiltinWorkspaces;
QStringList deletedWorkspaces(); // les prédéfinis que l'utilisateur a supprimés
img::GlobalLight newDocumentLight();
Session* openedSession(img::Document doc, const QString& path);
void openHelpPage(); // celle d'En savoir plus
bool isOwnFile(const Session* s, const QString& path);
QString keptOriginal(const Session* s, const QString& path); // pourquoi ce fichier ne se remplace pas sans demander ; vide : il le peut
bool savesCopy(const Session* s, const QString& path, const imageio::WriteOptions& options);
std::vector<int> chosenComponents(const CanvasWidget* c, Tool tool);
bool clipboardHasImage(const QMimeData* data);
QImage copiedImage(); // celle du presse-papiers, ou de la dernière copie quand « Exporter le presse-papiers » est décoché
bool clipboardIsLayer(); // un seul calque de pixels ou de texte, copié entier dans Imagine
std::optional<QColor> opColor(const std::string& text);
QString nextLayerName(const img::Document& doc, const QString& base);

// Contenus de la boîte Remplir
namespace fillwith {
enum FillContents { Foreground, Background, Custom, ContentAware, Pattern, History, Black, Gray, White };
}

// Les réglages qui ont un calque de réglage : nom de Photoshop (nom du calque, sans le numéro) et boîte
struct AdjustmentLayerKind {
    img::Adjustment::Kind kind;
    const char* name;
    bool (*run)(QWidget*, Session*);
    const char* command; // sous layer.newAdjustmentLayer
};

const AdjustmentLayerKind* adjustmentLayerKind(img::Adjustment::Kind kind);
QString adjustmentLayerRefusal(const img::PixelFormat& f, img::Adjustment::Kind kind);
bool fillLayerAllowed(const Session* s);

} // namespace mainwindow
