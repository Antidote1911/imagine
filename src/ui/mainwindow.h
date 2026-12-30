// Fenêtre principale, organisée comme celle de Photoshop : menus, barre d'options, barre d'outils,
// documents en onglets et panneaux de l'espace de travail « Les indispensables ».
#pragma once

#include "core/channels.h"
#include "core/channelshortcuts.h"
#include "core/colormanage.h"
#include "core/measure.h"
#include "core/lutexport.h"
#include "pathdialogs.h"
#include "pathspanel.h"
#include "core/actions.h"
#include "core/psd/atn.h"
#include "core/adjust.h"
#include "filterdialogs.h"
#include "panelicons.h"
#include "preferences.h"
#include "toolstate.h"
#include "viewextras.h"
#include "core/effects.h"
#include "core/filterlayer.h"
#include "core/imagefile.h"
#include "fileexport.h"

#include <array>
#include <QHash>
#include <QSet>
#include <QElapsedTimer>
#include "documentarea.h"

#include <QMainWindow>

#include <QMap>
#include <QMessageBox>
#include <QPointer>

#include "smartlink.h"
#include "core/stack.h"
#include "core/textstyles.h"
#include "typetaskbar.h"

#include <optional>
#include <functional>
#include <QColor>
#include <QStringList>
#include <climits>

#include <functional>
#include <memory>

namespace imageio {
struct WriteOptions;
}
namespace rawio {
struct Recipe;
}
namespace updater {
struct Release;
}
class FindReplaceDialog;
namespace ads {
class CDockManager;
class CDockWidget;
class CDockAreaWidget;
class CFloatingDockContainer;
} // namespace ads

namespace kys {
struct Set;
struct LiveSet;
}
struct ShortcutEntry;
struct PendingPlace;
struct PanelCommand;
class CanvasWidget;
class ColorPickerDialog;
class ColorPanel;
class HistoryPanel;
class HomeScreen;
class InfoPanel;
class NavigatorPanel;
class HistogramPanel;
class GradientPicker;
class LayersPanel;
class OptionsBar;
class QAction;
class QMenu;
class QMenuBar;
class TitleBar;
class NotesPanel;
class TimelinePanel;
class LayerCompsPanel;
class ActionsPanel;
struct BatchSettings;
struct BatchReport;
struct ImageProcessorSettings;
class TextStylesPanel;
class QLabel;
class QRubberBand;
class QStackedWidget;
class QTabWidget;
class QToolButton;
class Session;
class ToolBox;

