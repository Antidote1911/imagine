// Préférences d'Imagine (Edition › Préférences), enregistrées dans les réglages de l'application. La boîte de
// dialogue a les pages de Photoshop, dans le même ordre ; les réglages pas encore faits sont grisés.
#pragma once

#include "core/geometry.h"
#include "core/responsecurve.h"

#include <functional>
#include <QRect>
#include <QList>
#include <QString>
#include <QColor>
#include <QStringList>
#include <QVariantMap>

#include <array>
#include <utility>

class QPainter;
class QWidget;

struct Preferences {
    // Général
    bool dockFloatingWindows = true; // une fenêtre flottante glissée sur la barre d'onglets s'y ancre
    bool largeTabs = true; // « Grands onglets » des documents
    bool narrowOptions = false; // « Activer la barre d'options étroite »
    bool doNotAppendCopy = false; // Enregistrer une copie propose le nom d'origine, sans « copie »
    bool resetOnQuit = false; // « Réinitialiser les préférences à la fermeture » : pour ce lancement, jamais enregistré
    bool legacyNewDocument = false; // l'ancienne boîte Nouveau (PhotoCraft #25926)
    bool autoUpdateDocuments = false; // « Mettre à jour automatiquement les documents ouverts » (diskwatch.h)
    bool autoShowHome = true; // au lancement et après la fermeture du dernier document
    bool shiftKeyForTools = true; // « Utiliser Maj pour changer d'outil »
    bool resizeImageDuringPlace = true;
    bool exportClipboard = true; // « Exporter le presse-papiers » : les pixels copiés se collent aussi ailleurs que dans Imagine
    bool alwaysCreateSmartObjectsWhenPlacing = true;
    bool skipTransformWhenPlacing = false;
    bool createNewLayerWhenBrushing = false;
    int hudColorPicker = 0; // « Sélecteur de couleurs HUD » : ColorHud::Shape
    // « Interpolation de l'image » (PhotoCraft general.imageInterpolation) : la méthode de départ des commandes qui
    // rééchantillonnent. Rang dans kInterpolations ; la liste, elle, finit par Automatique (PhotoCraft #25919)
    static constexpr std::array<img::Resample, 6> kInterpolations{img::Resample::BicubicAutomatic, img::Resample::Nearest, img::Resample::Bilinear,
                                                                  img::Resample::Bicubic, img::Resample::BicubicSmoother, img::Resample::BicubicSharper};
    int imageInterpolation = 0;
    img::Resample interpolation() const { return kInterpolations[static_cast<size_t>(imageInterpolation)]; }
    // Espace de travail : « Réduire automatiquement les panneaux d'icônes » (désactivé, comme Photoshop et PhotoCraft)
    bool autoCollapseIconPanels = false;
    bool autoShowHiddenPanels = true; // au bord de la fenêtre ou de l'écran, panneaux masqués par Tab ou le plein écran
    bool openAsTabs = true; // « Ouvrir les documents sous forme d'onglets » ; sinon chacun s'ouvre dans sa fenêtre flottante
    // Outils
    bool showTooltips = true;
    bool touchGestures = true, trackpadPinch = true, trackpadRotate = false;
    bool springTools = true; // un raccourci d'outil maintenu est temporaire
    int springTimingMs = 200;
    bool wheelZooms = false; // « Zoom avec la molette de défilement »
    bool animatedZoom = true;          // « Zoom animé »
    bool flickPanning = true;          // la vue lâchée en mouvement avec la Main continue de glisser
    bool overscroll = false;           // « Défilement au-delà des bords » : une image entière se déplace aussi dans la vue
    bool zoomResizesWindows = false;   // « Le zoom redimensionne les fenêtres »
    // « Afficher les valeurs de transformation » : 0 jamais, sinon le coin du pointeur, 1 haut gauche, 2 haut droite,
    // 3 bas gauche, 4 bas droite (PhotoCraft #18999)
    int transformationValues = 2;
    bool vectorsOnPixels = true;     // plumes, formes et transformation d'une forme ou d'un tracé, sur les pixels entiers (PhotoCraft #5751)
    bool showReferencePoint = false; // transformation manuelle : le point de référence est montré
    bool toolGroupsOnHover = true; // « Afficher les groupes d’outils au survol dans la barre d’outils »
    bool bundleNudges = true;
    int nudgeBundlePauseMs = 5000;
    bool arrowsRotateTip = true;       // ← et → tournent la pointe de la forme
    bool hudVariesHardness = true;     // Alt + clic droit glissé : le mouvement vertical règle la dureté d'une forme ronde, sinon l'opacité
    bool hudKeepsOpacity = false;      // … et il ne change jamais l'opacité
    bool tabletPressure = true;        // stylet : pression, inclinaison et rotation ; sinon il peint comme une souris
    img::ResponseCurve pressureCurve;  // réponse à la pression, avant toute forme
    bool eraserTipFromBrush = false;   // le bout gomme du stylet garde la pointe de l'outil actif
    bool zoomClickedToCenter = false;  // « Zoomer sur le point cliqué »
    // Modules externes : « Dossier de modules externes supplémentaires » (les *.wasm qu'il contient)
    bool extraPluginsOn = false;
    bool galleryMenus = false; // Modules externes › Afficher tous les groupes et noms de la Galerie de filtres
    bool generatorEnabled = false; // Modules externes › Activer le générateur (Fichier › Automatisation › Modules externes Generator › Fichiers d'image)
    QString extraPluginsFolder;
    // Journal de l'historique (PhotoCraft, historyLog) : une ligne par état, dans les métadonnées du document (0), dans un
    // fichier texte (1) ou dans les deux (2) ; détail : 0 les
    // sessions seulement (documents créés, ouverts, fermés), 1 concis, 2 détaillé (avec la commande)
    bool historyLog = false;
    int historyLogTo = 1;
    QString historyLogFile;
    int historyLogDetail = 0; // Sessions seulement au départ (PhotoCraft #25939)
    // Gestion des fichiers
    int recentFiles = 20; // « La liste des fichiers récents contient »
    // Dossier des tables 3D (PhotoCraft, fileHandling.lutFolder) : ses .cube, .3dl et .look sont dans la liste de
    // Correspondance de couleurs
    QString lutFolder;
    // Lecture des PDF (PhotoCraft) : résolution en ppp, première et dernière page (0 : toutes)
    double pdfDpi = 300;
    int pdfFirstPage = 0, pdfLastPage = 0;
    // Écriture des PSD et PSB : 0 toujours, 1 jamais, 2 demander (PhotoCraft n'a pas de question : comme toujours)
    int imagePreviews = 0, maximizePsd = 0;
    bool backgroundSave = true; // un long enregistrement se fait dans un autre fil ; sinon la fenêtre l'attend
    bool lowercaseExtension = true; // Extension de fichier : Minuscules, sinon Majuscules
    // « Ignorer les métadonnées de rotation » : un JPEG, un PNG et un WebP fixe s'ouvrent tels que leurs pixels sont rangés
    bool ignoreRotation = false;
    bool ignoreExifProfile = false; // une photo sans profil dite sRVB par ses données EXIF s'ouvre dans l'espace de travail (PhotoCraft #204)
    bool exrAcesCg = false; // un OpenEXR sans profil s'ouvre en ACEScg, sinon en sRVB linéaire (PhotoCraft #4908)
    // Copies de secours (recovery.h) : intervalles et valeurs de départ de PhotoCraft. Un autre nombre de minutes prend le
    // choix le plus proche, le plus grand à égalité
    static constexpr std::array<int, 5> kRecoveryMinutes{5, 10, 15, 30, 60};
    static int nearestRecoveryMinutes(int minutes);
    bool autoRecovery = true;
    int recoveryMinutes = 10;
    bool recoverOnLaunch = true;
    // Exportation : exportation rapide (valeurs par défaut de PhotoCraft)
    int quickFormat = 0; // 0 PNG, 1 JPG, 2 GIF, 3 SVG, 4 WebP, 5 OpenEXR
    bool quickTransparency = true;
    bool quickSmaller = false;
    int quickQuality = 85;
    bool quickWebpLossless = true;
    int quickWebpQuality = 85;
    bool quickAskLocation = true; // sinon : un dossier « nom-assets » à côté du document
    bool quickCopyright = false;  // métadonnées « Copyright et coordonnées »
    bool quickSrgb = true;
    QString quickSuffix() const
    {
        switch (quickFormat) {
        case 1: return QStringLiteral("jpg");
        case 2: return QStringLiteral("gif");
        case 3: return QStringLiteral("svg");
        case 4: return QStringLiteral("webp");
        case 5: return QStringLiteral("exr");
        default: return QStringLiteral("png");
        }
    }
    // Disques de travail (PhotoCraft scratchDisks ; ScratchDisk) : le premier coché sert, puis le suivant s'il refuse. kSystemTemp nomme le dossier temporaire
    // du système ; limite du fichier d'échange de chaque disque en Mo, 0 sans limite
    static inline const QString kSystemTemp = QStringLiteral("(system temp)");
    struct ScratchFolder {
        QString path;
        bool on = true;
        bool operator==(const ScratchFolder&) const = default;
    };
    QList<ScratchFolder> scratchFolders{{kSystemTemp, true}};
    int scratchLimitMb = 0;
    // Performances
    int memoryPercent = 70; // part de la mémoire de l'ordinateur au-delà de laquelle d'anciens états d'historique passent sur le disque
    int historyStates = 50;
    int cacheLevels = 4;
    static constexpr std::array<int, 4> kCacheTileSizes{128, 132, 1024, 1028};
    int cacheTileSize = 1028; // en milliers d'octets, comme dans Photoshop (voir GlView::pageTiles) ; au prochain lancement
    bool useGpu = true; // prend effet au prochain lancement
    bool lowLatency = false; // dessin sans attendre l'écran ; au prochain lancement (PhotoCraft #1343)
    bool crashReports = false;
    // Interface : langue « fr » ou « en » (prend effet au prochain lancement)
    QString language;
    // Échelle de l'interface en pour cent, à la place de celle de l'écran (0) ; au prochain lancement (PhotoCraft #611, #2678)
    static constexpr std::array<int, 17> kUiScales{0, 75, 80, 85, 90, 95, 100, 105, 110, 115, 120, 125, 150, 175, 200, 250, 300};
    int uiScale = 0;
    static void applyUiScale(int percent); // avant QApplication
    bool showHomeRecentFiles = true;
    bool dynamicColorSliders = true; // pistes du panneau Couleur (PhotoCraft #2531)
    bool systemTitleBar = false; // cadre et boutons du système ; au prochain lancement (PhotoCraft #1271)
    bool showFileNameInTitle = true; // PhotoCraft #5037
    bool showMenuColors = true; // couleurs données par Édition › Menus (PhotoCraft #25065)
    bool channelsInColor = false; // « Afficher les couches en couleur »
    bool outlineLayerDrags = false; // un calque glissé ne montre que son contour (PhotoCraft #484)
    bool simplifiedLayerMenus = true; // menus du panneau Calques raccourcis pour un simple calque de pixels (PhotoCraft #25952)
    // Transparence et couleurs non imprimables : le damier (taille : aucune, petite, moyenne, grande ; couleurs : les
    // huit paires de Photoshop, puis personnalisées)
    static constexpr int kCustomCheckerColors = 8;
    int checkerSize = 2, checkerColors = 0;
    QColor checkerLight{255, 255, 255}, checkerDark{204, 204, 204}; // personnalisées
    // Curseurs : la corde entre le pinceau en retard et le pointeur, avec le Lissage (cachée au départ, PhotoCraft #16828)
    bool showBrushLeash = false;
    QColor brushLeashColor{255, 74, 255};
    // Curseurs de peinture (0 Standard, 1 Précis, 2 Pointe normale, 3 Pointe pleine taille), contour de la pointe (0 Fin,
    // 1 Normal, 2 Gras, 3 Très gras), autres curseurs (0 Standard, 1 Précis) : valeurs de départ de PhotoCraft (prefs.rs)
    int paintingCursor = 2;
    int brushTipOutline = 2;
    bool showCrosshairInBrushTip = false;
    bool showOnlyCrosshairWhilePainting = false;
    bool noCursorWhilePainting = false;
    bool brushResultPreview = true; // le résultat du prochain clic, montré sous la pointe
    int otherCursors = 0;
    QColor brushPreviewColor{255, 0, 0}; // la forme montrée pendant son redimensionnement (Alt + clic droit)
    QColor gamutColor{153, 153, 153}; // Affichage › Couleurs non imprimables
    int gamutOpacity = 100;
    // Repères, grille et tranches (valeurs par défaut de PhotoCraft) ; style : 0 lignes, 1 tirets (grille : 2 points)
    QColor guideColor{74, 255, 255};
    int guideStyle = 0;
    QColor artboardGuideColor{74, 132, 255}; // ceux du plan de travail actif (PhotoCraft #8650)
    int artboardGuideStyle = 0;
    bool inactiveArtboardGuides = false; // montrer aussi ceux des autres plans
    QColor gridColor{130, 130, 130};
    int gridStyle = 0;
    double gridEvery = 2; // dans gridUnit
    int gridUnit = 2;      // 0 pixels, 1 pouces, 2 cm, 3 mm, 4 points, 5 picas, 6 pourcentage
    int subdivisions = 4;
    int rulerUnit = 0; // unité des règles, mêmes valeurs que gridUnit
    int typeUnit = 0; // 0 points, 1 pixels, 2 millimètres
    double columnWidth = 180, columnGutter = 12; // en points, pour les tailles d'image et de zone de travail
    int columnWidthUnit = 4, columnGutterUnit = 4; // unité où la page les montre (1 pouces à 5 picas, comme gridUnit)
    bool traditionalPoints = false; // Taille Point/Pica : 72,27 points par pouce au lieu de 72
    static constexpr double kTraditionalPoints = 72.27;
    double printResolution = 300; // préréglages d'impression, dans l'unité qui suit
    bool printResolutionPerCm = false; // pixels par centimètre au lieu de pixels par pouce (PhotoCraft #26007)
    bool screenResolutionPerCm = false;
    double printPpi() const { return printResolutionPerCm ? printResolution * 2.54 : printResolution; }
    double screenPpi() const { return screenResolutionPerCm ? screenResolution * 2.54 : screenResolution; }
    double screenResolution = 72; // préréglages écran et Affichage › Taille d'impression
    QColor sliceColor{74, 132, 255};
    QColor smartGuideColor{255, 74, 255}; // Repères commentés
    bool showSliceNumbers = true;
    // Limites du calque au survol (PhotoCraft #18994) : couleur du contour, largeur enregistrée (0,5 à 3 px ; le contour
    // est toujours tracé sur 1 px) et couleur de la ligne survolée du panneau Calques
    // Notifications (PhotoCraft #17389, #17390) : le mode silencieux éteint les info-bulles enrichies sans changer leur réglage
    bool quietMode = false;
    bool richTooltips = true;
    bool richTooltipsOn() const { return richTooltips && !quietMode; }
    QColor hoverLineColor{74, 132, 255};
    double hoverLineWidth = 1;
    QColor hoverPanelColor{74, 132, 255};
    // Tracé (PhotoCraft #18995) : les Options de tracé de l'engrenage des outils de tracé, un seul réglage (copiés de
    // l'état des outils à l'ouverture, rendus après) ; Couleur des commandes : 0 Classique, 1 Par défaut, puis les
    // couleurs de sa liste, gardée seulement (rien ne la dessine encore, comme dans PhotoCraft)
    QColor pathColor;
    double pathWidth = 1;
    int controlColor = 1;
    // Couleur autour de l'image : 0 par défaut, 1 noir, 2 à 4 gris foncé, moyen, clair, 5 personnalisée ; une par mode
    // d'écran (standard, plein écran avec menus, plein écran), et une pour les documents à plans de travail
    std::array<int, 4> pasteboard{0, 0, 1, 0};
    std::array<QColor, 4> pasteboardCustom{QColor(0x60, 0x90, 0xc0), QColor(40, 40, 40), QColor(40, 40, 40), QColor(40, 40, 40)};
    QColor pasteboardColor(int slot) const;
    // « Bordure » du document, une par case de pasteboard (PhotoCraft #25948) : 0 ombre portée, 1 ligne, 2 sans
    std::array<int, 4> canvasBorder{0, 0, 2, 1};
    // Pas de la grille en pixels d'un document de dpi pixels par pouce (pourcentage : du côté extent)
    double gridPixels(double extent, double dpi = 72) const;
    // Texte (valeurs de départ de PhotoCraft)
    bool textAutoSize = true;     // corps d'un nouveau texte d'après le zoom
    bool textEscCommits = true;   // Échap valide le texte
    bool textPlaceholder = true;  // un nouveau calque de texte commence par un texte de substitution
    bool textAutoLists = true;    // convertir les préfixes de liste à la saisie
    bool textSpelling = true;     // souligner les mots mal orthographiés pendant la saisie
    int recentFonts = 10;         // « Nombre de polices récentes à afficher », en tête du menu des polices ; 0 : aucune
    bool textAlternates = false;  // volet des variantes de glyphe d'un caractère sélectionné
    // Pixels du document dans une unité (mêmes valeurs que gridUnit)
    static double unitPixels(int unit, double extent, double dpi);
    // Points par pouce des mesures (règles, tailles, repères), des dernières préférences lues ou enregistrées ; le corps
    // du texte reste à 72
    static double pointsPerInch();
    // Taille des colonnes des mêmes préférences, en points : largeur et gouttière
    static std::pair<double, double> columns();

