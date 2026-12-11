// Préférences d'Imagine (Edition › Préférences), enregistrées dans les réglages de l'application. La boîte de
// dialogue a les pages de Photoshop, dans le même ordre ; les réglages pas encore faits sont grisés.
#pragma once

#include <QString>
#include <QColor>
#include <QStringList>

class QWidget;

struct Preferences {
    // Général
    bool resetOnQuit = false; // « Réinitialiser les préférences à la fermeture »
    // Espace de travail : « Réduire automatiquement les panneaux d'icônes » (désactivé, comme Photoshop et PhotoCraft)
    bool autoCollapseIconPanels = false;
    // Outils
    bool showTooltips = true;
    bool wheelZooms = false; // « Zoom avec la molette de défilement »
    bool animatedZoom = true;          // « Zoom animé »
    bool zoomResizesWindows = false;   // « Le zoom redimensionne les fenêtres »
    bool zoomClickedToCenter = false;  // « Zoomer sur le point cliqué »
    // Modules externes : « Dossier de modules externes supplémentaires » (les *.wasm qu'il contient)
    bool extraPluginsOn = false;
    QString extraPluginsFolder;
    // Gestion des fichiers
    int recentFiles = 20; // « La liste des fichiers récents contient »
    // Exportation : exportation rapide (valeurs par défaut de PhotoCraft)
    int quickFormat = 0; // 0 PNG, 1 JPG, 2 GIF
    bool quickTransparency = true;
    bool quickSmaller = false;
    int quickQuality = 85;
    bool quickAskLocation = true; // sinon : un dossier « nom-assets » à côté du document
    bool quickCopyright = true;   // métadonnées « Copyright et coordonnées »
    bool quickSrgb = true;
    QString quickSuffix() const { return quickFormat == 1 ? QStringLiteral("jpg") : quickFormat == 2 ? QStringLiteral("gif") : QStringLiteral("png"); }
    // Performances
    int historyStates = 50;
    bool useGpu = true; // prend effet au prochain lancement
    // Interface : langue « fr » ou « en » (prend effet au prochain lancement)
    QString language;
    // Repères, grille et tranches (valeurs par défaut de Photoshop) ; style : 0 lignes, 1 tirets (grille : 2 points)
    QColor guideColor{74, 255, 255};
    int guideStyle = 0;
    QColor gridColor{140, 140, 140};
    int gridStyle = 0;
    double gridEvery = 25; // dans gridUnit
    int gridUnit = 3;      // 0 pixels, 1 pouces, 2 cm, 3 mm, 4 points, 5 picas, 6 pourcentage
    int subdivisions = 4;
    QColor sliceColor{56, 181, 255};
    QColor smartGuideColor{255, 0, 255}; // Repères commentés : magenta, comme Photoshop
    bool showSliceNumbers = true;
    // Pas de la grille en pixels du document (72 ppi : Imagine n'a pas de résolution ; pourcentage du côté extent)
    double gridPixels(double extent) const;

    static Preferences load();
    void save() const;
    bool operator==(const Preferences&) const = default;
};

// Identifiants des commandes Edition › Préférences, dans l'ordre des pages.
QStringList preferencePageIds();
// Ouvre la boîte à la page demandée ; vrai si l'utilisateur a validé (prefs contient alors les réglages).
bool askPreferences(QWidget* parent, Preferences& prefs, int page);