namespace mergehdr {
struct Settings;
}

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

    bool splitChannels(); // menu du panneau Couches
    void mergeChannels();
    CanvasWidget* newDocument(int width, int height, bool whiteBackground, const QColor& background = Qt::white, double resolution = 0); // 0 : celle par défaut
    // upright : redressé même avec « Ignorer les métadonnées de rotation » (contenu d'un objet dynamique lié)
    bool openFile(const QString& path, const QString& format = {}, bool upright = false, const rawio::Recipe* recipe = nullptr); // recipe : une photo RAW, sans boîte
    QStringList openFiles(const QStringList& paths); // ceux qui se sont ouverts
    bool showIfOpen(const QString& path); // l'onglet du document de ce fichier, s'il est ouvert
    void offerPhotoshopShortcuts(const std::function<kys::LiveSet()>& find);
    // Fichier › Assemblage : un dossier « nom » dans dir, avec le document et un dossier Links (fichiers liés)
    bool packageTo(CanvasWidget* canvas, const QString& dir, bool replace = false);
    // Fichier › Scripts › Chargement des fichiers dans une pile : un calque par fichier, le premier en haut
    // align : « Tenter d'aligner automatiquement les images sources »
    CanvasWidget* loadFilesIntoStack(const QStringList& paths, bool smartObject = false, std::optional<img::StackStat> stat = {}, bool align = false);
    // Edition › Alignement automatique et Fusion automatique des calques : la boîte, puis le résultat ou sa raison
    void autoAlignLayers();
    void autoBlendLayers();
    // Fichier › Automatisation › Photomerge, dans un nouveau document ; nullptr et error rempli en cas d'échec
    CanvasWidget* photomerge(const struct PhotomergeChoice& choice, QString& error, QString* warning = nullptr);
    // Fichier › Automatisation › Fusion HDR Pro : les sources lues, puis leurs IL d'après l'EXIF (manual : ceux donnés,
    // un par source ; sinon estimés sur les pixels s'il en manque), la fusion et le nouveau document
    struct HdrSourceImage {
        QString path, name;
        int width = 0, height = 0;
        std::vector<std::array<float, 4>> px;
        std::optional<double> exifEv;
        double brightness = 0;
        QImage preview;
    };
    bool loadHdrSources(const QStringList& paths, std::vector<HdrSourceImage>& out, QString& error);
    CanvasWidget* mergeToHdr(std::vector<HdrSourceImage> sources, bool align, const std::optional<std::vector<double>>& manual,
                             const struct mergehdr::Settings& settings, QString& error, bool interactive = false);
    void mergeToHdrPro(); // les trois boîtes
    QStringList mergeHdrPaths_; // tests : la liste de la première boîte, sans la montrer
    std::optional<std::vector<double>> mergeHdrEvs_; // tests : les IL de la deuxième boîte
    // statistics : la boîte « Statistiques de l'image » (le mode d'empilement en plus)
    void loadFilesIntoStackDialog(bool statistics = false);
    // Fichier › Scripts › Statistiques : la pile réduite à un calque par la statistique choisie (index dans l'ordre
    // du menu Mode d'empilement : Entropie, Aplatissement, Maximum, Moyenne, Médiane…)
    CanvasWidget* imageStatistics(const QStringList& paths, int mode, bool align = false);
    // Les fichiers d'un autre lancement du programme : la fenêtre passe devant et les ouvre, une fois la boîte ou l'action en cours finie
    void openFromLaunch(const QStringList& files);
    // Fichier › Automatisation › Traitement par lots… ; rend le nombre de documents traités ; errors reçoit les erreurs
    int runBatch(const BatchSettings& settings, QStringList* errors = nullptr, bool interactive = false, BatchReport* report = nullptr);
    // Objets dynamiques (smartobjects.cpp)
    bool convertToSmartObject(); // faux : rien n'a été converti
    // Calque › Convertir en maquette, et la boîte Paramètres de la maquette de son filtre dynamique (smartobjects.cpp)
    void convertToMockup();
    bool mockupSettings(int layer, int index);
    // Enregistrer une maquette hors du format d'Imagine par-dessus le fichier du document : refusé, avec le message
    bool refuseMockupExport(const Session* s, const QString& path, QString* failure = nullptr);
    void newSmartObjectViaCopy();
    void editSmartContents();
    bool commitSmartContents(CanvasWidget* canvas, QString* failure = nullptr);
    bool keepsFile(const QString& path); // le contenu d'un objet dynamique ne s'écrit pas là : le dit, vrai
    bool replaceSmartContents(const QString& path = {}); // ces quatre commandes : vrai si le document ou le fichier est écrit
    bool exportSmartContents(const QString& path = {});
    void convertSmartToLayers();
    void resetSmartTransform();
    void setSmartInterpolation(img::Resample method);
    void setSmartStackMode(int mode); // -1 : sans
    bool refusesPlacing(const Session* s); // sans calques où importer : le dit
    void placeFile(bool linked, const QString& path = {}); // path : sans boîte de choix (tests)
    void placeFiles(const QStringList& paths); // Importer et incorporer, dans l'ordre de la boîte
    void openAsSmartObject(const QString& path = {}); // vide : ceux que choisit la boîte
    void updateLinkedContent(bool all);
    bool relinkSmartObject(const QString& path = {});
    void embedLinked(bool all);
    bool convertToLinked(const QString& path = {});
    void reportSkippedFilters(const Session* s, uint64_t contents);
    static QString linkedFileName(const QString& layer, const QString& contents); // nom proposé par Convertir en objet lié
    void revealLinkedFile();
    // Les objets dynamiques liés à path, dans les documents ouverts (sauf except), reprennent le contenu du fichier
    void refreshLinked(const QString& path, Session* except = nullptr);
    std::shared_ptr<const img::Document> readContents(const QString& path, QString* why = nullptr, bool* cancelled = nullptr, bool whole = false); // cancelled : comme readDocument
    // Fait work, qui ne touche pas à l'interface, dans un autre fil ; une boîte label paraît si c'est long, et l'arrête. Faux :
    // annulé (cancelled), ou la mémoire a manqué et error le dit
    bool awaitAside(const QString& label, const std::function<void()>& work, bool& cancelled, QString& error);
    // Son attente : jusqu'à ended(), qui attend un instant ; Annuler pose stop
    void waitWithBox(const QString& label, const std::function<bool()>& ended, std::atomic<bool>& stop);
    // Session::editLayers, dont edit travaille dans un autre fil sur une copie du document ; faux aussi, avec un message, si l'attente
    // est annulée ou si le document a changé entre-temps. edit ne touche qu'aux calques
    // behind : le document peut ne pas être devant ; y dit ce qui a manqué, sans message pour Changed
    enum class Aside { Done, Changed, Cancelled };
    bool editLayersAside(Session* s, const QString& waiting, const std::function<bool(img::Document&)>& edit, const QString& label, Aside* behind = nullptr);
    // Processeur d'images › Exécuter l'action : l'action choisie, jouée sur une image
    std::function<bool(img::Document&, QString&)> processorAction(const ImageProcessorSettings& settings);
    // Filtres dynamiques (smartfilters.cpp)
    bool filterTakesText(const QString& id) const; // un filtre choisi sur un calque de texte : proposer de le pixelliser
    bool prepareTextFilter(const QString& id);     // pose la question ; faux : annulé
    bool refusesEmptyLayer(const QString& command); // réglage ou filtre refusé, avec un message, sur un calque de pixels vide
    bool smartFilterAllowed(const QString& id) const; // la commande du menu Filtre peut devenir un filtre dynamique
    void editSmartFilter(int layer, int index);       // double clic : la boîte du filtre, avec ses réglages
    void triggerByKey(QAction* a); // une commande lancée par son raccourci
    bool smartFilterBlendingOptions(int layer, int index); // index −1 : le filtre du haut
    void setSmartFilterVisible(int layer, int index, bool visible); // index −1 : tous les filtres
    void deleteSmartFilter(int layer, int index);
    void resolveSmartFilters(Session* s); // filtres lus dans un fichier : leur calcul reconstruit
    // Mises à jour (version Windows) : la dernière release de GitHub, puis son installation
    void checkForUpdates(bool manual);
    void installUpdate(const updater::Release& release);
    static QStringList inNameOrder(QStringList files); // ordre naturel des noms : page_2 avant page_10
    static QStringList stackModeNames();
    void applyMenuCustomization(); // commandes masquées et colorées (onglet Menus)
    void setFontPreviewSize(int size); // Texte › Taille de l'aperçu de la police
    // Fichier › Exportation › Tracés vers Illustrator : choix 0 « Limites du document », 1 « Tous les tracés », puis
    // chaque tracé du panneau Tracés (le tracé de travail, les tracés enregistrés, le tracé du calque actif)
    QStringList illustratorPathChoices() const;
    int illustratorPathChoice() const; // celui du panneau Tracés, sinon tous
    bool exportPathsToIllustrator(int choice, const QString& file);
    // Fichier › Exportation › Tables de correspondance des couleurs
    bool exportColorLookup(const QStringList& files, int gridPoints, const QString& description, const QString& copyright,
                           QString* failed = nullptr, img::LutScope scope = img::LutScope::All);
    // Edition › Barre d'outils… : la disposition choisie, enregistrée
    void setToolbarLayout(const struct ToolbarLayout& layout);
    void rebuildToolShortcuts(); // d'après toolKey()
    class ToolBox* toolBox() const { return toolBox_; }
    // Fichier › Scripts › Processeur d'images : les sources (images ouvertes ou fichiers du dossier) et le traitement
    std::vector<struct ProcessorSource> processorSources(const struct ImageProcessorSettings& settings);
    // Menus du clic droit. Une entrée : une commande du catalogue (son état ; sans libellé, son texte), une entrée
    // propre au menu (run), ou un séparateur (ni commande ni libellé)
    struct ContextItem {
        QString id, label;
        std::function<void()> run = {};
        bool enabled = true;
        int checked = -1; // −1 : sans case
    };
    std::vector<ContextItem> layerContextItems(int layer, int part); // part : LayersPanel::MenuPart
    std::vector<ContextItem> canvasContextItems(QPointF docPos);
    static bool selectionRowHeld(const Session& s, const QString& id);
    std::vector<ContextItem> wandContextItems();
    static std::vector<std::pair<QString, int>> sampleSizes(); // les tailles d'échantillon et leur nom
    std::vector<ContextItem> eyedropperItems(QPoint docPixel); // Pipette : taille de l'échantillon et copie de la couleur
    std::vector<ContextItem> layerPickItems(QPointF docPos);
    void sampleInto(ColorPickerDialog& picker);  // un sélecteur de couleurs qui s'ouvre prélève aussi sur l'image
    bool viewKeyUnderDialog(const QKeyEvent& e); // la touche a zoomé l'image derrière la boîte
    bool twoShapesPicked() const; // Sélection de tracé, avec deux calques de forme choisis et rien d'autre
    std::vector<ContextItem> textContextItems(CanvasWidget* canvas, QPointF docPos); // pendant la saisie d'un texte
    std::vector<ContextItem> textLayerContextItems(CanvasWidget* canvas, int layer); // outils Texte, sur un texte validé
    void textStyleItems(std::vector<ContextItem>& v, CanvasWidget* canvas, bool stylesFirst);
    // front : le document que la barre d'onglets montrait avant le clic, que Tout regrouper garde devant (PhotoCraft #27781)
    std::vector<ContextItem> tabContextItems(QWidget* front = nullptr, bool floating = false); // floating : menu d'un onglet hors de la barre principale
    std::vector<ContextItem> titleBarItems();
    std::vector<ContextItem> emptyTabBarItems(); // le vide de la barre d'onglets : sans les lignes d'un seul onglet
    void emptyTabBarMenu(QPoint globalPos);
    std::vector<ContextItem> layersPanelItems(); // lignes du menu du panneau Calques
    // Menu court d'un calque de pixels seul, sans masque, style ni lien (sa ligne et le menu du panneau) ; vide : les
    // menus complets (PhotoCraft #25952)
    std::vector<ContextItem> simplifiedLayerItems(int layer);
    // Menu réduit aux exportations et au plan de travail : calque d'index transparent (Couleurs indexées), arrière-plan d'un
    // document Bitmap ou Multicouche ; vide pour les autres calques
    static std::vector<ContextItem> bareLayerItems(const img::Document& d, int layer);
    // Lignes propres au panneau id dans son menu (aussi pour les tests, panneau rangé dans la colonne d'icônes)
    void panelMenuRows(const QString& id, QMenu& menu) { if (const auto f = panelRows_.value(id)) f(menu); }
    void addContextItems(QMenu& menu, const std::vector<ContextItem>& items); // entrées dans un menu ouvert ailleurs
    // Ouvre le menu (ou, pour les tests, lance l'entrée contextChoice_ sans l'ouvrir) ; vrai si une entrée a été lancée
    bool execContextMenu(const std::vector<ContextItem>& items, QPoint globalPos, QMenu* extra = nullptr, bool upward = false);
    QString contextChoice_; // pour les tests : le libellé de l'entrée à lancer
    QStringList lastContextLabels_; // pour les tests : les entrées du dernier menu (« --- » pour un séparateur)
    std::vector<struct SearchEntry> searchEntries(); // Edition › Rechercher : commandes de menu, panneaux, outils et paramètres prédéfinis
    // imagine-cli (src/cli) : les commandes que cette version exécute, dans l'ordre des menus puis des menus de panneau
    struct CommandInfo {
        QString id, label;
        QStringList menu; // vide : pas dans les menus
        QString shortcut;
        bool enabled = true, needsDocument = false;
    };
    std::vector<CommandInfo> commandList();
    ActionsPanel* actionsPanel() const { return actionsPanel_; }
    static QString filterLayerCommand(img::FilterLayer::Kind kind); // « filter.blur.gaussianBlur »
    static img::Document documentFor(const struct NewDocumentSpec& spec);
    // Ouvre un document déjà lu, au premier plan (path vide : jamais enregistré, nommé name) ; les ferme tous sans question
    CanvasWidget* addDocument(img::Document doc, const QString& path, const QString& name = {});
    void dropDocuments();
    // Copies de secours dans dir (recovery.h), et réouverture de celles qu'un plantage a laissées. Seul le programme lancé
    // normalement l'appelle : imagine-cli, les droplets et les essais n'en ont pas
    void startRecovery(const QString& dir);
    class Recovery* recovery() const { return recovery_; }
    // Le fichier d'échange des anciens états d'historique (scratchdisk.h). De même : seul le programme lancé normalement en a un
    void askScratchDisks(); // Ctrl+Alt au lancement, avant la récupération et les fichiers donnés
    void startScratch();
    void firstTool(); // tant qu'aucun réglage n'a été enregistré : l'outil Déplacement, comme dans Photoshop (PhotoCraft #5355)
    class ScratchDisk* scratch() const { return scratch_; }
    CanvasWidget* currentCanvas() const;
    bool closeDocumentView(CanvasWidget* canvas); // ferme l'onglet de la vue (false si l'utilisateur annule)
    // Symétrie de peinture : mode (img::SymmetryMode) ou -1 pour la désactiver ; axes < 0 : demande le nombre de
    // segments du radial et du mandala. Le nouveau tracé de symétrie s'ouvre dans la boîte de transformation (place).
    void chooseSymmetry(int mode, int axes = -1, bool place = true);
    void transformSymmetry();
    void symmetryChanged(); // la barre d'options montre la symétrie du document actif
    void restoreLastSymmetry();
    CanvasWidget* canvasAt(int index) const; // document de l'onglet index
    static const std::vector<std::pair<const char*, DocumentArea::Layout>>& arrangeLayouts(); // Fenêtre › Disposition
    class DocumentArea* documentArea() const { return area_; }
    class CharacterPanel* characterPanel() const { return characterPanel_; }
    static QStringList missingFonts(const Session* s); // polices des calques de texte absentes de la base
    static std::vector<std::pair<std::string, std::string>> missingFaces(const Session* s); // leurs faces (famille, style), triées
    class ParagraphPanel* paragraphPanel() const { return paragraphPanel_; }
    class GlyphsPanel* glyphsPanel() const { return glyphsPanel_; }
    class MeasurementLogPanel* measurementLogPanel() const { return measureLogPanel_; }
    class PropertiesPanel* propertiesPanel() const { return propertiesPanel_; }
    img::MeasurementLog& measurementLog() { return measureLog_; }
    // Image › Analyse › Enregistrer les mesures ; renvoie false (avec l'alerte) si rien n'est enregistré
    bool recordMeasurements();
    bool canRecordMeasurements() const;
    void channelOptions(int index);
    void maskDisplayOptions(); // menu du clic droit sur la vignette du masque : Options du masque de fusion…
    // Journal des mesures : les lignes ids (toutes si vide) en CSV dans path
    bool exportMeasurements(const QString& path, const std::vector<uint64_t>& ids);
    Session* currentSession() const;
    // copy : « Enregistrer une copie » (le document garde son fichier et son état non enregistré)
    // options : les réponses des boîtes Options JPEG, TIFF, Targa et DDS (aucune : les réglages par défaut, sans boîte)
    bool writeFile(CanvasWidget* canvas, const QString& path, bool copy = false, QString* failure = nullptr,
                   const imageio::WriteOptions* options = nullptr); // failure : la raison, sans boîte
    // open : un document ouvert ; ce qui suit son enregistrement vient aussi, et une commande de l'utilisateur n'attend pas la fin
    // d'une longue écriture (vrai : commencée)
    bool writeSessionFile(Session* s, const QString& path, bool copy = false, QString* failure = nullptr, const imageio::WriteOptions* options = nullptr, bool open = false);
    // Enregistrer dans un autre fil (latesave.cpp) : work écrit une copie du document, done en reçoit le résultat dans le fil de
    // l'interface, document fermé ou non
    struct Written {
        bool ok = false, merged = true; // merged : un PSD a son image fusionnée
        QString error, note; // note : de l'historique enregistré
        QStringList notes;
        std::optional<std::pair<qint64, QDateTime>> stamp;
        std::function<bool(QString&)> finish; // le fichier est prêt, mais l'ancien a changé pendant l'écriture (filebands::Replacing)
    };
    using WriteWork = std::function<void(Written&)>;
    using WriteDone = std::function<bool(Session*, const Written&)>; // faux : refusé, et dit
    // Attend la fin d'une telle écriture et en applique le résultat ; faux : il n'y en avait pas
    bool waitForSave();
    bool savingLate(const Session* s = nullptr) const; // nul : n'importe quel document
    void cancelLateSave();
    inline static int saveWaitMs = 300; // plus court, l'enregistrement se finit sur place
    // Les boîtes d'options que le format de path demande avant d'écrire (PhotoCraft format_prompts) ; faux : Annuler
    bool askSaveOptions(Session* s, const QString& path, imageio::WriteOptions& options);
    // Un fichier choisi seul suit la sélection. Une série ou un dépôt cible le cadre donné ou la page (0).
    // pose : la place que donne une étape d'action, autour du centre, sans boîte de transformation ; échelles en %, 0 : celle de la commande
    struct PlacePose {
        double width = 0, height = 0, dx = 0, dy = 0, angle = 0;
    };
    void placeOne(CanvasWidget* canvas, const PendingPlace& source, bool linked, QString* failure = nullptr, const PlacePose* pose = nullptr);
    bool queuePdfPages(Session* s, const QString& path, uint64_t artboard);
    void placeNextFile();
    bool placingFile_ = false;
    // Fichier › Exportation rapide : format et destination des préférences. Calque : un PNG par calque choisi.
    bool quickExportPng(CanvasWidget* canvas, QString path = {}, bool layer = false); // layer : le calque actif seul, rogné
    ToolState& tools() { return tools_; }
    void setTool(Tool tool);
    void lendTool(std::optional<Tool> shown); // montré dans la barre d'outils et la barre d'options, sans être choisi ; vide : rendu
    // Action d'une commande du catalogue des menus (« file.new »…), nullptr si elle n'existe pas.
    void setRulerUnit(int unit); // unité des règles et des longueurs de la Règle, gardée dans les préférences
    QAction* command(const QString& id) const { return commands_.value(id); }
    QString waitingRefusal(const QString& id) const; // pourquoi des traits en attente de l'outil Retirer retiennent cette commande ; vide sinon
    QStringList commandIds() const { return commands_.keys(); } // toutes les commandes du catalogue
    // Fenêtre › Espace de travail : les espaces prédéfinis (coreTools, essentials, photography, painting, pixelArt,
    // graphicAndWeb, motion) et ceux de l'utilisateur ; chacun garde ses modifications jusqu'à Réinitialiser
    QString workspace() const { return workspace_; }
    void selectWorkspace(const QString& id);
    void resetWorkspace();
    void keepOptionsBarShown(); // la barre d'options de l'espace en cours, montrée ou masquée
    struct WorkspaceCapture {
        bool shortcuts, menus, toolbar;
    };
    void newWorkspace(const QString& name, WorkspaceCapture capture = {}); // remplace un espace de même nom
    bool deleteWorkspace(const QString& name);
    QStringList customWorkspaces() const;
    void setWorkspaceLocked(bool locked);
    bool workspaceLocked() const { return workspaceLocked_; }
    QStringList shownIconPanels() const;
    // Fenêtre › Disposition › Faire correspondre : les autres documents prennent le zoom, la position (relative à la
    // taille de chacun, règle de PhotoCraft) ou la rotation du document actif
    void matchViews(bool zoom, bool location, bool rotation);
    // Fenêtre flottante du document ajustée à l'image zoomée (« Redimensionner les fenêtres », préférence
    // « Le zoom redimensionne les fenêtres ») ; un document en onglet ne change pas
    void fitWindowToZoom(CanvasWidget* canvas);
    void fitOnScreen(CanvasWidget* canvas, bool fill); // Ajuster à l'écran ou Remplir l'écran (fenêtre flottante redimensionnée)
    // Fichier › Automatisation › Planche contact II : les pages ouvertes en nouveaux documents ; leur nombre
    int contactSheet(const struct ContactSheetSettings& settings);
    QWidget* panel(const QString& name) const; // contenu d'un panneau (« adjustments », « gradients »…)
    // Les menus sont dans la barre de titre d'Imagine : masque QMainWindow::menuBar(), qui en créerait une autre
    QMenuBar* menuBar() const { return menuBar_; }
    TitleBar* titleBar() const { return titleBar_; }
    // La barre d'état est sous les documents : masque QMainWindow::statusBar(), qui en créerait une autre
    class QStatusBar* statusBar() const { return statusBar_; }
    PanelIcons* panelIcons() const { return panelIcons_; }
    // Colonnes de panneaux : réduire en icônes la colonne d'un séparateur, développer une colonne d'icônes
    void collapseColumn(QWidget* column);
    void collapseFloating(ads::CFloatingDockContainer* floating);
    void expandStrip(int index);
    PanelIcons* iconColumn(int index) const { return strips_[static_cast<size_t>(index)].icons; }
    void showPanel(const QString& id);   // devant les autres, ou dans son volet s'il est réduit en icône
    void togglePanel(const QString& id); // commande du menu Fenêtre
    void trackPanelDrag(ads::CFloatingDockContainer* floating); // fenêtre de panneaux déplacée à la souris