    static QStringList unitNames();
    static int unitDecimals(int unit);

    static Preferences load();
    void save() const;
    QVariantMap values() const; // chaque réglage, sous sa clé
    // Les réglages tels que lus ou enregistrés la dernière fois ; ils ne comptent pas dans la comparaison
    struct Stored : QVariantMap {
        using QVariantMap::operator=;
        bool operator==(const Stored&) const { return true; }
    };
    mutable Stored stored;
    bool operator==(const Preferences&) const = default;
};

// Le damier de transparence de la vue et des vignettes, suivant les préférences appliquées
struct Checkerboard {
    int cell = 8; // côté d'une case, en pixels d'écran ; 0 : pas de damier, la transparence est blanche
    QColor light{255, 255, 255}, dark{204, 204, 204};
    bool operator==(const Checkerboard&) const = default;
    static Checkerboard from(const Preferences& prefs);
    static Checkerboard current;
    // Remplit r, la première case (claire) à son coin ; cases de side pixels
    void paint(QPainter& p, const QRect& r, int side = 6) const;
};

// Identifiants des commandes Edition › Préférences, dans l'ordre des pages.
QStringList preferencePageIds();
// Ouvre la boîte à la page demandée ; vrai si l'utilisateur a validé (prefs contient alors les réglages).
// largeTabs : suit « Grands onglets » tant que la boîte est ouverte (PhotoCraft #26017)
bool askPreferences(QWidget* parent, Preferences& prefs, int page, const std::function<void(bool)>& largeTabs = {},
                    const std::function<void(const Preferences&)>& checker = {}, // le damier choisi, montré tout de suite
                    const std::function<void()>& workspacesRestored = {}); // les espaces prédéfinis supprimés viennent de revenir
// La seule liste des disques de travail, ouverte par Ctrl+Alt au lancement (PhotoCraft #25984) ; vrai si elle a changé
bool askScratchDisks(QWidget* parent, Preferences& prefs);
// Général › Réinitialiser toutes les boîtes d'avertissement : les « Ne plus afficher » cochés sont oubliés
void resetWarningDialogs();
// Au lancement ou à la fermeture, réinitialise les préférences en gardant les fichiers récents, les bibliothèques
// et ce que l'utilisateur a créé. Faux si l'enregistrement a échoué (PhotoCraft #25928, #29434).
bool resetSavedSettings();