protected:
    bool event(QEvent*) override;
    void closeEvent(QCloseEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void changeEvent(QEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void keyReleaseEvent(QKeyEvent*) override;
    void showEvent(QShowEvent*) override;
    void dragEnterEvent(QDragEnterEvent*) override;
    void dragMoveEvent(QDragMoveEvent*) override;
    void dragLeaveEvent(QDragLeaveEvent*) override;
    void dropEvent(QDropEvent*) override;
    // La place d'un onglet sous un point de la fenêtre, pour un fichier glissé ; sans barre ailleurs ou sous l'accueil
    DocumentArea::Slot tabSlotAt(QPoint pos) const;
    // Calques glissés depuis le panneau Calques : le document sous pos (sa vue, ou son onglet) s'il n'est pas celui
    // des calques (PhotoCraft : ils y sont copiés)
    Session* layerDropTarget(QPoint pos) const;
    // La vue d'un document sous un point de la fenêtre, et ce qu'on y touche : l'image, son onglet, ou le cadre d'une
    // fenêtre flottante
    struct LayerDrop {
        enum class Place { Image, Tab, Frame } place = Place::Image;
        class CanvasWidget* view = nullptr;
        QPointF at; // le point du document, sur l'image
        explicit operator bool() const { return view != nullptr; }
    };
    QWidget* widgetUnder(QPoint pos) const; // aussi dans une fenêtre flottante du système
    LayerDrop layerDropAt(QPoint pos) const;
    // Copie les calques sélectionnés de from dans le document où ils sont lâchés, qui devient actif (PhotoCraft) : grab, le point
    // tiré par l'outil Déplacement, reste sous le pointeur ; sans lui, ils sont centrés dessous. Avec Maj ou sur l'onglet : à
    // leur place entre deux documents de même taille, sinon au centre
    bool dropLayersInto(const LayerDrop& to, const img::Document& from, std::optional<QPointF> grab, bool shift);
    // Un glisser de l'outil Déplacement sort de sa vue : pris par un autre document, il suit le pointeur jusqu'au relâchement
    bool layerDragOut(class CanvasWidget* from, QPoint global, bool released, Qt::KeyboardModifiers mods);

private:
    QList<QKeyCombination> objectPreviewKeys_;
    QSet<int> objectPreviewHeld_;
    void setObjectPreviewKeys(const QStringList& keys);
    void holdObjectPreview(bool down);
    struct Handler {
        std::function<void()> run;
        bool needsDocument = true;
    };
    void createDocks();
    void createBars();
    void createHome();
    void setHomeVisible(bool visible);
    void refreshHome();
    void createMenus();
    QHash<QString, Handler> handlers();
    // Commandes de la couleur (colorcommands.cpp) ; ask : les questions de PhotoCraft avant de passer en gris
    void addColorHandlers(QHash<QString, Handler>& h);
    void updateColorActions();
    void changeMode(img::ColorMode mode, bool ask, bool flatten = false, bool askChannel = false);
    void changeDepth(img::SampleType depth);
    std::optional<bool> askLosesAdjustment();
    void changeDepth(img::SampleType depth, std::optional<bool> flatten); // le choix fait ; vide : les réglages perdus se fondent dans l'image
    img::ViewColor gamutLook(img::ViewColor v) const;
    void colorSettingsChanged();
    CanvasWidget* addCanvas(Session* session, const CanvasWidget* after = nullptr);
    class LinkWatch;
    friend class Recovery;
    friend class DiskWatch;
    class Recovery* recovery_ = nullptr;
    class DiskWatch* diskWatch_ = nullptr;
    friend class ScratchDisk;
    class ScratchDisk* scratch_ = nullptr;
    void watchLinks(Session* session);
    void currentChanged();
    void updateActions();
    void watchTextKeys(CanvasWidget* canvas);
    void greyLayerMenu();
    void greySubmenus();
    bool heldByRemove(const QString& id) const;
    bool removeHolds();
    void releaseRemoveHold();
    void holdForRemove();
    // Affichage › Comparer avec l'original : la Main et le Zoom seulement, tout ce qui retouche attend ; l'outil d'avant revient
    bool comparing() const;
    void holdPanels(bool on);
    bool heldPanelPressed(const QWidget* at);
    QList<QPointer<QWidget>> heldPanels_;
    void startCompare();
    void endCompare(bool restoreTool = true);
    void chooseCompareView(int view); // les deux listes se suivent (PhotoCraft #28255)
    bool compareConvertedTold_ = false; // une fois par séance (PhotoCraft #28254)
    QPointer<CanvasWidget> compareCanvas_;
    Tool compareTool_{};
    QList<QAction*> heldByRemove_; // grisées par les traits en attente de l'outil Retirer, à rendre ensuite
    double shownZoom() const; // de la vue active ; 0 : pas de vue
    void greyByMode();
    static bool bitmapRefuses(const QString& id);
    void greyHiddenLayer();
    void updateTabTitle(CanvasWidget* canvas);
    QString tabTitle(CanvasWidget* canvas, bool printed) const;
    void updateStatus();
    void placeStatusBars(); // une barre d'état dans chaque cadre d'une mosaïque (PhotoCraft #28304)
    void setZoomText(CanvasWidget* canvas, QLineEdit* field);
    void colorsChanged();
    void recolorSelected(bool anyTool, int gesture = 0); // gesture : les couleurs d'un même geste ne font qu'une étape (0 : aucun)
    void syncColorPair();
    void setTextAntialias(img::TextContent::AntiAlias aa);
    void chooseDigits(img::CharStyle::Digits digits); // Texte › Options de langue
    void chooseLanguageFeatures(int kind); // par défaut, d'Asie orientale (le champ Tsume du panneau Caractère) ou du Moyen-Orient
    void applyTextOptions(const QString& label = {}); // les réglages choisis (ToolState::text), au texte ciblé
    enum class TextConversion { Point, Paragraph, Toggle };
    void convertText(TextConversion conversion);
    int dynamicTextLayer() const; // le calque que visent les commandes du texte dynamique, -1 sans un seul calque modifiable
    void switchDynamicText(bool on);
    void setDynamicSpacing(bool words, double value); // fraction
    void changeDynamicText(const std::function<img::TextContent(const img::TextContent&)>& f, const QString& label);
    void syncDynamicText();
    QAction* dynamicText_ = nullptr; // bascule Texte dynamique : barre d'options et barre des tâches
    // Les calques que visent les commandes de conversion du menu Texte : les calques de texte choisis ou, depuis le menu
    // du clic droit, le seul calque cliqué (PhotoCraft #27881)
    img::TextStyles defaultTypeStyles_; // Texte › Enregistrer les styles de texte par défaut
    std::vector<int> textCommandLayers() const;
    // Un de ces calques est entièrement verrouillé (par son groupe aussi, sauf ownOnly) : la conversion est refusée
    bool textsLocked(const std::vector<int>& layers, bool ownOnly = false) const;
    bool lockedTextAlert(); // dit pourquoi un texte tout verrouillé ne change pas ; vrai s'il l'est
    // Ceux que cette conversion change ; paragraph : le sens (Inverser suit le calque actif, sinon le plus bas)
    std::vector<int> textsToConvert(TextConversion conversion, bool* paragraph = nullptr) const;
    void runTextCommand(const QString& id, uint64_t layer); // la commande sur ce seul calque ; rien s'il n'existe plus
    void releaseTextFromPath();
    void updateOpenTypeActions();
    // OpenType : réglages et texte ciblé. set : ce que l'action en cours enregistre à la place de la commande, quand celle-ci
    // est une bascule
    void changeTextFeatures(const std::function<void(img::TextContent&)>& change, const img::CharPatch& set = {});
    void toggleTextFeature(uint32_t openType, uint32_t stylisticSets, bool on);
    // Texte › OpenType, lignes du japonais (PhotoCraft #18312) : les textes visés et leurs plages (en octets) ; la
    // fonction bit de la première plage japonaise visée (nullopt : pas de texte japonais) ; les plages qui l'offrent
    std::vector<std::tuple<const img::TextContent*, size_t, size_t>> openTypeTargets() const;
    std::optional<bool> japaneseFeature(uint32_t bit) const;
    bool japaneseFeatureOffered(const char* tag) const;
    void replaceFonts(const std::function<std::optional<std::string>(const img::CharStyle&)>& pick, const QString& label);
    void selectSubject(bool allLayers);
    void selectSky(bool allLayers);
    void focusArea(); // Sélection › Zone de mise au point…
    static inline int focusAreaOutput_ = 0; // dernière « Sortie vers » (Photoshop la garde)
    void divideSelectedSlice();
    void editSliceOptions(); // Options de tranche de la tranche choisie
    // Affichage › Afficher, retenu pour chaque document (PhotoCraft #18534). Un nouveau document prend la dernière valeur de la
    // grille et des repères ; les contours, le tracé cible et les tranches y reviennent à leur valeur de départ
    enum ShowFlag { ShowGrid = 1, ShowGridOverExtras = 2, ShowSmartGuides = 4, ShowCanvasGuides = 8, ShowArtboardGuides = 16, ShowLayerEdges = 32,
                    ShowSelectionEdges = 64, ShowSlices = 128, ShowTargetPath = 256, ShowInherited = 31,
                    // Magnétisme et ses cibles, aussi par document : un nouveau prend ceux du document courant (PhotoCraft #19809, #19610)
                    ShowSnap = 512, ShowSnapGuides = 1024, ShowSnapGrid = 2048, ShowSnapLayers = 4096, ShowSnapSlices = 8192, ShowSnapBounds = 16384,
                    ShowSnapTo = 0x7c00,
                    ShowPattern = 32768 }; // Aperçu du motif, de même (PhotoCraft #32397)
    int liveShow() const; // celui du document courant, dans les cases du menu
    int showOf(const Session* s) const;
    void loadShow(Session* s); // passe au document courant
    void keepShow();           // une case vient de changer : les prochains documents la suivent
    // Ce qui est décoché dans Affichage, retenu d'un lancement à l'autre (PhotoCraft #3762)
    enum KeptOff { OffExtras = 1, OffPixelGrid = 2, OffCounts = 4, OffNotes = 8, OffSnap = 16 };
    void keepView();
    bool lastSnap_ = true; // la dernière bascule de Magnétisme, celle du prochain document quand aucun n'est ouvert
    QPointer<Session> shownSession_;
    int newShow_ = ShowSmartGuides | ShowCanvasGuides | ShowArtboardGuides;
    void syncCropPreview(); // panneau Calques et onglet pendant un recadrage
    int cropPreviewState_ = 0;
    ViewExtras shownExtras(const Session* s) const;
    bool selectionEdgesShown(const Session* s) const;
    void applyExtras();
    QList<QAction*> showItems() const; // cases d'Affichage › Afficher
    void updateShowAllNone();           // Tout et Aucun grisés quand ils ne changeraient rien
    int pasteboardSlot(const Session* s) const; // case de la couleur autour de l'image (Preferences::pasteboard)
    void applyPasteboards();
    void setPasteboardChoice(int choice);
    bool pasteboardMenuAt(QPointF docPos) const;
    std::optional<Tool> heldViewTool() const; // la Main ou le Zoom que tient la barre d'espace, pour le menu du clic droit
    bool gradientRightClickPicks() const; // clic droit de l'outil Dégradé : ses paramètres prédéfinis
    std::pair<bool, bool> heldGuideKinds() const;
    std::pair<bool, bool> onlyGuideKind() const;
    void revealGuides(const std::vector<img::Guide>& placed);
    bool guidesVisible() const { return extrasOn_ && (canvasGuides_ || artboardGuides_); }
    void openLayerStyle(std::optional<img::FxKind> page); // boîte Style de calque du calque actif
    void newStylePreset();                                 // panneau Styles, Créer un style      // règles, repères, grille, magnétisme et Extras vers toutes les vues
    void setSnapTargets(bool on);
    void alignLayers(int edge, bool toCanvas = false);
    void alignFromBar(int edge); // d'après Aligner sur ; Sélection passe par la commande du menu
    void distributeLayers(int kind);
    void setTextVertical(bool vertical);
    QPointer<QDialog> scaleDialog_;
    QPointer<FindReplaceDialog> findReplace_;
    QPointer<QObject> familyOwner_;
    QPointer<CanvasWidget> familyCanvas_;
    QPointer<QToolButton> cropStraighten_; // Redresser, dans la barre des tâches du recadrage
    QPointer<CanvasWidget> lastCanvas_; // le document actif avant celui-ci (currentChanged)
    void previewTextFamily(const QString& family);
    void previewTextColor(const QColor& color);
    bool maskShown_ = false; // ToolState::textMask, tel que les panneaux le montrent
    void previewShapeColor(bool stroke, const QColor& color);
    std::function<void(const QColor&)> shapeTrial_; // couleur de forme en cours de choix (shapeColorTrial)
    void followTextAntialias();
    void syncTextOptions(); // la couleur de premier plan ou d'arrière-plan a changé
public:
    TypeTaskBar* typeTaskBar() const;
    ContextTaskBar* taskBar() const { return taskBar_; }
    QString taskBarKind() const { return taskBar_ && taskBar_->isVisible() ? taskBarKind_ : QString(); }
    // Montre, cache et place la barre des tâches contextuelle : transformation, texte, sélection ou image (PhotoCraft)
    void updateTaskBar();
    void updateAdjustmentButtons();
    void showProperties(); // montre le panneau Propriétés (lignes « Propriétés » des barres des tâches)
    void turnLayerOrBox(img::Turn turn); // Edition › Transformation › Rotation et Symétrie
    bool againNeedsPixels() const;       // À nouveau refusé : perspective ou torsion, et du texte modifiable parmi les cibles
    bool refusesHiddenTransform();       // le calque visé est masqué : le dit dans la barre d'état
    bool saysGreyed(QKeyCombination key); // la touche d'une commande grisée : la barre d'état dit pourquoi (PhotoCraft #7107)
    QString greyedReason(const QString& id) const;
private:
    ContextTaskBar* buildTaskBar(const QString& kind, CanvasWidget* c);
    QPointer<ContextTaskBar> taskBar_; // enfant de la vue en cours, refaite pour une autre vue ou une autre barre
    void showSearch(bool open); // Edition › Rechercher : le volet ancré
    void showSearchPlace(const struct SearchEntry& entry);
    class SearchPanel* searchPanel_ = nullptr;
    void noteRecentCommand(const QString& id);
    QStringList recentCommands_; // pour la recherche vide (PhotoCraft #1824)
    class QDockWidget* searchDock_ = nullptr;
    QLabel* searchPlace_ = nullptr; // où se trouve le résultat sous le pointeur
    bool searchOpen_ = false;       // même quand l'accueil le couvre
    QString taskBarKind_;
    std::pair<const Session*, uint64_t> cutout_{}; // le calque dont la barre d'un calque détouré est ouverte
    int cutoutLayer(const Session& s) const;
    void syncShapeOptions();
    void syncArtboardOptions(); // outil de forme et calque de forme actif : son fond et son contour dans la barre
    void brushChanged();  // les réglages de l'outil ont changé

    void exportColorLookupDialog();
    void newDialog();
    void openDialog();
    void recordOpen(const QStringList& paths, const QString& format = {}); // l'étape Ouvrir du panneau Actions
    bool openPresetFile(const QString& path, const QString& panel);
    bool save(CanvasWidget* canvas, QString* failure = nullptr);
    // fromSave : demandé par Enregistrer, qui propose tous les types
    bool saveAs(CanvasWidget* canvas, QString* failure = nullptr, bool fromSave = false);
    void saveAll();
    bool nothingToSave() const;
    void updateSaveAll();
    bool savingAll_ = false;
    bool saveACopy(CanvasWidget* canvas);
    void runSave(const std::function<bool()>& save); // une commande du menu, et son étape dans le panneau Actions
    bool wrote_ = false;                             // un fichier est écrit
    void fileWritten(Session* s, const QString& path); // les autres documents ouverts sur ce fichier
    void afterSave(const QPointer<Session>& session, const QString& path, bool copy);
    static Written written(const WriteWork& work);
    void writeLate(Session* s, const QString& path, bool cancellable, WriteWork work, WriteDone done);
    void endLateSave(quint64 id, bool now);
    bool busyForSave(bool documents) const;
    void runAfterSaves(bool now);
    void dropLateSave();
    std::shared_ptr<struct LateSave> lateSave_;       // une seule écriture à la fois
    quint64 lateSaveId_ = 0;
    bool lateSaves_ = false;                         // une commande de l'utilisateur, qui n'attend pas le fichier
    std::vector<std::function<void()>> afterSaves_;
    QWidget* saveProgress_ = nullptr;                // barre d'état : le nom, et Annuler
    // Attendre la fin de l'écriture, sous une boîte : la fenêtre vit. Annuler arrête l'écriture ou, pendant Tout enregistrer, ce qui
    // la suit : le document en cours se finit
    enum class Watch { Closing, Step, SaveAll };
    void watchSave(Watch why = Watch::Closing);
    int saveAllAt_ = 0, saveAllCount_ = 0;           // Tout enregistrer : le document en cours, sur combien
    bool saveAllStopped_ = false;
    bool batching_ = false;                          // un traitement par lots
    bool watching_ = false;                          // Tout enregistrer, une étape ou un lot attend son fichier : la fenêtre ne se ferme pas
    bool stepSaveStopped_ = false, batchSaveStopped_ = false; // Annuler pendant l'enregistrement d'une action, d'un lot : ils s'arrêtent
    bool askReplaceChanged(const QString& path, bool own); // faux : garder le fichier de l'autre application
    std::optional<std::pair<qint64, QDateTime>> agreed_; // Enregistrer : la version du fichier que l'utilisateur accepte de remplacer
    bool saveAsCancelled_ = false;                   // Annuler dans la boîte Enregistrer sous
    std::vector<CanvasWidget*> outOfPlay_;          // pendant un traitement par lots, les documents de l'utilisateur : jamais le courant
    std::optional<img::atn::Op> savedStep_;          // ce qu'Enregistrer sous ou Enregistrer une copie vient d'écrire
// Image › Variables et ensembles de données (variablesdialogs.h)
    img::ImageLoader dataSetLoader(Session* s); // les images de remplacement, relatives au dossier du document
    bool applyDataSet(Session* s, int index);     // l'alerte d'un refus
    void variablesDialog(bool dataSets);
    void applyDataSetDialog();
    void importDataSets();
    void exportDataSets();
    QColor wellColor(const QColor& c) const; // une couleur d'outil comme la montre la pastille de la barre d'outils
    // format : celui d'Ouvrir sous, sinon d'après le fichier ; asStored : sans redresser l'image (imageio::read), ce que
    // la préférence demande pour Ouvrir, Version précédente et Charger des fichiers dans une pile seulement (PhotoCraft)
    bool readDocument(const QString& path, img::Document& doc, const QString& format = {}, QString* failure = nullptr, bool asStored = false, bool preview = false, bool placed = false,
                      bool* cancelled = nullptr); // placed : importé dans un document ; cancelled : arrêté par Annuler ; sans lui, readStopped_ le dit
    bool readPdfData(const QString& path, const QByteArray& bytes, img::Document& doc, int page, QString* failure);
    std::optional<bool> readPdf(const QString& path, img::Document& doc, const QString& format, QString* failure);
    void revert();
    // Le document reprend son fichier, en un état d'historique ; failure : la raison, sans boîte
    bool reloadDocument(Session* s, const QString& label, QString* failure = nullptr); // label : le nom de l'état d'historique
    // fromTab : depuis le menu d'un onglet, l'ordre des onglets ; sinon du dernier document ouvert au plus ancien
    void closeOthers(bool fromTab = false);
    // Tout fermer et Fermer les autres : les documents modifiés, et la réponse donnée à tous (PhotoCraft #8983)
    struct CloseAnswers {
        std::vector<QPointer<Session>> asked;
        std::optional<QMessageBox::StandardButton> all;
        bool several = false; // la commande ferme plusieurs documents
        bool has(const Session* s) const { return std::ranges::any_of(asked, [s](const QPointer<Session>& o) { return o == s; }); }
    };
    // faux si l'utilisateur annule ; kept reste ouvert ; quitting : chaque document se demande seul (PhotoCraft #29991)
    bool closeViews(QWidget* kept, bool fromTab, bool quitting = false);
    void layerVia(bool cut);
    // Sélection › Sélectionner et masquer… : needsSelection (le menu) demande une sélection ou un masque de fusion ;
    // targetMask : le masque de fusion est amélioré (ouvert depuis lui)
    void colorDecontaminate(); // Calque › Cache › Décontamination des couleurs…
    void selectAndMask(bool needsSelection, std::optional<bool> targetMask = std::nullopt);
    bool refineSelection(const std::function<bool(std::optional<img::Document>*)>& refine); // le document qu'elle rend s'ouvre
    QWidget* adjustmentsPanel();
public:
    // Réglages des outils lus au démarrage et enregistrés à la fermeture (les tests l'arrêtent : chaque fenêtre y part
    // des réglages de Photoshop)
    static inline bool keepToolSettings = true;
    void renameLayersDialog(Session& s);
    void definePattern(const std::string& after = {}, int group = -1); // après ce motif de la bibliothèque, ou à la fin de ce groupe
    void defineBrushPreset();
    QString importBrushImage(const QString& path); // le message d'erreur, vide si la forme est là
    void takeNewBrush(img::BrushPreset preset);    // l'ajoute à la bibliothèque et la choisit
    void migratePresets(); // Edition › Paramètres prédéfinis › Migrer les paramètres prédéfinis
    void presetManager(int kind = 0); // PresetManagerDialog::Kind ; Edition › Paramètres prédéfinis › Gestionnaire des paramètres prédéfinis…
    void chooseToolPreset(int index);  // l'outil et ses options ; sa couleur avec « Inclure la couleur »
    std::optional<Tool> toolForBrush(bool last) const; // l'outil où va une forme choisie sans outil à forme
    void createToolPreset();           // boîte « Nouvel outil prédéfini »
    QString toolPresetName_;           // tests : nom donné sans ouvrir la boîte
    bool toolPresetColor_ = false;     // tests : « Inclure la couleur »
    bool brushPresetColor_ = true;     // dernier outil Pinceau prédéfini créé dans cette session
    QString definePatternName_; // tests : nom donné sans ouvrir la boîte
    QString migratePresetsPath_;         // tests : fichier de réglages donné sans ouvrir la boîte de fichier
    std::array<int, 4> lastMigration_{}; // tests : dégradés, styles, formes, outils prédéfinis ajoutés
    // Fichier › Ouvrir les parties EXR… (PhotoCraft) : le fichier, puis les parties et groupes à ouvrir en calques
    bool openExrParts(const QString& path = {});
    // Fichier › Importation › Annotations… (PhotoCraft) : les annotations d'un PSD ou d'un document Imagine
    bool importNotes(const QString& path = {});
    // Fichier › Scripts › Parcourir… (PhotoCraft) : un fichier script (JSON ou une commande par ligne) s'exécute ;
    // l'ExtendScript de Photoshop est refusé. Faux : refusé ou arrêté.
    bool browseScript(const QString& path = {});
    QString browseScriptPath_; // tests : fichier donné sans ouvrir la boîte de fichier
    int scriptDepth_ = 0;      // scripts lancés par des scripts
    // Gestionnaire d'événements de script : lance les scripts et actions liés à l'événement (identifiant de PhotoCraft) ;
    // rend leur nombre. Un événement venu d'un script lancé par un événement ne relance rien.
    int fireScriptEvent(const QString& event);
    // Préférences › Journal de l'historique ; opening : un document créé, ouvert ou fermé ; session : celui dont les métadonnées
    // reçoivent la ligne
    void logHistory(const QString& label, bool opening = false, Session* session = nullptr);
    QString runningCommand_; // l'identifiant de la commande de menu en cours
    // Fichier › Automatisation › Créer un droplet… (PhotoCraft) : la boîte, le fichier et son lanceur
    bool createDroplet();
    // imagine --droplet fichier [fichiers…] : le traitement du droplet sur les fichiers déposés ; rend le nombre traité
    int runDroplet(const QString& path, const QStringList& files);
    // Fichier › Importation › Images vidéo dans des calques… (PhotoCraft) : les images d'un dossier (dans l'ordre des
    // noms ; les images d'un GIF ou d'un WebP animé, les pages d'un TIFF) en calques du document actif
    bool videoFramesToLayers(const QString& dir = {});
    // Calque › Calques vidéo (videolayers.cpp) ; path : un fichier d'image ou un dossier d'images, demandé s'il est vide
    bool newVideoLayerFromFile(const QString& path = {});
    bool replaceFootage(const QString& path = {});
    bool reloadVideoFrame();
    void rasterizeVideo();
    // Fichier › Exportation › Rendu vidéo… : une suite PNG, un GIF ou un WebP animé dans dir ; rend le nombre d'images écrites. Sans
    // dir, une boîte demande how, puis où écrire
    struct VideoRender {
        enum class Format { Png, Gif, Webp } format = Format::Png;
        // Couche alpha d'une suite PNG (PhotoCraft #14163) ; un WebP la garde ou non, un GIF n'a que des pixels transparents ou pleins
        enum class Alpha { None, Straight, Black, White, Color } alpha = Alpha::None;
        QColor matte = Qt::black;      // de Alpha::Color
        int first = 0, last = INT_MAX; // images du montage, comprises
    };
    int renderVideo(const QString& dir, VideoRender how);
    int renderVideo(const QString& dir = {});
    // Fichier › Automatisation › Modules externes Generator › Fichiers d'image (PhotoCraft) : les fichiers que nomment les calques, écrits dans dir
    // (« <document>-assets » à côté du fichier) ; errors : un message par fichier refusé. Rend les fichiers écrits.
    QStringList generateImageAssets(Session* s, const QString& dir, QStringList* errors = nullptr);
    bool firingEvents_ = false;
    QString openExrPartsPath_; // tests : fichier donné sans ouvrir la boîte de fichier
    QString defineBrushName_;   // tests : nom de la forme donné sans ouvrir la boîte
    bool confirmNotes_ = false; // tests : suppression d'annotations sans confirmation
    // « Supprimer cette annotation ? » (Oui, Non, Ne plus afficher), puis la note part en un état d'historique
    void askDeleteNote(int index);
    void showSelectedNote();
    const img::Path* customShapePath(Session* s) const;
    void updateDefineShape();
    void toolClicked(Tool tool);
    bool settlePerspectiveCrop(const QString& question);
private:
    std::vector<QToolButton*> adjustmentButtons_;
    void updateInfo();
    void updateInfoSize(); // L et H du panneau Informations, y compris pendant un glissement
    void editInfoOptions();
    void updateInfoStatus();
    void updateInfoHint();
    bool infoHints_ = true;
    int infoRows_ = 3; // un bit par StatusInfo, tailles et profil par défaut
    void updateInfoMeasure(); // angle et distances de l'outil Règle dans le panneau Informations
    bool infoMeasured_ = false; // panneau Infos : tout sauf le pointeur
    void updateInfoPointer(std::optional<QPointF> docPos);
    void removeDocument(int index);
    bool closeTab(int index, bool several = false, CloseAnswers* answers = nullptr); // several : un document parmi ceux qu'une commande ferme ; false si l'utilisateur annule
    bool closeAll(bool fromTab = false);
    int openedDocuments_ = 0; // rang d'ouverture du dernier document
    void resizeBrush(bool larger);
    void hardenBrush(bool harder);
    void stepBrushPreset(bool end, bool forward);

    // Presse-papiers et remplissages (menu Edition)
    bool copy(bool merged);
    bool emptyAreaRefused(const QString& why);
    void cut();
    bool pasteVector(int form, QString* error); // le dessin SVG du presse-papiers ; form : img::atn::Op::PasteForm
    bool askVectorPaste(); // la boîte Coller d'un dessin venu d'ailleurs ; faux : collé comme avant
    void paste(bool inPlace, int into = 0); // into : Coller dedans (1) ou dehors (−1)
    bool pasteAsDocument();
    enum class FillStart { Remembered, Open, AtOnce, Key }; // réglages gardés ; ouverte sur contents, réglages de départ ; sans boîte ; comme Open, sans rien retenir
    void fillDialog(int contents = -1, FillStart start = FillStart::Remembered);
    // Menu Image
    Session* idleSession() const; // session courante, sauf pendant un tracé
    Session* sessionToTurn(); // et sauf pendant une transformation, avec un message
    void imageSizeDialog();
    void showWholeProgress(Session* session, const QString& label);
    bool playPhotoshopOp(const img::atn::Op& op, bool dialog = false);
    bool playPerspectiveCropSession(const img::Quad& quad, const img::Quad::value_type& center, double width, double height, double resolution);
    bool playBatch(const img::atn::BatchStep& step);
    std::vector<std::string> batches_; // les actions des traitements par lots en cours, l'un dans l'autre
    bool playPhotoshopTransform(Session* s, const img::atn::Op& op);
    std::vector<std::string> actionValues(const img::ActionStep& step) const; // valeurs à poser dans la boîte de l'étape
    std::optional<bool> playPhotoshopStep(const img::ActionStep& step); // réglages gardés d'un évènement .atn
    void canvasSizeDialog();
    void trimDialog();
    void flattenImage(); // demande avant d'abandonner des calques masqués
    void cropToSelection();
    void rotateDialog();
    // Sélection › Modifier : boîte de dialogue (dernières valeurs gardées), puis la modification
    void modifySelection(int kind, const char* key, const QString& title, const QString& label, double min, double max, int decimals, bool boundsOption);
    // Transformation manuelle
    void startTransform(int mode, bool controls = false); // controls : par les poignées de l'outil Déplacement
    void startTransformCopy();
    void repeatTransformCopy();
    void noticeSmartFilters(CanvasWidget* c);
    void showFilterNotice(int notice);
    void changeWarpGrid(int columns, int rows); // Session::FilterNotice
    void cropAndStraightenPhotos();
    void startContentAwareScale();
    void splitWarp(int how); // CanvasWidget::TransformMode
    void addMask(int kind); // Session::MaskKind
    void addDynamicMask(int kind); // img::DynamicMask::Kind
    void addRulerUnits(QMenu* menu);
    void rulerChanged(); // valeurs de la Règle du document actif dans la barre d'options
    bool settleTransforms(CanvasWidget* except = nullptr); // valide les transformations en cours
    void transformStateChanged();
    void fillWith(bool background, bool preserve = false);
    // tool : un appui d'outil, qui propose aussi de pixelliser une forme ou un remplissage
    bool canPaint(Session* s, bool edits = false, bool tool = false); // edits : Couper, Effacer, Remplir et Contour, que seul l'œil du calque retient
    bool rasterizeForPuppet(Session& s); // Déformation de la marionnette sur un texte
    bool askRasterize(const QString& question, bool help = true); // help : le bouton En savoir plus
    QString strokePathRefusal(const Session* s) const;
    bool canTransform(Session* s, bool again = false, int mode = 0); // sinon, dit pourquoi ; again : Transformer à nouveau
    // Fichiers récents (Fichier › Ouvrir les fichiers récents)
    void addRecent(const QString& path);
    void storeRecent(const QStringList& paths, const QString& opened = {});
    void removeRecent(const QString& path);
    void openRecent(const QString& path);
    void fillRecentMenu();
    void fillPixelAspectMenu(); // formats des pixels enregistrés
    // Préférences et raccourcis clavier
    void openPreferences(int page);
    void applyPreferences();
    void showChecker(const Preferences& prefs);
    // La première lettre retient l’outil d’origine, les suivantes prolongent le maintien.
    struct ToolHold {
        Tool previous, active;
        QPointer<CanvasWidget> canvas;
        QSet<int> keys;
        QElapsedTimer since;
        bool used = false;
        uint64_t shapeAway = 0; // calque de forme au tracé caché par Échap (CanvasWidget::awayShape)
        bool pencilNormal = false; // le Crayon quitté là où Derrière et Effacer sont refusés
    };
    std::optional<ToolHold> heldTool_;
    std::optional<std::pair<QPointer<Session>, Tool>> textReturn_; // la saisie en cours rendra cet outil
    void editTextFrom(CanvasWidget* canvas, int layer, std::optional<QPointF> at = std::nullopt);
    void returnTextTool(const CanvasWidget* canvas);
    bool penFlipping_ = false; // le stylet retourné change d'outil, pas l'utilisateur
    void penEndChanged(bool eraser);
    int handKey_ = 0; // la touche qui a donné l'outil Main
    void activateToolKey(char key, bool shift);
    void finishToolHold();
    void dropOtherToolPreset();
    // Derrière et Effacer, que le Crayon montre Normal en Couleurs indexées, en Bitmap, en mode Masque et sur une couche alpha, le
    // deviennent quand on le quitte là ou que le document indexé actif se ferme (PhotoCraft #28572)
    bool pencilModeRefused(Tool leaving) const;
    bool pencilClosesWith(const CanvasWidget* canvas) const;
    void setPencilNormal();
    bool toolReturns_ = false; // la touche relâchée rend l'outil d'avant
    bool toolKeyDown_ = false; // touche d'outil en cours : tenue ou brève, on ne le sait pas encore
    std::vector<class QShortcut*> toolShortcuts_;
    bool shortcutsApplyToAll_ = false; // « Appliquer à toutes les commandes », de même
    int menusKind_ = 0; // onglet Menus : « Menu pour », de même
    int shortcutCategory_ = 0; // dernière catégorie de raccourcis ouverte, y compris après Annuler
    std::vector<ShortcutEntry> shortcutEntries() const;
    void applyShortcutKeys(const std::vector<ShortcutEntry>& entries);
    void editShortcuts(int tab = 0, const kys::Set* incoming = nullptr); // tab 1 : onglet Menus (Edition › Menus…)
    void updateChannelShortcuts(Session* s);
    void setCommandKeys(const QString& id, const QString& keys, const QStringList& alternates);
    // Ctrl+Alt avec les touches de Zoom avant et Zoom arrière : le même pas, « Le zoom redimensionne les fenêtres »
    // inversé pour ce seul zoom (PhotoCraft #18196) ; chaque variante suit la touche de sa commande et cède à un
    // raccourci que l'utilisateur a donné à une autre commande (#21635)
    void updateZoomVariants();
    QAction* zoomVariants_[2] = {nullptr, nullptr};
    QAction* newLayerAtOnce_ = nullptr;
    std::array<QAction*, 2> transformCopies_{}; // Transformation manuelle et Répéter, sur une copie
    QHash<QString, QAction*> adjustAgain_; // raccourci d'un réglage avec Alt en plus
    bool lastAdjustment_ = false;
    void deleteKey(); // Suppr sans sélection dans la vue, ou Retour arrière
    // Suppr avec une sélection sur l'arrière-plan : la boîte Remplir ; faux quand c'est Edition › Effacer qui répond
    bool fillByDelete();
    bool deleteByKey_ = false;    // la touche Suppr supprime un groupe sans rien demander
    bool deleteToColors_ = false; // la touche Suppr en mode Masque appelle Supprimer le calque
    void deleteLayers(); // un groupe seul : demande s'il part avec son contenu // le calque actif est visible, sinon message

    ToolState tools_;
    std::optional<std::tuple<const Session*, uint64_t, img::TextContent::AntiAlias>> textAntialiasFollowed_;
    std::pair<const Session*, uint64_t> newTextFollowed_{nullptr, 0}; // le nouveau texte en cours de saisie
    int symmetryShown_ = -1; // le mode de symétrie que montre la barre d'options, ou -1
    Tool lastPaintTool_ = Tool::Brush;
    QColor textForeground_ = tools_.foreground; // au dernier colorsChanged
    struct Recolored { // la dernière étape de recolorSelected
        const Session* session = nullptr;
        uint64_t state = 0;
        int gesture = 0;
    } recolored_;
    ads::CDockManager* dm_ = nullptr;
    QStackedWidget* pages_ = nullptr; // espace de travail et écran d'accueil
    HomeScreen* home_ = nullptr;
    bool restoreOptions_ = true, restoreTools_ = true;
    // Barre d'options flottante (floatingoptions.cpp) : posée sur la fenêtre à optionsAt_
    bool optionsFloating_ = false;
    QPoint optionsAt_{200, 200};
    std::optional<QPoint> optionsFrom_;
    QRubberBand* optionsGhost_ = nullptr;
    int optionsTop() const;
    void placeOptions();
    void setOptionsPlace(bool floating, std::optional<QPoint> at = {});
    void restoreOptionsPlace();
    void forgetOptionsPlace(const QString& workspace);
    void dragOptions(QPoint global, QPoint held, bool dropped);
    QHash<QString, ads::CDockWidget*> docks_;
    // Lignes propres à un panneau dans son menu (bouton « Menu du panneau »), par identifiant du panneau
    QHash<QString, std::function<void(QMenu&)>> panelRows_;
    void installPanelMenu(ads::CDockAreaWidget* area);
    void fillPanelMenu(QMenu& menu, ads::CDockAreaWidget* area);
    QString panelTitle(const char* id) const;
    void runPanelCommand(const PanelCommand& command);
    bool showCounts_ = true; // Affichage › Afficher › Comptage
    bool showNotes_ = true; // Affichage › Afficher › Annotations
    uint64_t textCommandLayer_ = 0; // uid du calque visé par la commande du clic droit en cours
    bool convertToParagraph_ = true; // Texte › Convertir le texte de point et de paragraphe : dernier sens montré
    bool patternPreview_ = false; // Affichage › Aperçu du motif, celui du document courant
    bool pixelArtPreview_ = false; // Affichage › Aperçu pixel art
    bool showSlices_ = false; // Affichage › Afficher › Tranches
    bool extrasOn_ = true;
    bool gridOverExtras_ = false; // grille affichée pendant qu'Extras était décoché
    // Copier le style de calque : les effets et les Options de fusion (mode, opacités, fusion avancée), comme
    // PhotoCraft
    struct CopiedStyle {
        std::optional<img::LayerStyle> style;
        img::BlendMode blend = img::BlendMode::Normal;
        int opacity = 100, fill = 100; // pourcentages
        img::AdvancedBlending advanced;
        img::ColorMode mode = img::ColorMode::Rgb; // celui du document copié
        double resolution = 72; // la sienne : le style collé ailleurs garde sa taille imprimée
    };
    std::optional<CopiedStyle> styleClipboard_;
    std::shared_ptr<const img::FillContent> fillClipboard_; // « Copier le remplissage » d'une forme
    std::optional<std::pair<std::shared_ptr<const img::FillContent>, std::optional<img::ShapeStroke>>> shapeClipboard_; // « Copier les attributs de forme » ; remplissage nul : aucun
    std::optional<std::optional<img::ShapeStroke>> strokeClipboard_;       // « Copier le contour complet »
    class StylePicker* stylesPanel_ = nullptr;
    class ChannelsPanel* channelsPanel_ = nullptr;   // Affichage › Extras
    bool canvasGuides_ = true; // Affichage › Afficher › Repères de la zone de travail
    bool artboardGuides_ = true; // Affichage › Afficher › Repères de plan de travail
    ViewExtras viewExtras_;
    bool showTargetPath_ = true; // Affichage › Afficher › Tracé cible
    NotesPanel* notesPanel_ = nullptr;
    TimelinePanel* timelinePanel_ = nullptr;
    bool loadFootage(Session* s, const QString& path, const QString& title, img::Footage& out);
    void footageWarnings(const img::Footage& footage, const QString& title);
    bool editVideo(const QString& label, const std::function<std::string(img::Document&)>& change);
    void videoCommand(const QString& label, img::VideoCommand command);
    void interpretFootageDialog();
    void timelineRateDialog();
    bool convertVideoForTransform();
    bool barTransformHeld(const Session* s) const;
    int barTransformPath(const Session* s) const; // le tracé que la barre d'image transforme à la place du calque, ou -1
    LayerCompsPanel* layerCompsPanel_ = nullptr;
    ActionsPanel* actionsPanel_ = nullptr;
    TextStylesPanel *characterStylesPanel_ = nullptr, *paragraphStylesPanel_ = nullptr;
    PathsPanel* pathsPanel_ = nullptr;
    // Dernières valeurs des boîtes de dialogue des tracés
    PathSelectionChoice pathSelection_;
    PathFillChoice pathFill_;
    PathStrokeChoice pathStroke_;
    ShapeSizeChoice shapeSize_; // dernière taille de « Créer un rectangle »…
    double workPathTolerance_ = 2.0;
    double shapeTolerance_ = 2.0; // Sélection › Convertir en forme
    void pathAction(PathsPanel::Action action, bool dialog, const std::vector<int>& subs = {}, int operation = -1); // subs : composants visés (vide : tout) ; operation : celle que propose d'abord « Définir une sélection »
    std::vector<ContextItem> pathContextItems(QPointF docPos);
    void cycleDocuments(int step); // Ctrl+Tab : ordre d'ouverture
    std::vector<ContextItem> shapeContextItems(QPointF docPos);
    void addShapeRows(std::vector<ContextItem>& v); // opérations, remplissage et contour des formes, Isoler les calques
    bool confirmNotes(const QString& question);
    class DocumentArea* area_ = nullptr;
    QWidget* documents_ = nullptr; // area_ et la barre d'état, dans la zone centrale
    class QStatusBar* statusBar_ = nullptr;
    struct PaneStatus { // la barre d'un cadre qui n'a pas statusBar_
        QPointer<QWidget> bar;
        class QLineEdit* zoom = nullptr;
        class QLabel* info = nullptr;
    };
    QHash<CanvasWidget*, double> zoomsBefore_; // zooms des autres vues avant le zoom dynamique qui les entraîne
    std::vector<PaneStatus> paneStatus_; // comme les cadres de area_
    QTabWidget* tabs_ = nullptr;
    ToolBox* toolBox_ = nullptr;
    QMenuBar* menuBar_ = nullptr;
    TitleBar* titleBar_ = nullptr;
    PanelIcons* panelIcons_ = nullptr;
    ads::CDockWidget* iconsDock_ = nullptr;
    void fitIconColumn();
    bool layoutRestored_ = false; // disposition relue (réglages ou espace enregistré), pas celle de départ
    // Colonnes de panneaux réduits (panelcolumns.cpp) ; la première est celle de « Les indispensables »
    struct IconStrip {
        PanelIcons* icons;
        ads::CDockWidget* dock;
        QVariantMap memo; // largeur, hauteurs et onglets actifs de la colonne avant sa réduction
    };
    std::vector<IconStrip> strips_;
    bool columnBusy_ = false; // panneaux en train de changer de colonne : syncIconPanel attend
    class QTimer* columnsTimer_ = nullptr;
    QObject* panelDrag_ = nullptr;
    void createIconStrips();
    IconStrip& addStrip(bool placed = false);
    void connectStrip(size_t i);
    static const QStringList& iconPanels(); // panneaux rangés dans la première colonne au départ
    bool isIconsDock(const ads::CDockWidget* d) const;
    IconStrip* stripOf(const QString& id);
    PanelIcons::Panel stripPanel(const QString& id);
    QStringList openPanels(const ads::CDockAreaWidget* area) const;
    void showStrip(IconStrip& strip);
    std::vector<QStringList> groupsToReduce(const std::vector<ads::CDockAreaWidget*>& areas, QVariantMap& memo);
    void closeFlyouts();
    // « Réduire » : le groupe de panneaux ne garde que ses onglets, ses voisins de colonne prennent sa place
    void reduceGroup(ads::CDockAreaWidget* area, bool on);
    void fitReducedGroups();
    void watchBottomRows();
    void refreshColumns();
    void columnMenu(QPoint at, const QString& label, const std::function<void()>& run);
    void addColumnRows(QMenu& menu); // les réglages des colonnes, à la fin des menus de tête, d'onglet et d'icône
    void panelTabMenu(QPoint at, ads::CDockWidget* panel);
    void panelIconMenu(QPoint at, int strip, const QString& id);
    PanelIcons* iconColumnAt(QPoint global) const;
    void dropOnIcons(ads::CFloatingDockContainer* floating, PanelIcons* column, QPoint global);
    void closeEmptyStrips();
    QVariantList captureIconColumns() const;
    void restoreIconColumns(const QVariantList& state);
    void closeSavedIcons(const QVariantList& state);
    void syncIconPanel(const QString& id);
    void giveIconToGlyphs(const QString& id);
    void updateIconPanelAction(const QString& id);
    void dragIconPanel(PanelIcons* column, const QString& id, const QPoint& globalPress);
    void syncIconPanels();
    void setIconDockContent(ads::CDockWidget* d, QWidget* content);
    QVariantList captureWorkspace(WorkspaceCapture capture) const; // panneaux, icônes et réglages facultatifs
    void applyWorkspaceState(const QVariantList& state);
    void applyWorkspacePreset(const QString& id);
    void switchToolbar(const QString& left, const QString& id);
    void applyWorkspace(const QString& id);         // l'état modifié s'il y en a un, sinon l'original
    void storeWorkspaceChanges();                   // garde les modifications de l'espace actif
    void fillWorkspaceButton();
    void refreshWorkspaceMenu();
    QString workspaceTitle(const QString& id) const;
    QByteArray defaultDocks_;                       // disposition « Les indispensables », avant toute restauration
    QString workspace_ = QStringLiteral("essentials");
    bool workspaceLocked_ = false;
    QList<QAction*> customWorkspaceActions_;
    QAction* customWorkspaceSeparator_ = nullptr;
    class QActionGroup* workspaceGroup_ = nullptr;
    bool edgesInstalled_ = false;
    void updateWindowTitle();
    std::vector<CanvasWidget*> openedCanvases() const; // toutes les vues, dans leur ordre d'ouverture, où que soient leurs onglets
    std::vector<CanvasWidget*> viewsOf(const Session* session) const; // les vues d'un document, dans leur ordre d'ouverture
    QString viewTitle(CanvasWidget* canvas) const; // « photo.png », ou « photo.png:2 » pour la deuxième vue d'un document qui en a plusieurs
    void adjustNow(img::Adjustment::Kind kind, const QString& label);
    void adjustDialog(bool (*run)(QWidget*, Session*));
    bool wantsLastAdjustment() const;
    // Filtre avec boîte de dialogue, filtre sans réglage, Filtre › Dernier filtre
    bool blendIntoSceneAllowed() const;
    void filterDialog(const std::function<std::optional<LastFilter>(QWidget*, Session*)>& run);

public:
    // Dispersion. Sans carte fournie, choisir un document ouvert ou demander le fichier après OK.
    bool displaceWith(const QString& mapPath = {});
    bool displaceFrom(Session* s, const std::vector<struct DisplaceSource>& sources, const std::function<bool(img::Document&)>& choose);
    // La carte que la prochaine Dispersion prend sans la demander : {"path" ou "document" (rang ou nom), "layer"}
    void setDisplaceMap(std::optional<img::json::Value> map) { displaceMap_ = std::move(map); }
    void purgeFileHistory();
    void purge(int what); // Edition › Purger : 0 Annuler, 1 Presse-papiers, 2 Historiques, 3 Tout, 4 Cache vidéo
    // Affichage › Mode d'affichage : 0 standard, 1 plein écran avec barre de menus, 2 plein écran ; F et Maj+F
    // passent au suivant et au précédent, comme Photoshop
    void setScreenMode(int mode);
    void chooseScreenMode(int mode); // depuis le menu ou la barre d'outils : le plein écran demande confirmation
    void refuseOpenMerge(); // Fusionner les composants, avec un sous-tracé ouvert
    void combineShapes(int op);
    void renderArt(bool (*run)(QWidget*, Session*)); // Filtre › Rendu › Flamme, Cadre photo, Arbre // Calque › Combiner les formes : une img::PathOp, ou -1 pour Fusionner les composants
    int screenMode() const { return screenMode_; }

private:
    int screenMode_ = 0;
    bool wasMaximized_ = false;
    // Tab (Photoshop) : 0 tout est montré, 1 panneaux, outils et barre d'options masqués, 2 panneaux seuls (Maj + Tab),
    // 3 outils et barre d'options seuls (une commande a rappelé un panneau)
    int panelsHidden_ = 0, homeHidden_ = 0;
    bool fullBars_ = false, fullDocks_ = false; // plein écran : menus, outils et options, et panneaux, rendus par Tab
    bool edgeShown_[2] = {false, false};        // côtés rendus par le pointeur au bord : gauche, droite
    qint64 edgeSince_[2] = {-1, -1};
    bool chromeAltered_ = false, optionsWanted_ = true, toolsWanted_ = true;
    class QTimer* edgeTimer_ = nullptr;
    QElapsedTimer edgeClock_;
    QObject* holeWatch_ = nullptr;
    QWidget* documentsHost_ = nullptr;
    QList<QPointer<ads::CFloatingDockContainer>> hiddenFloats_;
    bool barsShown() const;
    bool docksShown() const;
    bool hasColumns(bool left) const;
    bool revealsEdge(int side) const;
    void bringDocksBack();
    bool confirmFullScreen();
    void updateChrome();
    void placeDocuments();
    QRect dockHole();
public:
    void trackEdges(QPoint global, qint64 now); // le pointeur, toutes les 50 ms tant que des panneaux sont masqués
    bool edgeShown(int side) const { return edgeShown_[side]; }
    void togglePanels(bool all); // Tab : masquer ou montrer les panneaux (all : aussi les outils et la barre d'options)
    int panelsHidden() const { return panelsHidden_; }
private:

public:

private:
    bool canPurgeClipboard() const;

public:

private:
    void applyQuickFilter(LastFilter filter);
    void quickFilter(const QString& name, FilterFn fn,
                     std::shared_ptr<std::optional<img::plugin::Error>> pluginError = nullptr, bool layerCopy = false,
                     int overlap = -1);
    // Modules externes WebAssembly : chargés du dossier d'Imagine et du dossier supplémentaire des préférences,
    // en bas du menu Filtre
public:
    static QString pluginsFolder(); // dossier des modules externes d'Imagine (données de l'application)
    void loadPlugins(bool force = false);
    void runPlugin(const QString& id);
    void runSmartPlugin(const QString& id, int replace = -1, const std::optional<img::json::Value>& stored = {});
    void rememberPlugin(LastFilter done, std::vector<std::string> values); // pour Dernier filtre
    // Modules externes › Gérer les modules externes… › Installer… : vérifiés, copiés dans pluginsFolder(), chargés
    bool installPlugins(const QStringList& files);
    // Désinstaller : le fichier est retiré du dossier des modules externes d'Imagine (pas d'un dossier supplémentaire)
    bool uninstallPlugin(const QString& id);
    // Activé ou désactivé (retenu d'une séance à l'autre) : un module désactivé reste dans son dossier, hors des menus
    void setPluginEnabled(const QString& id, bool on);
    // Les modules chargés, puis les désactivés, chacun avec son état
    std::vector<std::pair<std::shared_ptr<img::plugin::Plugin>, bool>> pluginList() const;
    void managePluginsDialog();
private:
    void fillPluginMenu();
    void updateGalleryMenus();
    QList<QAction*> galleryMenuItems_;
    int initialGalleryFilter_ = -1;
    bool zoomFull_ = false;       // Zoom avant grisé : la vue est au plus grand zoom
    bool galleryEffects_ = false; // les effets de la galerie ouverts par leur nom sont possibles
    bool singleGalleryStep_ = false; // l'étape d'action à jouer est un effet seul de la galerie
    static bool galleryRefused(const Session* s);
    void notePatternPreview(); // les calques de pixels y réagissent mal aux transformations : dit à la mise en marche
    bool patternPreviewRefused() const; // un document à plans de travail n'a pas de carreau
    static bool greyedWhileTyping(const QString& id); // commandes sur le calque entier, grisées pendant la saisie d'un texte (PhotoCraft #32918)
    // Après un filtre de module externe : en cas d'erreur, l'état d'historique ajouté est retiré et l'erreur montrée
    bool pluginFailed(Session* s, uint64_t stateBefore, const std::shared_ptr<std::optional<img::plugin::Error>>& error);
    QMenu* filterMenu_ = nullptr;
    QMenu* pluginMenu_ = nullptr;   // Filtre › Modules externes
    QAction* pluginNone_ = nullptr; // « Aucun module externe installé »
    QList<QAction*> pluginActions_;
    QList<QObject*> ffMenuItems_;   // filtres Filter Factory : sous-menus de catégorie et séparateurs ajoutés au menu Filtre
    uint64_t pluginRevision_ = UINT64_MAX;
    QString pluginFolders_; // dossiers chargés (pour ne relire qu'au changement)
    bool pluginsAwaited_ = false; // un dossier de modules ne répond pas encore
    std::vector<std::shared_ptr<img::plugin::Plugin>> disabledPlugins_; // lus mais retirés du registre
    void repeatFilter();
    void renderClouds(bool difference);
    bool lockByKey_ = false; // Verrouiller les calques vient de son raccourci
    std::optional<LastFilter> lastFilter_;
    bool filtersInks(const QString& command) const;
    std::shared_ptr<const LastDisplacement> initialDisplacement_;
    std::optional<img::json::Value> displaceMap_;
    // Commandes de menu faites, par identifiant ; la commande du menu Filtre en cours et la dernière (avec ses réglages)
    QHash<QString, std::function<void()>> commandRuns_;
    QString lastFilterCommand_, lastFilterName_;
    std::vector<std::string> lastFilterValues_;
    img::ActionStep lastFilterStep_; // la même, comme une action l'enregistre
    void keepFilterStep(const QString& id, const std::vector<std::string>& values, const std::vector<std::string>& details);
    QStringList launched_;           // d'openFromLaunch, encore à ouvrir
    QTimer* launchTimer_ = nullptr;
    int asides_ = 0; // attentes d'awaitAside en cours
    bool readStopped_ = false; // Annuler a arrêté la dernière lecture de readDocument
    Session* forcedSession_ = nullptr; // reconstruction d'un filtre dynamique : la session visée
    bool repeatingSmart_ = false;
    QHash<QString, Session::Filter> smartFilterCache_;
    QHash<QString, Session::PartialFilter> smartPartialCache_; // leurs calculs partiels, demandés à la modification d'un filtre
    bool canEditLastFilter() const;
    void reopenLastPlugin(); // Alt + clic sur Dernier filtre après un module externe : sa boîte, sur ses réglages
    bool mixerSwitchRefused(const QString& id) const;
    void toggleMixer(bool& setting);
    void runFilterCommand(const QString& id, const std::function<void()>& run, const std::vector<std::string>& values = {});
    QString filterLabel(const QString& id) const;
    void runSmartFilter(const QString& id, int replace, const std::vector<std::string>& values);
    bool repeatSmartFilter();
    Session::Filter rebuildSmartFilter(Session* s, int layer, const img::SmartFilter& f, Session::PartialFilter* partial = nullptr);
    std::optional<std::vector<Session::PartialFilter>> laterFilters(Session* s, int layer, int index);
    std::vector<std::string> smartFilterExtras() const;
    // Calques de réglage : création (ask : boîte « Nouveau calque », comme le menu de Photoshop ; sans, comme le
    // bouton du panneau Calques), puis la boîte du réglage sur le nouveau calque ; modification d'un calque
    void addBrushAdjustment(int entry); // barre du Pinceau de réglage, « Ajouter un nouveau réglage »
    void newAdjustmentLayer(img::Adjustment::Kind kind, bool ask);
    void newLayerDialog(); // Calque › Nouveau › Calque… : la boîte Nouveau calque
    void fadeDialog();     // Edition › Atténuer…
    void stampLayers(bool visible); // Tampon des calques visibles ; sinon Estampiller vers le bas
    void strokeDialog();   // Edition › Contour…
    void duplicateImage();
    void newHistoryDocument(int index, bool snapshot);
    void duplicateChannelDialog(int channel, const QString& name); // panneau Couches › Dupliquer la couche… (Session::channelCopy)
    std::vector<Session*> channelTargets(Session* from) const;     // documents ouverts qui peuvent recevoir une de ses couches, et lui
    // to : un de ces documents, ou nullptr, un nouveau document en niveaux de gris
    bool copyChannel(Session* from, int channel, const QString& name, bool invert, Session* to);
    std::vector<Session*> layerTargets(Session* from) const; // documents ouverts qui peuvent recevoir ses calques, et lui
    void duplicateToNewDocument(Session* s, const QString& name, const QString& documentName);
    void duplicateLayerDialog(); // Calque › Dupliquer le calque… // Image › Dupliquer…
    void layersToFiles();  // Fichier › Exportation › Calques vers fichiers…
    void applyImageDialog(); // Image › Appliquer une image…
    void calculationsDialog(); // Image › Opérations…
public:
    // Calques vers fichiers sans la boîte (tests) : rend le nombre de fichiers écrits, -1 en cas d'erreur
    // jpegQuality : 0 à 12 (-1 : celle du codeur) ; tiff : compression d'un TIFF
    int exportLayers(Session* s, const QString& dir, const QString& prefix, const QString& format, bool visibleOnly, bool trim, bool icc = true,
                     int jpegQuality = -1, img::TiffCompression tiff = img::TiffCompression::None, fileexport::Options options = {});
private:
    void editAdjustmentLayer(int index, bool dialog = true); // dialog : un réglage qui a sa propre fenêtre l'ouvre
    bool editDevelopLayer(int index, bool record = true); // record : l'étape d'action de la modification
    void buildAdjustmentEditor(QWidget* host, int index); // commandes du calque de réglage dans Propriétés
    void newFillLayer(img::FillContent::Kind kind, bool ask);
    void updatePropertiesTransform();
    bool gradientFillLocked();
    bool gradientPresetClicked(const img::GradientPreset& preset); // panneau Dégradés : agit aussi sur le calque actif
    void updateProperties(); // panneau Propriétés : le document, ou le réglage du calque actif
    class QMenu* adjustmentLayerMenu(); // menu du bouton « Créer un calque de remplissage ou de réglage »
    OptionsBar* optionsBar_ = nullptr;
    ColorPanel* colorPanel_ = nullptr;
    bool systemTitleBar_ = false; // lu au lancement
    LayersPanel* layersPanel_ = nullptr;
    class CharacterPanel* characterPanel_ = nullptr;
    class ParagraphPanel* paragraphPanel_ = nullptr;
    class GlyphsPanel* glyphsPanel_ = nullptr;
    class MeasurementLogPanel* measureLogPanel_ = nullptr;
    img::MeasurementLog measureLog_; // partagé par les documents, comme dans Photoshop
    bool aspectCorrection_ = true; // Affichage › Correction du format des pixels
    InfoPanel* infoPanel_ = nullptr;
    NavigatorPanel* navigatorPanel_ = nullptr;
    HistogramPanel* histogramPanel_ = nullptr;
    class BrushSettingsPanel* brushSettingsPanel_ = nullptr;
    class BrushesPanel* brushesPanel_ = nullptr;
    class CloneSourcePanel* cloneSourcePanel_ = nullptr;
    class ToolPresetList* toolPresetsPanel_ = nullptr;
    GradientPicker* gradientsPanel_ = nullptr;
    HistoryPanel* historyPanel_ = nullptr;
    QLabel* infoLabel_ = nullptr;
    class PropertiesPanel* propertiesPanel_ = nullptr;
public:
    // Barre d'état de Photoshop : champ du zoom (modifiable), informations du document choisies dans son menu
    enum class StatusInfo { DocumentSizes, DocumentProfile, DocumentDimensions, MeasurementScale, ScratchSizes, Efficiency, Timing, CurrentTool,
                            Exposure32, SaveProgress, SmartObjects, LayerCount };
    void setStatusInfo(StatusInfo info, CanvasWidget* view = nullptr); // nul : le document actif
    QString statusInfoText() const;
    class QLineEdit* zoomField() const { return zoomField_; }
private:
    class QLineEdit* zoomField_ = nullptr;
    class QToolButton* infoButton_ = nullptr;
    class QSlider* exposureSlider_ = nullptr; // « Exposition 32 bits » de la barre d'état, en centièmes de diaphragme
    StatusInfo statusInfo_ = StatusInfo::DocumentSizes; // la dernière choisie, pour les documents à venir
    StatusInfo statusInfoOf(const CanvasWidget* c) const;
    QMenu* statusMenu(QWidget* button, std::function<CanvasWidget*()> view);
    QString statusInfoText(StatusInfo info, const CanvasWidget* canvas) const;
    bool infoRow(StatusInfo info) const { return infoRows_ & (1 << static_cast<int>(info)); }
    double lastDuration_ = -1; // durée de la dernière commande, en secondes (Durée)
    QHash<QString, QAction*> commands_;
    QHash<QString, QStringList> alternateKeys_;
    QHash<QString, QString> primaryKeys_; // affectations avant adaptation au mode des couches
    std::optional<img::ChannelKeys> channelLayout_;
    bool legacyChannels_ = false;
    QHash<QString, QString> defaultKeys_; // raccourcis de Photoshop, par commande
    QHash<QString, QString> labels_;      // libellé de chaque commande
    struct Submenu {
        QString id, path; // « Edit > Paste Special », et le chemin affiché
        QAction* action;
    };
    std::vector<Submenu> submenus_; // que l'onglet Menus peut masquer et colorer (PhotoCraft #14338)
    QSet<QString> done_;                  // commandes faites (les autres sont grisées)
    QMenu* recentMenu_ = nullptr;
    QMenu* layerMenu_ = nullptr; // Calque : ses sous-menus se grisent pendant la saisie d'un texte
    QMenu* transformMenu_ = nullptr; // Édition › Transformation, « Transformation des points » quand des points sont choisis
    QString transformMenuTitle_;
    QMenu *openTypeMenu_ = nullptr, *numeralsMenu_ = nullptr, *stylisticSetsMenu_ = nullptr;
    std::array<QAction*, 2> panelJapanese_{}; // Kana et Italiques romains du panneau Caractère
    QList<QAction*> pixelAspectActions_; // formats des pixels enregistrés
    QObject* textKeys_ = nullptr;         // rend le clavier au texte saisi après un clic sur un contrôle
    QObject* enterHold_ = nullptr;        // Entrée gardée par Propriétés pendant une transformation ouverte
    QObject* tooltipFilter_ = nullptr;    // retire les info-bulles (préférence)
    Preferences prefs_;
    bool legacyUndo_ = false; // réglage au lancement, inchangé pendant la session
    QList<QAction*> documentActions_; // actives seulement quand un document est ouvert
    int untitledCounter_ = 0;
    // Derniers réglages de la boîte Remplir
    int fillScript_ = 0;        // script du motif, le dernier choisi
    bool fillScripted_ = false; // « Script » coché
    int fillContents_ = 3, fillOpacity_ = 100; // Contenu pris en compte (fillwith::ContentAware)
    img::BlendMode fillMode_ = img::BlendMode::Normal;
    bool fillPreserve_ = false;
    bool fillAdapt_ = true; // « Adaptation de la couleur »
    img::TurnedSources fillTurned_; // « Adaptation de la rotation », « Mise à l'échelle » et « Miroir »
    QColor fillCustom_ = Qt::gray;
    std::optional<ToolState::PickedValues> fillCustomPick_; // les valeurs Lab ou CMJN dans lesquelles elle a été choisie
    // Derniers réglages de la boîte Contour (Photoshop les garde)
    int strokeWidth_ = 1, strokeLocation_ = 1, strokeOpacity_ = 100;
    img::BlendMode strokeMode_ = img::BlendMode::Normal;
    bool strokePreserve_ = false;
};
