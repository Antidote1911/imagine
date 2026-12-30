// Un document ouvert : pixels, historique, fichier, et les opérations qui les modifient ensemble.
#pragma once

#include "core/autoalign.h"
#include "core/stylepresets.h"

#include "core/adjust.h"
#include "core/document.h"
#include "core/dynamicmask.h"
#include "core/propertylink.h"
#include "core/colormanage.h"
#include "core/colormode.h"
#include "core/readout.h"
#include "core/smartobject.h"
#include "core/brush.h"
#include "core/frame.h"
#include "core/perspective.h"
#include "core/warp.h"
#include "core/puppet.h"
#include "core/perspectivewarp.h"
#include "core/seamcarve.h"
#include "core/renderart.h"
#include "core/fill.h"
#include "core/outlinefill.h"
#include "core/cropframe.h"
#include "core/geometry.h"
#include "core/history.h"
#include "core/layermask.h"
#include "core/refineedge.h"
#include "core/trap.h"
#include "core/colorrange.h"
#include "core/pattern.h"
#include "core/scriptedpattern.h"
#include "core/transform.h"
#include "core/video.h"
#include "core/movepixels.h"
#include "core/heal.h"
#include "livelinks.h"

#include <QColor>
#include <QDateTime>
#include <QImage>
#include <QElapsedTimer>
#include <QObject>
#include <QPointer>

#include <array>
#include <QRect>
#include <QString>
#include <QThreadPool>
#include <QTimer>

#include <atomic>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <optional>
#include <thread>

inline QRect toQRect(const img::Rect& r) { return {r.x, r.y, r.w, r.h}; }
inline img::Rect toRect(const QRect& r) { return {r.x(), r.y(), r.width(), r.height()}; }

// Un seul exemplaire des octets du PDF pour ses pages en attente, même si le fichier change entre deux validations.
struct PendingPlace {
    QString path;
    std::optional<uint64_t> frame = {}; // absent pour le cadre actif, 0 pour un calque indépendant
    bool splitPdf = false;
    int page = 0;
    QByteArray pdf = {};
    uint64_t artboard = 0; // le plan de travail qui le reçoit, centré ; 0 : la page
};

struct PatchSettings;
struct RemoveSettings;

// Pixels lus par les sélections intelligentes : le calque actif, ou l'image fusionnée (allLayers, ou un calque sans
// pixels), en couleur droite de 0 à 1. Le document doit vivre aussi longtemps que la fonction.
img::QuickSampler smartSampler(const img::Document& doc, bool allLayers);

// Déplacement basé sur le contenu › Transformer en cas de dépôt : échelle (%, par axe ; négative : symétrie) et rotation
// (degrés, sens horaire) autour du centre de la zone, avant le décalage
struct ContentMoveTransform {
    double scaleX = 100, scaleY = 100, rotate = 0;
    bool plain() const { return scaleX == 100 && scaleY == 100 && rotate == 0; }
};

class Session : public QObject {
    Q_OBJECT
public:
    Session(img::Document doc, const QString& firstStateLabel, QObject* parent = nullptr);
    ~Session() override;

    // Document d'un seul calque rempli par l'image.
    static img::Document documentFromImage(const QImage& image, bool consumed = false); // consumed : les pixels de l'image, que personne d'autre ne tient, sont perdus au fur et à mesure
    // Format natif .imagine (calques, positions, sélection). En cas d'échec, error dit pourquoi.
    static bool readNative(const QString& path, img::Document& doc, QString& error);
    bool canSavePreview() const { return canSavePreview(doc_); }
    static bool canSavePreview(const img::Document& doc);
    // Le document seul, sans son historique ; d'un autre fil aussi, sur une copie
    static bool writeCopy(const img::Document& doc, const QString& path, QString& error, std::optional<bool> preview = std::nullopt);
    // note : ce que l'historique enregistré avec le document a dû laisser
    bool writeNative(const QString& path, QString& error, std::optional<bool> preview = std::nullopt, QString* note = nullptr);

    img::Document& doc() { return doc_; }
    const img::Document& doc() const { return doc_; }
    const img::History& history() const { return history_; }
    QRect docRect() const { return {0, 0, doc_.width(), doc_.height()}; }

    QString path() const { return path_; }
    QString title() const;
    // Dossier du dernier enregistrement, ou de la dernière exportation réussie, de ce document pendant la session (PhotoCraft #1826)
    QString saveFolder() const { return saveFolder_; }
    void setSaveFolder(const QString& dir) { saveFolder_ = dir; }
    void setUntitledName(const QString& name)
    {
        untitled_ = name;
        if (fresh_) history_.setOpenSnapshotName(title().toStdString()); // l'instantané d'ouverture porte le nom du document
    }
    // Calque › Objets dynamiques › Modifier le contenu : ce document est le contenu contentsId d'un objet dynamique de
    // parent ; l'enregistrer met à jour les occurrences de l'objet dans parent
    void setSmartParent(Session* parent, uint64_t contentsId)
    {
        smartParent_ = parent;
        smartContentsId_ = contentsId;
    }
    Session* smartParent() const { return smartParent_; }
    uint64_t smartContentsId() const { return smartContentsId_; }
    // Une observation par fichier, hors historique et commune à toutes les vues du document.
    struct LinkedFile {
        img::LinkedFileStamp last;
        bool missing = false;
    };
    using LinkedFiles = std::map<std::string, LinkedFile>;
    LinkedFiles& linkedFiles() { return linkedFiles_; }
    const LinkedFiles& linkedFiles() const { return linkedFiles_; }
    bool isModified() const { return modified_; }
    uint64_t revision() const { return revision_; } // change à chaque modification à enregistrer (copies de secours) ; jamais 0
    // Fichier › Automatisation › Modules externes Generator › Fichiers d'image : activé pour ce document (hors historique, comme dans Photoshop)
    bool imageAssets() const { return imageAssets_; }
    void setImageAssets(bool on) { imageAssets_ = on; }
    // Journal de l'historique dans les métadonnées : les lignes s'ajoutent à l'historique que garde le fichier, et entrent dans
    // le paquet à l'enregistrement. Annuler ne les retire pas
    void logToMetadata(const QString& line);
    void writeLogToMetadata();
    // Fichier › Informations : une étape de l'historique
    // xmp : le paquet où les données audio et vidéo ont changé ; sans lui, celui du document
    void setFileInfo(const img::Document::FileInfo& info, const std::optional<std::string>& xmp = {})
    {
        if (doc_.info == info && (!xmp || *xmp == doc_.xmp)) return;
        doc_.info = info;
        if (xmp) doc_.xmp = *xmp;
        commit(tr("Informations"));
    }
    // La « Taille » de la Pipette au zoom de la vue (le pourcentage montré) : à 100 % et en dessous, une moyenne de N sur N couvre
    // (N + 1) × (N + 1) pixels de l'écran, donc plus de pixels de l'image quand la vue s'éloigne ; au-dessus, ou sans zoom (les
    // échantillons posés), le carré centré de N pixels (PhotoCraft #11751)
    struct SampleBox {
        SampleBox(int n, double z = 0) : size(n), zoom(z) {}
        int size;
        double zoom;
        QRect around(QPoint p) const;
    };
    // Couleur (alpha droit) moyennée sur un carré de size × size autour du pixel p, rognée au document : image
    // fusionnée, ou seulement le calque actif. Vide hors du document ou sur des pixels transparents.
    std::optional<QColor> sampleColor(QPoint p, int size, bool allLayers = true) const;
    // La couleur d'outil que donne la Pipette : opaque, et les valeurs mêmes d'un document 32 bits
    std::optional<QColor> pickColor(QPoint p, SampleBox size, img::SampleLayers from = img::SampleLayers::All) const;
    // Document Lab de 8 ou 16 bits : L (0 à 100), a et b tels que gardés, moyennés de même ; rien dans un autre mode
    std::optional<std::array<float, 3>> pickLab(QPoint p, SampleBox size, img::SampleLayers from = img::SampleLayers::All) const;
    // La valeur du masque visé, en gris : ce que lit la Pipette sur « Calque actif » et « Actif et inférieurs »
    std::optional<QColor> pickMask(QPoint p, int size) const;
    // La couche visée au lieu de l'image, en gris, quel que soit « Échantillon » : mode Masque, couche alpha (PhotoCraft
    // #32957) ou une seule couche de couleur, en tons (#32967). aimed : une couche est visée ; un ton direct ne l'est pas
    std::optional<QColor> pickChannel(QPoint p, SampleBox size, img::SampleLayers from, bool& aimed) const;
    // Pour le sélecteur de couleurs, en Multicouche : le ton de la seule couche visée, alpha ou encre (PhotoCraft #25359)
    std::optional<QColor> pickInkTone(QPoint p, int size) const;
    // La même moyenne de l'image, dans les valeurs du document (panneau Informations)
    std::optional<img::Readout> sampleValues(QPoint p, SampleBox size) const;
    std::optional<float> quickMaskValue(QPoint p) const; // le masque du mode Masque, 1 sélectionné ; vide : hors de ce mode ou de l'image
    std::optional<float> quickMaskInk(QPoint p) const; // 1 − masque du mode Masque en RVB 32 bits ; vide : autre cas, ou valeur hors de 0 à 1
    // Pipettes des réglages : l'image avant le réglage, sous le calque de réglage index (ou, index < 0, avec les
    // pixels du calque actif d'avant l'aperçu)
    std::optional<QColor> sampleBeforeAdjustment(QPoint p, int size, int index) const;
    // Le même prélèvement dans les lignes de Niveaux d'un document CMJN (clarté du cyan, du magenta et du jaune) ou Lab (L, a, b,
    // 0..1) : les valeurs du document, dont une couleur d'écran n'est qu'une approximation (PhotoCraft #25748)
    std::optional<std::array<float, 3>> sampleRowsBeforeAdjustment(QPoint p, int size, int index) const;
    // Vignette de l'image fusionnée (côté le plus long : maxSide au plus), calculée par bandes (panneau Navigation)
    QImage thumbnail(int maxSide) const;
    // Points de l'outil Échantillonnage de couleur (dix au plus, comme dans Photoshop). Poser, déplacer et supprimer
    // sont des étapes d'historique (PhotoCraft #11728) ; record à faux : pendant le geste, commitSamplers la fait à la fin
    static constexpr int kMaxSamplers = 10;
    const std::vector<QPoint>& samplers() const { return samplers_; }
    void setSamplers(std::vector<QPoint> points, bool record = true);
    enum class SamplerStep { New, Drag, Delete };
    void commitSamplers(SamplerStep step);
    // Mode d'affichage de chaque point (InfoPanel::Readout), gardé avec lui, sans étape d'historique
    const std::vector<int>& samplerModes() const { return samplerModes_; }
    void setSamplerMode(int index, int mode);
    // Ligne de l'outil Règle, gardée dans le document (pas un état d'historique)
    void setRulerZero(QPointF at); // le point zéro des règles, hors de l'historique (PhotoCraft #19589)
    void setRuler(const std::optional<img::Document::RulerLine>& r);
    void mapSamplers(const std::function<QPoint(QPoint)>& f); // géométrie : les points suivent l'image
private:
    void syncSamplers();
    void readSamplers();
public:
    // Outil Comptage (dans l'historique, comme dans Photoshop) ; le premier repère crée « Groupe de comptage 1 »
    void addCount(QPointF at);
    void removeCount(int group, int index);
    void moveCount(int group, int index, QPointF to);
    void clearCount(); // repères du groupe actif
    static img::CountGroup countDefaults(); // couleur et tailles du prochain groupe : celles de la dernière modification
    void newCountGroup(const QString& name);
    void deleteCountGroup();
    void setActiveCountGroup(int group);
    // Sans groupe, rien ; avec `first`, le premier est créé, la modification comprise, en une seule étape (PhotoCraft #33358)
    void editCountGroup(const std::function<void(img::CountGroup&)>& change, const QString& label, bool first = false);
    int countTotal() const;
    // Un trait du Pinceau de sélection produit un seul état d'historique au relâchement.
    void selectionBrush(img::Mask result);
    // Outil Annotation (dans l'historique). La note choisie (celle du panneau Annotations) n'en fait pas partie.
    int addNote(QPointF at, const QString& author, img::Rgba8 color);
    void setNoteText(int index, const QString& text);
    void setNoteAuthor(int index, const QString& author);
    void setNoteColor(int index, img::Rgba8 color);
    void moveNote(int index, QPointF to, bool commitNow);
    void deleteNote(int index);
    void clearNotes();
    void importNotes(std::vector<img::Note> notes);
    // Fichier › Importation › Images vidéo dans des calques… : une image par calque (« Image 1 », « Image 2 »…), aplatie
    // dans le format du document, au-dessus du calque actif ; un état d'historique
    bool insertFrameLayers(const std::vector<img::VideoFrame>& frames);
    // Montage : la tête de lecture ou ses réglages changent sans état d'historique (PhotoCraft) ; le document est modifié.
    // Faux si change refuse, ou pendant une transformation
    bool changeTimeline(const std::function<bool(img::Document&)>& change);
    // Calques vidéo : un état d'historique ; rend la raison du refus, vide en cas de succès
    QString editVideo(const QString& label, const std::function<std::string(img::Document&)>& change);
    // Fichier › Importation › Annotations… : à la suite, un état d'historique
    int selectedNote() const { return selectedNote_ < static_cast<int>(doc_.notes.size()) ? selectedNote_ : -1; }
    void selectNote(int index);
    // Taille du document aplati (RVB 8 bits) et avec ses calques, en octets, comme « Doc » dans le panneau Infos
    std::pair<qint64, qint64> documentSizes() const;
    // Edition › Basculer vers le dernier état : entre l'état actuel et le précédent
    void setLegacyUndo(bool on) { legacyUndo_ = on; }
    void toggleLastState();
    // Les pas du panneau Historique et de Basculer vers le dernier état : celui-ci reste proposé après eux
    void stepBack();
    void stepForward();
    bool undoOrRedoLast() const { return undoOrRedoLast_; }
    // Le document entier est remplacé (Version précédente), en un état d'historique
    void replaceDocument(img::Document doc, const QString& label);
    void replaceWithFile(img::Document doc, const QString& label); // Version précédente : les couches enregistrées restent les mêmes
    // Image › Mode et profils : comme replaceDocument ; un autre mode cible l'image entière, sauf couche alpha
    void replaceColors(img::Document doc, const QString& label);
    // Montre doc sans état d'historique (aperçu d'une boîte ; même taille que le document)
    void previewDocument(const img::Document& doc);
    // Les couleurs d'avant pendant l'aperçu de Convertir en profil, que l'onglet nomme encore (PhotoCraft 721044f087)
    const std::optional<img::DocumentColor>& converting() const { return converting_; }
    void setConverting(std::optional<img::DocumentColor> from);
    void markSaved(const QString& path);
    // Ce que contient un fichier, pris au moment de la commande : l'écriture dure, et le document peut changer avant sa fin
    struct Saving {
        img::Document doc; // partage ses tuiles
        uint64_t revision = 0, state = 0;
        std::optional<std::pair<qint64, QDateTime>> stamp; // celui du fichier, une fois écrit
        std::shared_ptr<const img::StoredHistory> history; // d'un .imagine qui le garde (withHistory)
        int historyLimit = 0;                              // en Mo
    };
    Saving saving() const { return {doc_, revision_, history_.stateId(history_.index()), {}, {}, 0}; }
    Saving withHistory(); // saving, et l'historique que le fichier garde avec le document
    static bool writeStored(const Saving& saving, const QString& path, QString& error, std::optional<bool> preview, QString* note); // dans tout fil
    void markSaved(const QString& path, const Saving& written); // modifié depuis, il le reste
    void noteOwnCopy(const Saving& written); // une copie écrite sur le fichier du document : Version précédente reprend ce canevas (PhotoCraft #28255)
    // Affichage › Afficher le calque actif seul (PhotoCraft #9705) : pour toutes les vues du document, ni étape ni enregistrement
    bool activeLayerOnly() const { return activeLayerOnly_; }
    void setActiveLayerOnly(bool on);
    // Le document tel qu'il a été ouvert ou créé (Comparer avec l'original), et la géométrie que le fichier enregistré en garde
    const img::Document& opened() const { return opened_; }
    void takeSavedGeometry(img::Document& file) const;
    // Fichier d'un objet lié : Version précédente le redresse aussi, comme l'objet placé
    bool upright() const { return upright_; }
    void setUpright(bool on) { upright_ = on; }
    // Son fichier a été lu comme une photo RAW, au besoin par Ouvrir sous ; un enregistrement réussi l'oublie
    void setRawOriginal(bool on) { rawOriginal_ = on; }
    bool rawOriginal() const { return rawOriginal_; }
    void setUnsaved(bool on) { setModified(on); } // document fait d'autres (Diviser, Fusionner les couches), ou fermé sans rien perdre
    // Un autre document vient d'être enregistré par-dessus le fichier de celui-ci, qui n'est plus celui du disque
    // (#6597) ; l'accueil ne revient plus à ce document pour ce fichier jusqu'à son prochain enregistrement
    void setFileReplaced() { fileReplaced_ = true, setModified(true); }
    bool fileReplaced() const { return fileReplaced_; }
    // Le fichier du document tel qu'il l'a lu ou écrit, taille et date : Fichier › Enregistrer demande avant de remplacer
    // celui qu'une autre application a modifié depuis (#6596). Un fichier disparu ne compte pas comme modifié
    static std::optional<std::pair<qint64, QDateTime>> fileStampOf(const QString& path); // vide : pas de fichier
    void setFileStamp(const std::optional<std::pair<qint64, QDateTime>>& stamp) { fileStamp_ = stamp; }
    bool changedOnDisk() const;
    const std::optional<std::pair<qint64, QDateTime>>& fileStamp() const { return fileStamp_; }
    // Relu d'une copie de secours : à enregistrer, sur son fichier s'il en avait un, tel qu'il le connaissait
    void setRecovered(const QString& name, const QString& path, const std::optional<std::pair<qint64, QDateTime>>& stamp);

    // Image fusionnée de tout le document (RGBA prémultiplié).
    QImage render() const;
    // Le calque actif seul (avec son masque et ses effets), rogné à ses pixels non transparents ; vide s'il
    // n'a rien de visible. Sert à Calque › Exportation rapide au format PNG.
    QImage renderActiveLayer() const;
    // Les calques choisis qui ont des pixels, du haut vers le bas, chacun seul et rogné, avec son nom de fichier sans
    // extension : caractères interdits en « _ », noms égaux numérotés en descendant (« Logo », « Logo-1 »)
    struct LayerAsset {
        QString name;
        QImage image;
        int layer = -1; // document entier sinon indice du calque dans la pile
        QPoint origin{}; // coin supérieur gauche après rognage, dans le document
        bool clipping = false; // l'image est celle de tout son masque d'écrêtage
    };
    std::vector<LayerAsset> selectedAssets() const;
    // Sélection › Plage de couleurs : sur l'image fusionnée ; une sélection active limite le résultat
    // (PhotoCraft, comme Photoshop). Rend faux si rien n'est sélectionné.
    bool colorRangeSelect(const img::ColorRangeOptions& o);
    // Image › Opérations : result 0 nouvelle couche, 2 sélection (le nouveau document est fait par la fenêtre)
    bool applyCalculations(const std::vector<float>& values, int result);
    // Le calque i seul, dans ses groupes (leur opacité et leur mode comptent) ; trim : rogné à ses pixels
    // corner : place du coin de l'image rognée ; clipping : son masque d'écrêtage entier, s'il en a un, et le dit
    QImage renderLayerAlone(int i, bool trim, QPoint* corner = nullptr, bool* clipping = nullptr) const;
    // Fichier › Exportation › Calques vers fichiers (règle de PhotoCraft) : un fichier par calque (pas par
    // groupe), numérotés du haut vers le bas, les calques et les groupes comptés à part à chaque niveau ;
    // nom « préfixe_0000_nom », « préfixe_0000s_0000_nom » dans un groupe. visibleOnly : les calques masqués
    // (ou dans un groupe masqué) sont sautés, en gardant leur numéro.
    struct LayerFile {
        int layer;
        QString name; // sans extension
    };
    std::vector<LayerFile> layerFileNames(const QString& prefix, bool visibleOnly) const;

    // Les outils modifient les pixels eux-mêmes, signalent la zone, puis valident l'action.
    void notifyPixels(const QRect& r);
    // Un trait commence sur la cible. Sur un masque filtrant, l'image suit alors le trait, dès que les filtres sont calculés ;
    // s'ils ne le sont pas avant la fin, elle change après. À n'appeler que pour un outil qui ne lit pas l'image pendant son trait
    void beginLiveFilterMask();
    // Le masque filtrant tel que les outils l'ont peint, sans le dire modifié ; rien s'il n'est pas la cible
    std::optional<img::LayerMask> filterMaskPainted() const;
    // Pour l'aperçu du prochain clic : les filtres calculés de cet objet, ou à calculer en attendant ready dans n'importe quel fil. Vide
    // tant qu'ils ne sont pas prêts sur un grand document, ou si seule l'interface sait les calculer
    struct FilterMaskFilters {
        std::shared_ptr<const img::FilterMaskRender> render;
        std::shared_future<void> ready;
    };
    FilterMaskFilters filterMaskFilters();
    void endLiveFilterMask();
    void commit(const QString& label, img::History::Change change = img::History::Change::Other);
    // La même chose à la fin d'un geste de l'utilisateur. Sur le masque filtrant d'un grand objet dont les filtres se calculent encore,
    // l'image et l'état d'historique suivent quand le rendu est prêt (isLate)
    void commitStroke(const QString& label);
    // Flèches successives sur le même objet. Un clic, un changement de cible, une sauvegarde ou
    // un autre état d'historique mettent fin à la série, même si on revient à l'objet précédent.
    void nudge(const QString& target, int pauseMs, const std::function<void()>& move);
    void endNudges() { nudgeAt_.invalidate(); }
    // Remplace l'état courant de l'historique par le document (une suite de changements en un seul état)
    void amendLast();
    // Un glisser le long des yeux du panneau Calques : ses changements ne font qu'un état (PhotoCraft cdd74e5f53)
    void beginEyeSweep() { eyeSweep_ = 0, sweepModified_ = modified_; }
    void endEyeSweep() { eyeSweep_.reset(); }
    void dropEyeSweep(); // Échap : l'état du glisser part de l'historique avec lui

    // Modifie un calque comme s'il était seul sélectionné, puis rend la sélection, aussi dans l'état d'historique créé
    void withLayerAlone(int layer, const std::function<void()>& edit);

    void setHistoryLimit(int states); // Préférences › Performances › États d'historique
    void undo();
    void redo();
    void jumpTo(int index);

    void setActiveLayer(int i, bool reveal = true); // reveal : ses groupes fermés s'ouvrent dans le panneau Calques
    // Ctrl + clic dans le panneau : ajoute le calque à la sélection ou l'en retire ; Maj + clic : sélectionne
    // tous les calques affichés entre le calque actif et celui-ci (rows : index des lignes du panneau).
    void toggleLayerSelected(int i);
    // Le calque choisi le premier, quand ils l'ont été un par un ; -1 pour une suite de calques, qui n'a pas d'ordre
    int firstClickedLayer() const;
    // listed : les lignes du panneau Calques quand son filtre agit ; seuls ces calques sont pris
    void selectAllLayers(const std::vector<int>* listed = nullptr);
    // Sélection › Désélectionner les calques (PhotoCraft) : plus aucun calque actif ni sélectionné ; pas une étape d'historique
    void deselectLayers();
    void setLayerSelection(const std::vector<int>& layers, int active); // ces calques sélectionnés, active actif
    void reverseLayers(); // Calque › Disposition › Inverser
    // Calque › Lier les calques (au moins deux calques sélectionnés) ; s'ils sont déjà liés ensemble : Délier
    bool selectedLayersLinked() const;
    bool canLinkLayers() const { return doc_.selectedLayers().size() >= 2 || selectedLayersLinked(); }
    void toggleLinkLayers();
    bool linkLayers(bool on); // calques choisis ; false : rien à lier ou à délier
    void selectLinkedLayers(); // Calque › Sélectionner les calques liés
    static QString filterEditLabel(QString name); // l'étape de la modification d'un filtre dynamique
    // L'œil d'un filtre dynamique, celui de tous, et leur suppression : l'étape dit l'effet et l'état obtenu (PhotoCraft #30611)
    static QString filterEyeLabel(const img::SmartFilter& f, bool on);
    static QString filtersEyeLabel(bool on);
    static QString clearFiltersLabel();
    // Calques liés par propriété (core/propertylink.h) : les calques sélectionnés et ceux du groupe du calque actif
    std::vector<int> propertyLinkLayers() const { return img::propertyLinkTargets(doc_); }
    bool canLinkByProperty() const;
    bool linkByProperty(uint16_t parts); // 0 : le groupe entier est délié. Faux : rien n'a changé
    bool leavePropertyLink();            // les calques sélectionnés quittent leur groupe
    // Calque › Masquer les calques (les calques sélectionnés) ; s'ils sont tous masqués : Afficher les calques
    bool selectedLayersHidden() const;
    void toggleSelectedLayersVisible(); // Sélection › Tous les calques : tous sauf l'arrière-plan, comme dans Photoshop
    void selectLayerRange(int i, const std::vector<int>& rows);
    void addLayer(bool below = false); // below : sous le calque actif, au-dessus de l'arrière-plan
    bool canGroupLayers() const;
    void anchorNewLayer();
    void beginBrushLayer(bool below = false); // le premier trait valide la création dans le même état d’historique
    // Supprime les calques sélectionnés ; withContent faux : un groupe actif est seulement dissocié.
    // toColors : touche Suppr en mode Masque, les couches de couleur deviennent actives ; Annuler rend le Masque actif
    // byKey : la touche Suppr nomme l'état « Supprimer le calque », même pour un groupe (PhotoCraft #30498)
    void removeLayer(bool withContent = true, bool toColors = false, bool byKey = false);
    // Un des calques choisis est tout verrouillé, par lui-même ou par un groupe : il ne se supprime pas. Le verrou d'un plan de
    // travail et le mode Masque ne l'empêchent pas (PhotoCraft #30489)
    bool deletionLocked() const;
    // Le voile du mode Masque est la cible
    bool quickMaskTargeted() const { return alphaTarget() >= 0 && doc_.channels[static_cast<size_t>(alphaTarget())].quickMask; }
    // Calque › Supprimer › Calques masqués : les calques et groupes masqués, avec leur contenu
    bool hasHiddenLayers() const;
    bool canRemoveHiddenLayers() const;
    bool goesWithHidden(int i) const; // il part avec Supprimer › Calques masqués
    QString fillPathRefusal(int index, double feather, const std::vector<int>& subs = {}); // vide : il y a de quoi remplir
    void removeHiddenLayers();
    static std::string copySuffix();
    // Les calques sélectionnés ; name : celui d'une copie seule ; board : l'identifiant du plan de travail de ce document
    // où va la copie d'un seul calque (PhotoCraft #27140) ; le sien ne change rien. error : pourquoi c'est refusé
    bool duplicateLayer(const QString& name = QString(), uint64_t board = 0, QString* error = nullptr);
    // Ce que répondent les commandes de calques dans un mode sans calques (Bitmap, Couleurs indexées, Multicouche) ;
    // vide dans les autres modes
    QString layerModeRefusal() const;
    // Pourquoi Dupliquer le calque est grisé : pas de calque actif, ou un mode sans calques (Bitmap, Couleurs indexées,
    // Multicouche), comme Calque › Nouveau de PhotoCraft (#27888) ; vide quand la copie est possible
    QString duplicateRefusal() const;
    // Où tombent des calques glissés depuis un autre document (PhotoCraft layer_transfer.rs) : décalés de at, centrés sur
    // le point at, à leur place, ou au centre de la zone de travail
    struct LayerLanding {
        enum class Kind { Offset, At, Keep, Center } kind = Kind::Keep;
        QPointF at{};
        QString step{};     // collés : le nom de l'état, et la sélection s'en va
        uint64_t board = 0; // collés dans ce plan de travail
    };
    // Copie dans ce document les calques sélectionnés d'un autre. artboard, pour la boîte Dupliquer le calque :
    // l'identifiant du plan de travail qui les reçoit, 0 pour Zone de travail ; un glisser n'en donne pas
    // Dupliqué par la boîte, un plan de travail se place à côté de ce qui est là et la zone de travail grandit
    // (PhotoCraft #28103) ; error : pourquoi la copie est refusée, s'il y a de quoi le dire
    bool receiveLayers(const img::Document& from, const QString& name, std::optional<uint64_t> artboard = std::nullopt, QString* error = nullptr,
                       const std::optional<LayerLanding>& landing = std::nullopt);
    // Les pixels sélectionnés en cours de déplacement, là où ils étaient, en un calque pour un autre document ; rien pour un
    // masque, une couche ou plusieurs calques sélectionnés
    std::optional<img::Layer> liftedLayer() const;
    // Les calques d'avant un geste abandonné, sans étape d'historique
    void takeBackLayers(std::vector<img::Layer> layers, int active);
    // Couleur des calques sélectionnés (clic droit sur l'œil) : « Propriétés du calque »
    void setLayerColor(int color);
    // Couleur du calque actif dans l'état qui vient d'être enregistré (boîtes Nouveau calque, Nouveau groupe…)
    void amendLayerColor(int color);
    void amendClipping(int i); // le calque i écrêté sur celui du dessous, dans le dernier état d'historique
    // Calque › Nouveau › Calque… : un calque avec les réglages de la boîte, en un seul état « Nouveau calque ».
    // clip : écrêté sur le calque du dessous ; neutral : rempli de cette couleur (couleur neutre du mode)
    QString nextLayerName() const { return tr("Calque %1").arg(layerCounter_ + 1); }
    void newLayer(const QString& name, int color, img::BlendMode mode, int opacity, bool clip, std::optional<img::Rgba8> neutral);
    // Alt + glisser de l'outil Déplacement : copie des calques sélectionnés, sans état d'historique (le geste
    // entier devient « Déplacement », comme dans PhotoCraft)
    bool duplicateForMove();
    void arrangeLayers(int delta, const QString& label); // Document::arrange
    void moveLayerUp() { arrangeLayers(+1, tr("Rapprocher")); }
    void moveLayerDown() { arrangeLayers(-1, tr("Eloigner")); }
    void moveLayerToFront() { arrangeLayers(std::numeric_limits<int>::max(), tr("Premier plan", "disposition")); }
    void moveLayerToBack() { arrangeLayers(std::numeric_limits<int>::min(), tr("Arrière-plan", "disposition")); }
    // Glisser dans le panneau : le bloc du calque i arrive à l'index at (compté sans lui), à la profondeur depth.
    void moveLayerBlock(int i, int at, int depth);
    // Calques sélectionnés glissés ensemble dans le panneau Calques (Alt : leurs copies) ; la place est celle de
    // Document::moveBlocks, donnée par le calque de référence ref : sous lui (dans son groupe ouvert, into) ou au-dessus ;
    // ref < 0 : en bas de la pile
    // Le calque content, un objet dynamique ou des pixels qui le deviennent, prend la place de l'image du cadre (PhotoCraft
    // layer.frame.setContent). Faux : rien n'a changé, error dit pourquoi
    bool fillFrame(uint64_t frame, uint64_t content, bool copy = false, QString* error = nullptr);
    bool moveSelectedBlocks(int ref, bool into, int depth, bool copy);
    void previewLayerDrop(int layer, int ref, bool into, int depth, bool copy);
    void clearLayerDrop();
    const img::Document* layerDropPreview() const { return dropPreview_.get(); }
    void mergeDown(); // avec le calque du dessous ; un groupe, ou plusieurs calques sélectionnés, en un calque

    // Groupes
    QString nextGroupName() const;
    void newGroup(const QString& name, img::BlendMode mode = img::BlendMode::PassThrough, int opacity = 100, bool below = false);
    bool groupSelected(const QString& name, img::BlendMode mode = img::BlendMode::PassThrough, int opacity = 100, bool fromLayers = false, bool footer = false);
    bool ungroupLayers(); // groupe actif : dissous ; calque dans un groupe : il en sort
    enum class GroupScope { Single, All, Others };
    void setGroupExpanded(int i, bool on, GroupScope scope = GroupScope::Single);
    void collapseAllGroups(); // seul le menu Réduire tous les groupes crée une étape d’historique
    bool activeIsGroup() const { return doc_.activeLayer() && doc_.activeLayer()->group; }
    void flatten();
    bool mergeVisible(); // Calque › Fusionner les calques visibles
    void setLayerVisible(int i, bool visible);
    void setLayerBlend(int i, img::BlendMode mode);
    void renameLayer(int i, const QString& name, bool commitNow = true);
    // Renommer les calques choisis en un état : number ajoute un numéro de digits chiffres depuis start (« Image 001 »)
    void renameSelectedLayers(const QString& name, bool number, int start, int digits);
    // L'opacité se règle en direct ; commitLayerOpacity() valide l'action une fois le réglage fini.
    void setLayerOpacity(int i, int percent);
    // Tampon des calques visibles : leur image, dans un nouveau calque au-dessus du calque actif (PhotoCraft stampVisible)
    bool stampVisible();
    // Estampiller vers le bas ; plusieurs calques : une copie d'eux fusionnée dans un nouveau calque au-dessus. Faux : why dit pourquoi
    bool stampDown(QString* why = nullptr);
    // Afficher ce calque seulement (Alt + clic sur l'œil dans Photoshop) ; une seconde fois rend l'affichage des autres
    bool showOnly(int i);
    std::optional<std::pair<uint8_t, uint8_t>> lockToggle() const; // Ctrl+/ : les verrous à changer et leur valeur
    void setLayerLocks(int i, uint8_t locks); // bits de img::Lock
    // Appliquer une image passe outre les verrous du calque lui-même, dont la transparence reste, pas ceux de son groupe (PhotoCraft #14476)
    struct ImageApplied {
        explicit ImageApplied(Session* s) : session(s) { s->appliesImage_ = true; }
        ~ImageApplied() { if (session) session->appliesImage_ = false; }
        Q_DISABLE_COPY_MOVE(ImageApplied)
        QPointer<Session> session;
    };
    // Les outils de peinture peuvent-ils modifier la cible ? (pixels verrouillés : non, sauf sur le masque)
    bool targetLocked() const;
    // Vrai, avec la raison dans la barre d'état : peindre un calque vidéo avant le début de son plan ne garderait rien
    // (PhotoCraft 5e7375a4d4). pixels : la commande peint le calque quelle que soit la cible
    bool refusedBeforeClip(bool pixels = false);
    // Vrai, avec la raison : le masque filtrant est la cible, et le repeindre perdrait l'effet d'un filtre non pris en charge
    // (PhotoCraft #15448)
    bool filterMaskKept() { return editingFilterMask() && keptFilterStays(doc_.active()); }
    bool maskLocked() const; // calque actif « Tout verrouiller », le sien ou celui d'un groupe : son masque ne change pas
    std::vector<int> maskTargets() const; // calques qui recevraient un nouveau masque ; vide : aucun, ou l'un est tout verrouillé
    // typed : valeur tapée dans le champ ; plusieurs de suite sur le même calque ne font qu'un état (PhotoCraft #20305)
    void commitLayerOpacity(bool typed = false) { commitLevel(false, typed); }
    void setLayerFillOpacity(int i, int percent); // Fond du panneau Calques
    void commitLayerFillOpacity(bool typed = false) { commitLevel(true, typed); }
    // Les mêmes réglages pour tous les calques sélectionnés, comme le panneau Calques de Photoshop (un seul état
    // d'historique ; l'opacité et le fond se valident par commitLayerOpacity et commitLayerFillOpacity)
    void setSelectedBlend(img::BlendMode mode);
    // Le mode survolé dans la liste ouverte, montré sans rien valider ; rien : les modes d'avant (PhotoCraft #22767)
    void previewBlend(std::optional<img::BlendMode> mode);
    void setSelectedOpacity(int percent);
    void setSelectedFillOpacity(int percent);
    // Ce que la boîte de Transformation manuelle ouverte retient du panneau Calques (PhotoCraft #17889, #20038) : tout l'en-tête
    // dès l'ouverture sur une forme dynamique ; une fois la boîte changée, le filtre et les verrous d'un calque de pixels, de
    // texte ou d'un objet dynamique lié, avec le fond de ce dernier. rows : les lignes et le pied, tant qu'une boîte est ouverte
    struct HeaderHold {
        bool rows = false, blend = false, fill = false, filter = false, locks = false;
        bool operator==(const HeaderHold&) const = default;
    };
    HeaderHold headerHold(bool boxChanged) const;
    bool inBox(int i) const; // le calque i est de ceux que la boîte ouverte transforme
    img::Document restingDocument() const; // le document sans la transformation ouverte : ses calques entiers, à leur place
    void setSelectedLocks(uint8_t mask, uint8_t values);
    void unlockLayer(int i); // tous ses verrous, qu'il soit choisi ou non
    void setSelectedLock(uint8_t bit, bool on) { setSelectedLocks(bit, on ? bit : 0); }
    // Styles de calque (Calque › Style de calque) : pas sur un calque de réglage ; l'arrière-plan
    // devient « Calque 0 ». Un nom vide : aperçu, sans état d'historique (la boîte Style de calque)
    bool canStyle(int i) const;
    bool effectsLocked(int i) const; // Tout verrouiller du calque lui-même : ses effets ne changent plus par la boîte Style de calque
    bool setLayerStyle(int i, std::optional<img::LayerStyle> style, const QString& label);
    // Le style, le mode et les opacités ensemble (boîte Style de calque, Options de fusion)
    void setStyleState(int i, std::optional<img::LayerStyle> style, img::BlendMode blend, int opacity, int fill, img::GlobalLight light,
                       std::optional<img::AdvancedBlending> advanced = std::nullopt, const img::Layer* original = nullptr);
    // Effacer le style de calque : les effets, et les options de fusion de ce qui n'est pas un groupe (mode, opacités, fusion
    // avancée), un état (PhotoCraft #30517)
    bool clearLayerStyles(const std::vector<int>& layers);
    // Effets glissés d'un calque à un autre dans le panneau Calques, copiés avec Alt : un effet, ou tous (−1), qui remplacent alors
    // le style du calque d'arrivée. Une étape pour les deux calques (PhotoCraft #1719)
    bool canTransferEffects(int from, int effect, int to) const;
    bool transferEffects(int from, int effect, int to, bool copy);
    bool setGlobalLight(img::GlobalLight light, const QString& label);
    bool rasterizeStyle();
    // Fichier › Scripts › Aplatir tous les effets de calque : rend le nombre de calques aplatis ; kept : les bases d'écrêtage laissées telles quelles (PhotoCraft #30004)
    int flattenAllEffects(int* kept = nullptr);
    bool canBakeStyle(int i) const; // Pixelliser le style de calque s'applique à ce calque
    void createStyleLayers();
    // Panneau Styles : le style sur les calques sélectionnés (add : ajouté à leurs effets, Maj + clic)
    bool applyStylePreset(const img::StylePreset& preset, bool add); // Calque › Style de calque › Créer un calque, sur le calque actif // Calque › Pixellisation › Style de calque : les effets dans les pixels du calque actif
    // Effet effect du calque i affiché ou masqué (œil du panneau Calques) ; effect −1 : tous (Effets)
    bool setEffectVisible(int i, int effect, bool visible);
    // Le déplacement se fait en direct (outil Déplacement) ; commit() valide l'action une fois fini.
    void moveActiveLayerBy(int dx, int dy);
    // Document::moveLocked, et l'arrière-plan d'un document Multicouche dont une seule encre, une couche alpha ou le Masque est
    // ciblé : ses encres ne se déplacent qu'ensemble (PhotoCraft #25413)
    bool moveLocked(int i) const { return doc_.moveLocked(i) || (doc_.movesInks(i) && alphaTarget_ >= 0); }
    // Fin d'un déplacement : dans un document à plans de travail, un calque libre qui sort du canevas l'agrandit
    // (PhotoCraft)
    void commitMove(const QString& label, bool nest = false); // nest : les calques rejoignent le plan de travail sous eux
    std::vector<int> movedBlocks() const;
    // Ce qui retient le déplacement de toute la sélection de calques : l'un d'eux, un calque lié (PhotoCraft #18139) ou un
    // calque rangé juste sous un groupe déplacé (PhotoCraft #18138 ; plus profond, il suit). Vide : rien
    QString moveRefusal() const;
    bool movesMaskAlone() const; // le masque de fusion délié, sans son calque
    // Affichage › Aperçu du motif : les déplacements font revenir les pixels par le bord opposé
    void setWrapMoves(bool on) { wrapMoves_ = on; }
    bool wrapMoves() const { return wrapMoves_; }
    // Outil Déplacement avec une sélection : les pixels sélectionnés de la cible (calque, masque ou couche alpha)
    // se déplacent, la sélection les suit. duplicate (Alt) : l'original reste. moveSelectedTo() prend le
    // déplacement total depuis le début ; endMoveSelected() valide (« Déplacement »). Renvoie un message d'erreur.
    QString beginMoveSelected(bool duplicate, img::Rgba8 background);
    static QString emptyMoveWhy(); // son refus d'une zone sans pixels, dit par une alerte (PhotoCraft #27188)
    // Outils de sélection : le contour seul se déplace (glisser à l'intérieur, flèches). moveOutlineTo() prend le
    // déplacement total depuis start ; endMoveOutline() valide « Déplacer la sélection ».
    // En Aperçu du motif, le contour fait le tour de l'image ; carried : il suit des calques, et ne le fait qu'avec eux
    // (PhotoCraft #21860)
    void moveOutlineTo(const img::Mask& start, int dx, int dy, bool carried = false);
    bool movedLayersWrap() const; // un calque choisi au moins revient par le bord opposé : ni texte, ni forme, ni objet dynamique
    // La sélection actuelle dépassait de l'image : whole la porte entière, son coin à origin dans le document. Le contour
    // déplacé montre de nouveau ce qui était dehors (PhotoCraft #18117)
    void endMoveOutline();
    bool isMovingSelected() const { return lifting_.has_value(); }
    // La pièce déplacée flotte : l'image est toujours composée, et la session garde le calque sans elle et la pièce entière.
    // resumeMoveSelected() reprend cette pièce au lieu de recouper ; ses déplacements forment un seul état d'historique.
    // Elle est posée par ce qui change le document, la sélection ou la cible, et par dropFloating().
    bool hasFloatingPixels();
    bool floatingCopy() const { return movedPiece_ && movedPiece_->copy; } // née d'un glisser avec Alt
    bool resumeMoveSelected();
    void dropFloating();
    // Le point du document est dans la sélection, là où elle se voit : une pièce qui flotte compte où elle est, même hors de l'image
    bool insideSelection(QPoint p);
    img::Rect movedPixels() const { return lifting_ ? lifting_->bounds.translated(liftedBy_.x(), liftedBy_.y()) : img::Rect{}; }
    void moveSelectedTo(int dx, int dy);
    void endMoveSelected();

    // Masque de fusion du calque actif (Calque › Masque de fusion). La cible est ce que les outils de peinture
    // modifient : les pixels du calque ou son masque (clic sur l'une ou l'autre vignette du panneau Calques).
    enum class MaskKind { RevealAll, HideAll, RevealSelection, HideSelection, FromTransparency };
    bool hasMask() const { return doc_.activeLayer() && doc_.activeLayer()->mask.has_value(); }
    bool addMask(MaskKind kind);
    void deleteMask(); // des masques composés, le masque choisi seul
    bool canApplyVectorMask() const;
    void applyVectorMask(); // dans les pixels, densité et contour progressif compris (PhotoCraft #31380)
    void applyMask();  // tous les masques composés ensemble
    bool canApplyMask() const;
    // Masques composés (LayerMask::more) : l'un des masques du calque actif est choisi. C'est lui que peignent les outils et que
    // règlent les commandes ; les autres calques n'ont que leur premier masque de choisi. Le choix n'est pas dans l'historique.
    const img::LayerMask* chosenMask() const { return doc_.chosenMask(); }
    void chooseMask(int k); // le masque k devient aussi la cible
    bool canAddExtraMask() const;
    bool addExtraMask(); // un masque de plus, choisi : d'après la sélection, sinon blanc ; il croise les autres
    bool setMaskOp(img::MaskOp op);
    bool setMaskInverted(bool on); // les pixels du masque ne changent pas
    bool canMoveMask(int by) const;
    // Vignette d'un masque de fusion, ou du masque vectoriel, glissée sur un autre calque : il y passe, ou s'y copie. Rien : le
    // dépôt est refusé. Une étape ; le calque actif ne change pas (PhotoCraft #10485, #16787, #27085)
    enum class MaskDrop { Refused, Free, Replaces, ShapePath };
    MaskDrop maskDrop(bool vector, int from, int to, bool copy) const;
    bool dropMask(bool vector, int from, int to, bool copy);
    bool moveMask(int by); // de rang dans la liste : l'ordre compte pour soustraire et exclure
    bool renameMask(const QString& name);
    // Masque dynamique (dynamicmask.h) : premier masque du calque actif, ou un de plus, qui croise les autres
    bool canAddDynamicMask(img::DynamicMask::Kind kind) const;
    bool addDynamicMask(img::DynamicMask::Kind kind);
    // Règle le masque dynamique choisi ; validate comme setMaskProperties. Rend pourquoi il ne le peut pas, ou rien
    QString setDynamicMask(const img::DynamicMask& d, bool validate);
    bool paintDynamicMask(); // le masque choisi devient un masque peint, avec ses valeurs d'aujourd'hui
    bool editingDynamicMask() const; // la cible est un tel masque : rien ne le peint
    static QString dynamicMaskName(img::DynamicMask::Kind kind);
    static const char* dynamicMaskIcon(img::DynamicMask::Kind kind);
    static QString maskName(const img::LayerMask& mask, int k); // vide : « Masque » et son rang
    static QString maskOpName(img::MaskOp op);
    static const char* maskOpIcon(img::MaskOp op);
    // Calque › Nouveau › Calque par Copier / par Couper (règles de PhotoCraft) : les pixels sélectionnés (sans
    // sélection, tout le calque) vont sur un nouveau calque au-dessus, et la sélection est désactivée. Sans
    // sélection, « par Copier » duplique le calque ; une forme seule est copiée entière, encore modifiable, et la
    // sélection reste, sauf si `pixels` demande ses pixels (PhotoCraft #27743). Faux si la zone sélectionnée est vide.
    // look : ce qu'une action donne au nouveau calque, dans le même état ; -1 ou vide : non donné
    struct ViaLook {
        QString name;
        double opacity = -1; // en %
        int blend = -1, color = -1;
    };
    bool viaLocked(bool cut) const; // Calque par Copier refusé : le calque verrouille tout
    bool layerVia(bool cut, img::Rgba8 background, bool pixels = false) { return layerVia(cut, background, pixels, ViaLook()); }
    bool layerVia(bool cut, img::Rgba8 background, bool pixels, const ViaLook& look);
    QString makeLayerVia(bool cut, img::Rgba8 background, bool pixels, const ViaLook& look); // sans l'état, dont elle rend le nom
    // Fichier › Scripts : rend le nombre de calques supprimés ou de masques aplatis (rien : pas d'état d'historique)
    int deleteEmptyLayers();
    int flattenAllMasks();
    // layer : un autre calque que le calque actif, qui reste choisi (Maj + clic sur une vignette, clic sur un lien)
    // mask : son rang ; -1, le masque choisi
    void setMaskEnabled(bool on, int layer = -1, int mask = -1);
    void resetMask(); // le masque du calque actif tout blanc, ses réglages gardés
    // Panneau Propriétés : densité (0 à 1) et contour progressif (px) du masque du calque actif. Sans validation,
    // l'aspect change seulement (glisser d'un curseur) ; commitMaskEdit() fait l'état d'historique.
    bool setMaskProperties(float density, float feather, bool validate);
    bool commitMaskEdit(); // faux : rien n'attendait
    bool setVectorMaskProperties(float density, float feather, bool validate); // même chose, masque vectoriel
    void setMaskLinked(bool on, int layer = -1, int mask = -1);
    // Un calque de réglage n'a pas de pixels : son masque est toujours la cible
    bool maskChosen() const { return editingMask_ && hasMask(); } // la vignette du masque elle-même, pas le masque d'un réglage par défaut
    // Réglage dont l'icône, pas le masque, a été cliquée : la peinture vise encore le masque, Définir une forme et un motif l'image (PhotoCraft #18822)
    bool adjustmentIconChosen() const { return activeIsAdjustment() && iconTarget_ == doc_.activeLayer()->uid && maskView() != 1; }
    bool editingMask() const { return alphaTarget() < 0 && (((editingMask_ || activeIsAdjustment()) && hasMask()) || editingFilterMask()); }
    // Masque filtrant (filtres dynamiques) de l'objet dynamique actif, cible des outils et des filtres
    bool editingFilterMask() const;
    void setEditingFilterMask(bool on);
    // Cible en niveaux de gris : le masque de fusion ou une couche alpha (les couleurs y passent en gris)
    bool grayTarget() const { return editingMask() || alphaTarget() >= 0; }
    // La cible a les couleurs des masques (ToolState::ColorPair). Une forme garde celles de l'image tant que son masque n'est
    // pas choisi, même s'il reçoit la peinture (PhotoCraft)
    bool maskColors() const
    {
        const img::Layer* l = doc_.activeLayer();
        return grayTarget() && (alphaTarget() >= 0 || editingMask_ || editingFilterMask() || !l || !l->shape);
    }
    // Édition › Remplir ne sait pas quel calque remplir : plusieurs sont choisis et la cible est leurs pixels, pas un
    // masque ni une couche (PhotoCraft #27902). Les raccourcis de remplissage direct gardent le calque actif
    bool severalToFill() const { return !grayTarget() && doc_.hasActive() && doc_.selectedLayers().size() > 1; }
    bool artHistoryModeAllowed(img::BlendMode mode) const;
    // L'état source de l'historique a le calque actif (ou son masque, si c'est la cible) : de quoi le peindre
    const img::Plane* historyPaintSource(bool erase, bool art = false) const;
    // À appeler avant de lire les pixels de la source : une partie peut être sur le disque de travail. Faux si elle ne s'y relit
    // pas ; la barre d'état le dit
    bool readHistorySource(bool erase, bool art = false);
    void reportUnreadable(); // après un retour refusé dans l'historique : dit pourquoi si c'est le disque de travail
    // Couleurs indexées : la source d'historique avec l'entrée de chaque pixel, pour les pixels du calque actif ; nullptr
    // ailleurs. Après une nouvelle conversion en Couleurs indexées, l'arrière-plan de la source peint celui du document :
    // chaque pixel garde son entrée et en prend la couleur dans la table actuelle (PhotoCraft #17840). remapped le dit.
    std::shared_ptr<const img::IndexedSource> historyIndexedSource(bool erase, bool* remapped = nullptr) const;
    // La source d'historique a une autre taille d'image que le document : « Effacer de l'historique » n'y peint pas les pixels
    // d'un calque (PhotoCraft #17691)
    bool historyOtherSize() const
    {
        return !grayTarget() && history_.hasSource() && (history_.sourceWidth() != doc_.width() || history_.sourceHeight() != doc_.height());
    }
    bool historyHasActiveLayer() const
    {
        if (historyOtherSize()) return false;
        // Les pixels d'un document passé en Bitmap ne reviennent pas d'une source d'un autre mode (PhotoCraft #27167)
        const auto bitmap = img::ColorMode::Bitmap;
        if (!grayTarget() && doc_.color.format.mode == bitmap && history_.hasSource() && history_.sourceFormat().mode != bitmap) return false;
        return historyPaintSource(true) != nullptr;
    }
    // Le calque de la source d'historique qui peint layer : le même calque ; à défaut, sur les pixels du calque, le seul
    // calque d'une source qui n'en a qu'un (PhotoCraft #12620) : toujours pour Effacer de l'historique, pour la Forme
    // d'historique (et l'artistique) quand ce calque est un calque de pixels et que la source a le mode et la profondeur
    // du document
    const img::Layer* historySourceLayer(const img::Layer& layer, bool erase) const
    {
        const img::History& h = history();
        if (const img::Layer* same = h.sourceLayer(layer.uid)) return same;
        if (editingMask() || alphaTarget() >= 0) return nullptr;
        const img::Layer* only = h.sourceOnlyLayer();
        if (!only || erase) return only;
        const bool pixels = only->hasPixels() && !only->group && !only->text && !only->fill && !only->smart && !only->adjustment && !only->shape;
        const img::PixelFormat then = h.sourceFormat(), now = doc_.color.format;
        return pixels && then.mode == now.mode && then.sample == now.sample ? only : nullptr;
    }

    // Couches (panneau Couches). c : −1 composite, 0.. les couleurs du mode, puis img::alphaBase + k la couche
    // alpha k (3 + k, ou 4 + k en CMJN).
    // Un clic cible la couche et ne montre qu'elle ; add (Maj) l'ajoute aux couches ciblées.
    void selectChannel(int c, bool add);
    // Sélection › Mode Masque (Q) : la sélection devient la couche temporaire « Masque » (surimpression rouge
    // sur ce qui n'est pas sélectionné), cible des outils ; en sortant, la couche redevient la sélection
    bool inQuickMask() const;
    // Une couche de plus tient-elle dans le document ? Sinon le refus est annoncé (img::kMaxDocumentChannels), avant tout changement
    bool admitChannel();
    // Le même pour un changement de mode ; un document ouvert avec plus de couches prend encore un mode qui n'en demande pas davantage
    bool admitMode(img::ColorMode mode);
    void toggleQuickMask(const img::AlphaChannel* defaults = nullptr);
    void setChannelVisible(int c, bool visible); // œil ; −1 : toutes les couches de couleur
    void toggleColorChannels(); // la touche à gauche du 1 (PhotoCraft #29289)
    // Multicouche n'a pas de composite : à défaut, sa première encre est la cible
    int alphaTarget() const
    {
        if (alphaTarget_ >= 0 && alphaTarget_ < static_cast<int>(doc_.channels.size())) return alphaTarget_;
        if (doc_.channels.empty() || img::hasComposite(doc_)) return -1;
        const auto ink = std::ranges::find_if(doc_.channels, &img::AlphaChannel::spot);
        return ink == doc_.channels.end() ? 0 : static_cast<int>(ink - doc_.channels.begin());
    }
    // Toutes les encres d'un document Multicouche ciblées ensemble : ce qui tient lieu de sa composite. alphaTarget() est
    // alors la première, ou celle que eachInk traite. Une seule encre n'est qu'une couche (PhotoCraft #28469, #19850)
    bool allInks() const { return inkPass_ || (alphaTarget_ < 0 && !img::hasComposite(doc_) && inkCount() > 1 && !inQuickMask()); }
    bool inkPass() const { return inkPass_; }
    // edit sur chaque encre sauf la première, déjà faite ; sans état de l'historique
    template <class F>
    void otherInks(F&& edit)
    {
        const int first = alphaTarget();
        inkPass_ = true;
        for (int k = 0; k < static_cast<int>(doc_.channels.size()); ++k) {
            if (k == first || !doc_.channels[static_cast<size_t>(k)].spot) continue;
            alphaTarget_ = k;
            edit();
        }
        alphaTarget_ = -1;
        inkPass_ = false;
        inkStep_.reset();
    }
    // La couche que désigne la cible, quand une commande n'en prend qu'une : aucune pour toutes les encres ensemble
    int alphaRow() const { return allInks() ? -1 : alphaTarget(); }
    int inkCount() const { return static_cast<int>(std::ranges::count_if(doc_.channels, &img::AlphaChannel::spot)); }
    // Un des filtres qui prennent toutes les encres s'exécute (MainWindow) ; tout autre réglage ou filtre demande une seule couche
    void setInkFilter(bool on) { inkFilter_ = on; }
    // Une action sur chaque encre ciblée, l'une après l'autre, en un seul état de l'historique ; vrai : l'une d'elles a changé.
    // Avec une seule cible, edit est appelé une fois
    template <class F>
    bool eachInk(F&& edit)
    {
        if (inkPass_ || !allInks()) return edit();
        inkStep_.reset();
        inkPass_ = true;
        bool changed = false;
        for (int k = 0; k < static_cast<int>(doc_.channels.size()); ++k) {
            if (!doc_.channels[static_cast<size_t>(k)].spot) continue;
            alphaTarget_ = k;
            changed = edit() || changed;
        }
        alphaTarget_ = -1;
        inkPass_ = false;
        if (const auto step = std::exchange(inkStep_, std::nullopt)) commit(step->first, step->second);
        return changed;
    }
    // La couche alpha ciblée avec les couches de couleur (Maj + clic), sur l'Arrière-plan d'un document RVB ou Lab ; -1 : aucune.
    // Le Pinceau, le Crayon et la Gomme peignent alors les deux en un état de l'historique (PhotoCraft #28560)
    int jointAlpha() const { return alphaTarget() < 0 && canJoinColors(jointAlpha_) ? jointAlpha_ : -1; }
    // Le temps de paint, la cible est cette couche seule
    template <class F>
    void onJointAlpha(F&& paint)
    {
        const int k = jointAlpha();
        if (k < 0) return;
        const int alpha = std::exchange(alphaTarget_, k);
        const uint8_t color = std::exchange(colorTarget_, uint8_t{0});
        paint();
        alphaTarget_ = alpha;
        colorTarget_ = color;
    }
    uint8_t colorTarget() const; // bits 1 R, 2 V, 4 B (Lab : L, a, b ; CMJN : 1 C, 2 M, 4 J, 8 N) ; toutes sans couche choisie
    // Image › Mode › Niveaux de gris ne garderait que cette couche (couleur, alpha ; -1 : non), la seule ciblée ; nul :
    // toute l'image est convertie (PhotoCraft #29064)
    std::optional<std::pair<int, int>> onlyChannelTarget() const;
    void extractChannel(img::Document doc, const QString& label); // comme replaceColors, mais Annuler rend la composite active
    void noteStep(const QString& label); // un état de l'historique, document inchangé : il ne devient pas « modifié »
    bool canAutoAdjust(img::AutoLevels kind) const;
    bool autoAdjustsSmart() const; // Ton, Contraste et Couleur automatiques en filtre dynamique
    bool allColorsTargeted() const { return alphaTarget() < 0 && colorTarget() + 1 == 1 << img::alphaBase(doc_); }
    // Mémoriser la sélection : nouvelle couche (into −1), ou combinée à la couche into
    bool saveSelection(int into, const QString& name, img::Mask::Op op);
    bool saveSelection(const img::AlphaChannel& options); // une nouvelle couche, avec ses options
    // Sources de sélection : couche alpha, composite, composante de couleur, transparence ou masque du calque actif
    enum class SelectionSource { Channel, Transparency, LayerMask, Color };
    bool loadSelection(SelectionSource source, int channel, bool invert, img::Mask::Op op);
    bool newChannel(const QString& name);         // couche noire (rien de sélectionné)
    bool newChannel(const img::AlphaChannel& options); // Nouvelle couche… : nom, La couleur indique, couleur, opacité
    // Glisser d'une couche alpha dans le panneau Couches (PhotoCraft channel.move) : la cible la suit
    bool moveChannel(int from, int to);
    bool selectionFromColorChannel(int c, img::Mask::Op op); // Ctrl + clic sur la composite ou une couleur
    // Dupliquer la couche… : c est numérotée comme dans selectChannel, ou kMaskChannel, le masque de fusion du calque actif.
    // Une couche de couleur, la composite d'une image en gris, le mode Masque et le masque deviennent des couches alpha
    static constexpr int kMaskChannel = -10;
    bool canDuplicateChannel(int c) const;
    bool duplicateChannel(int c, const QString& name);
    // La copie d'une couche de ce document en devient la cible, seule celle du masque temporaire la laisse (PhotoCraft #27478)
    bool isQuickMaskRow(int c) const { return quickRow() >= 0 && c == img::alphaBase(doc_) + quickRow(); }
    bool copiedChannel(img::AlphaChannel channel, bool ofQuickMask);
    // Un motif de la bibliothèque change de nom : sa copie dans le document aussi, sans étape d'historique (PhotoCraft #31586)
    void renamePattern(const img::Pattern& previous, const std::string& name);
    // La copie seule, inversée ou non, et sa réception ici, venue d'un document de même taille
    std::optional<img::AlphaChannel> channelCopy(int c, const QString& name, bool invert) const;
    bool receiveChannel(img::AlphaChannel channel);
    // Un document Multicouche garde sa dernière couche ; le mode Masque ne compte pas (PhotoCraft #28412)
    bool canDeleteChannel(int k) const;
    bool deleteChannel(int k);
    bool setChannelOptions(int k, const img::AlphaChannel& options, const QString& label); // nom, couleur, opacité
    QString nextChannelName() const;              // « Alpha 1 », « Alpha 2 »…
    static std::optional<qulonglong> alphaNumber(const QString& name); // le N de « Alpha N », sinon rien
    QString nextSpotName() const;                 // « Ton direct 1 »…
    // Nouvelle couche de ton direct : l'encre de options là où c'est sélectionné ; la cible ne change pas
    bool canNewSpot() const;
    bool canMergeSpot(int k) const;
    bool newSpotChannel(const img::AlphaChannel& options);
    bool mergeSpotChannel(int k); // aplatit l'image avec l'encre de la couche
    // Le masque est la seule cible, sauf sur un Dégradé dont on peut éditer la ligne directement.
    bool activeIsAdjustment() const
    {
        const img::Layer* l = doc_.activeLayer();
        return l && (l->adjustment || l->filterLayer || (l->fill && (l->shape || l->fill->kind != img::FillContent::Kind::Gradient)));
    }
    // Calques de réglage : création au-dessus du calque actif (masque d'après la sélection, qui est retirée, ou
    // blanc), un seul état d'historique ; réglage changé en direct (sans état) pendant sa boîte
    int newAdjustmentLayer(const img::Adjustment& adj, const QString& name, const QString& kindName,
                           img::BlendMode mode = img::BlendMode::Normal, int opacityPercent = 100, bool commitNow = true, bool byPath = false);
    void setLayerAdjustment(int i, const img::Adjustment& adj);
    void commitFilterLayer(img::Document edited, bool created, const QString& label);
    // Outil Pinceau de réglage (règles de PhotoCraft) : le calque de réglage qu'un trait crée au-dessus du calque actif,
    // son masque d'après la sélection (retirée) ou noir, masque ciblé ; sans état d'historique (le trait le garde)
    int newAdjustmentBrushLayer(const img::Adjustment& adj, const QString& name, const QString& kindName, bool commitNow = false);
    // « Choisir un objet » : l'objet sous le point (clic) ou dans le rectangle, trouvé sur l'image fusionnée, passe dans
    // le masque (255, ou 0 avec Soustraire) du calque de réglage actif (intoActive) ou d'un nouveau calque (masque noir,
    // sélection laissée) ; sans objet trouvé, un état « Pinceau de réglage » sans changement, comme Photoshop
    bool adjustmentBrushObject(std::optional<QPointF> point, QRect rect, const img::Adjustment& adj, const QString& name, bool intoActive,
                               bool subtract, const img::QuickRegion* preview = nullptr);
    // Incrustation du Pinceau de réglage (affichage seulement)
    void setMaskTint(bool on);
    // Outil Image : un nouveau cadre de forme outline, autour du calque content (-1 : vide) ; état « Nouveau cadre »
    // Outil Plan de travail : nouveau plan (état « Nouveau plan de travail »), nouveau rectangle d'un plan (son contenu
    // reste en place), et canevas agrandi pour contenir les plans après un déplacement (état label)
    int makeArtboard(const QRect& r, const QString& name, img::Artboard board = {});
    std::vector<int> selectedArtboards() const;
    void setArtboardBackground(const img::Artboard& board, int only = -1); // toute la sélection, ou le plan indiqué
    // Le placement et sa transformation manuelle forment un seul état. Échap abandonne
    // le calque provisoire sans perdre les états rétablissables du document.
    void queuePlaces(const QStringList& paths, std::optional<uint64_t> dropTarget = {}, uint64_t artboard = 0)
    {
        const bool onCanvas = dropTarget && *dropTarget == 0;
        for (const QString& path : paths) pendingPlaces_.append(PendingPlace{path, dropTarget.value_or(0), onCanvas, 0, {}, artboard});
    }
    void prependPlace(PendingPlace place) { pendingPlaces_.prepend(std::move(place)); }
    bool hasPendingPlaces() const { return !pendingPlaces_.isEmpty(); }
    PendingPlace takeNextPlace() { return pendingPlaces_.takeFirst(); }
    // artboard : le plan qui reçoit le calque, au-dessus du calque actif s'il y est déjà ; 0, la place d'un nouveau calque
    void stagePlacement(img::Layer layer, bool deselect, const QString& label, uint64_t artboard = 0);
    void finishPlacement(bool keep);
    void setPlacedFile(const QString& path, bool linked)
    {
        if (placement_) placement_->file = path, placement_->linked = linked;
    }
    std::pair<QString, bool> placedFile() const { return placement_ ? std::pair{placement_->file, placement_->linked} : std::pair{QString(), false}; }
    // Transformation manuelle d'une copie (Ctrl+Alt+T) : la copie des calques choisis ou, d'une sélection, de ses pixels
    // attend sa boîte ; finishPlacement() la garde ou la retire. whole : sans regarder la sélection
    enum class StagedCopy { None, Duplicate, Via };
    bool stageCopy(bool whole = false);
    StagedCopy stagedCopy() const { return placement_ ? placement_->copy : StagedCopy::None; }
    // Une modification de la pile qui peut agrandir le canevas (plans de travail, cadres) : edit rend faux si rien n'a
    // été fait ; sinon un état d'historique label
    // whole : chaque calque y reçoit sa propre valeur, sans copie sur les calques liés par propriété
    bool editLayers(const std::function<bool(img::Document&)>& edit, const QString& label, bool whole = false);
    // Edition › Alignement automatique des calques, sur les calques de pixels sélectionnés
    img::AutoAlignResult autoAlign(const img::AutoAlignOptions& options);
    // Edition › Fusion automatique des calques ; fill : puis une copie fusionnée des calques, dont les zones
    // transparentes sont remplies d'après le contenu (chaque étape est un état de l'historique)
    bool autoBlend(const img::AutoBlendOptions& options, bool fill, QString& error);
    void setSnapshot(const img::Document& doc) { history_.setSnapshot(doc); }
    void setArtboardSizes(std::optional<int> width, std::optional<int> height); // à tous les plans choisis, en une étape
    // preset : la taille prédéfinie choisie ; sans elle, le plan garde le nom de la sienne (PhotoCraft)
    void setArtboardRect(int i, const QRect& r, bool moveContents = false, const std::optional<std::string>& preset = std::nullopt);
    // Alt + glisser du nom d'un plan de travail (PhotoCraft #25457) : le plan actif, déjà déplacé de moved, reprend sa place
    // et sa copie prend la nouvelle ; fitArtboards en fait un seul état
    void copyMovedArtboard(QPoint moved);
    void fitArtboards(const QString& label);
    // Ajuste un cadre et son image (how), ou donne au cadre le rectangle r ; le refus, ou vide
    enum class FrameTarget { Frame, Content, Both };
    FrameTarget frameTarget(int frame) const;
    void selectFrame(int frame, FrameTarget target);
    QString fitFrame(int frame, img::FrameFit how, img::Resample method = img::Resample::Bicubic);
    void setFrameStroke(int frame, std::optional<img::ShapeStroke> stroke); // un état « Définir le contour du cadre »
    QString setFrameRect(int frame, std::array<double, 4> r);
    int makeFrame(const img::Path& outline, std::optional<img::ShapeStroke> stroke, const QString& name, int content);
    // Abandonne ce qui n'a pas été gardé dans l'historique (calque de remplissage annulé)
    void revert();
    // Sans commitNow, l'état « Nouveau calque … » est gardé par commit() après la boîte, ou abandonné par revert()
    int fillBehind(const std::array<float, 3>& color, const QString& name);
    int newFillLayer(const img::FillContent& fill, const QString& name, const QString& kindName, img::BlendMode mode = img::BlendMode::Normal,
                     int opacityPercent = 100, bool commitNow = true, bool byPath = false, bool reuse = false, bool edited = false);
    // content pose le contenu, l'écrêtage ou la couleur d'étiquette du calque créé ; byPath : le tracé de travail ou enregistré
    // choisi dans le panneau Tracés devient son masque vectoriel (PhotoCraft, takes_path_mask) ; reuse : le calque actif, s'il est
    // vide (emptyPixelLayer), reçoit le contenu, le nom, le mode et l'opacité au lieu d'un calque ajouté ;
    // edited : retouché aussitôt, il n'entre pas dans un groupe verrouillé (PhotoCraft #4329)
    int newContentLayer(const std::function<void(img::Layer&)>& content, const QString& name, const QString& kindName, img::BlendMode mode,
                        int opacityPercent, bool commitNow, bool byPath = false, bool reuse = false, bool edited = false);
    bool defaultLayerName(const std::string& name) const; // « Calque 3 », donné par Imagine et non choisi
    // Un remplissage juste sous le calque actif, sous la base d'un calque écrêté ; il devient actif, sans état d'historique
    int newFillBehind(const img::FillContent& fill, const QString& name);
    void setLayerFill(int i, const img::FillContent& fill);
    // Le remplissage tel que setLayerFill le pose : un dégradé en niveaux de gris y prend ses gris (PhotoCraft #32934)
    img::FillContent layerFill(int i, img::FillContent fill) const;
    // La ligne, les Propriétés et la barre contextuelle partagent le même arrêt, hors historique.
    struct GradientStop {
        bool midpoint = false;
        int index = -1;
        bool opacity = false;
        bool operator==(const GradientStop&) const = default;
    };
    GradientStop gradientSelection() const;
    void selectGradientStop(GradientStop stop);
    // Dégradé dynamique (outil Dégradé, mode Dégradé) : le calque Dégradé d'un tracé, sans état d'historique (commit ou
    // revert ensuite). Le calque de pixels vide actif le devient, à sa place et sous son nom (img::liveGradientConvertTarget) ;
    // sinon un nouveau calque « base N » va au-dessus du calque actif, ou du plus haut des calques choisis (#17516). Son
    // index ; le masque est la sélection (retirée), sinon blanc
    int liveGradientLayer(const img::FillContent& fill, const QString& base);
    // Calque › Pixellisation › Tous les calques, ou le seul calque actif
    bool rasterize(bool all);
    // Calque › Créer un masque d'écrêtage / Annuler le masque d'écrêtage (Ctrl+Alt+G) sur le calque actif
    bool toggleClipping();
    bool toggleClippingAt(int i); // la ligne sous le calque i, dans le panneau Calques
    std::vector<int> clipTargets() const;
    bool clippingReleases() const;
    // La cible des outils peut-elle devenir transparente ? Non pour un masque, l'arrière-plan ou des pixels
    // transparents verrouillés (« Derrière » et « Effacer » sont alors grisés, comme dans Photoshop).
    // L'outil Retirer remplit les pixels d'un calque dont le masque n'est que choisi : ni montré seul, ni celui d'un autre genre de
    // calque (PhotoCraft #32972)
    bool removeFillsPixels() const
    {
        if (!editingMask() || alphaTarget() >= 0 || editingFilterMask() || maskView() == 1) return false;
        const img::Layer& l = *doc_.activeLayer();
        return l.hasPixels() && !l.text && !l.shape && !l.smart && !l.video;
    }
    bool targetHasTransparency() const
    {
        if (doc_.layerCount() == 0) return false;
        const img::Layer& l = doc_.layer(doc_.active());
        return !l.group && !editingMask() && !l.transparencyLocked();
    }
    void setEditingMask(bool on);
    // Le masque vectoriel du calque actif est visé seul (sa vignette du panneau Calques), pas une forme, dont le tracé est le contenu
    bool editingVectorMask() const;
    void setEditingVectorMask(bool on);
    // Le masque vectoriel d'un calque de remplissage ou de réglage tout juste créé est visé, mais Propriétés montre encore son
    // contenu, jusqu'à ce que sa vignette soit choisie (PhotoCraft #3369)
    bool vectorMaskShown() const { return editingVectorMask() && vectorMaskTarget_ != contentsShown_; }
    // Affichage du masque de fusion du calque actif (Photoshop) : 0 l'image, 1 le masque seul en gris (Alt + clic sur
    // sa vignette ; il devient la cible), 2 en surimpression (touche « \ »). Revient à l'image en changeant de calque.
    int maskView() const { return doc_.activeLayer() && doc_.activeLayer()->mask ? doc_.maskView : 0; }
    void setMaskView(int view);
    // Options d'affichage du masque de fusion : couleur et opacité (%) de la surimpression (pas un état d'historique)
    void setMaskOverlay(img::Rgba8 color, int opacity);
    img::Plane* paintTarget(); // le masque ou les pixels du calque actif
    // Change dès que le document peut avoir changé : le même nombre, le même document
    uint64_t changes() const { return changes_; }
    // La cible, avec ses pixels d'avant l'aperçu en cours (copie : tuiles partagées)
    std::optional<img::Plane> paintTargetBeforePreview();
    img::ToolColor targetColor(const img::ToolColor& c) const
    {
        if (spotTarget()) return spotInk(c);
        return grayTarget() ? img::ToolColor(targetColor(static_cast<const img::Rgba8&>(c))) : docColor(c);
    }
    img::Rgba8 targetColor(img::Rgba8 straight) const
    {
        if (editingMask() || spotTarget()) return targetGray(straight);
        if (!grayTarget()) return docColor(straight);
        return doc_.color.format.sample == img::SampleType::U8 ? targetGray(straight) : straight; // plus fin, la couche la convertit elle-même
    }
    // Gris d'une couleur dans la cible ; une couche de ton direct garde de l'encre : le noir en met, le blanc l'enlève
    img::Rgba8 targetGray(img::Rgba8 straight) const
    {
        return spotTarget() ? static_cast<img::Rgba8>(spotInk(straight)) : img::maskGray(straight);
    }
    img::ToolColor spotInk(const img::ToolColor& c) const { return spotInk(doc_.color, c); }
    // Le ton de la couleur (img::spotTone), en encre, à la précision du document
    static img::ToolColor spotInk(const img::DocumentColor& color, const img::ToolColor& c);
    bool spotTarget() const { return alphaTarget() >= 0 && doc_.channels[static_cast<size_t>(alphaTarget())].spot; }
    // Couleur que pose le Crayon : sur le masque d'un calque, une couche alpha ou en mode Masque, le gris de pencilMaskGray, à
    // la précision du document ; ailleurs (masque de groupe ou filtrant, ton direct), targetColor
    // La couleur d'arrière-plan telle que la Gomme la peint, sur un masque (gray) ou sur des pixels qui gardent leur opacité
    img::ToolColor eraserColor(const img::ToolColor& c) const;
    img::ToolColor inkDensity(const img::ToolColor& c) const; // celle que le Pinceau, le Crayon et la Gomme posent dans toutes les encres
    img::ToolColor brushColor(const img::ToolColor& c) const; // celle du Pinceau : targetColor, sauf en mode Masque d'un document Multicouche
    bool pencilMaskTarget() const;
    img::ToolColor pencilColor(const img::ToolColor& c) const;
    // La même, sur pencilMaskTarget, sans plus rien lire de la session : un autre fil peut l'appeler
    std::function<img::ToolColor(const img::ToolColor&)> pencilMaskColors() const;
    // La seule couche de couleur ciblée d'un calque, sinon -1. Le Crayon y écrit un niveau de gris : en RVB la couleur de
    // pencilComponentColors, en CMJN et en Lab la valeur d'img::pencilComponentLevel (PhotoCraft #17566, #28557)
    int singleComponent() const;
    std::function<img::ToolColor(const img::ToolColor&)> pencilComponentColors() const;
    // Couleur telle que le document peut la montrer (gris, CMJN, Lab) : celle que pose un outil (règle de PhotoCraft)
    img::Rgba8 docColor(img::Rgba8 straight) const;
    img::ToolColor docColor(const img::ToolColor& c) const; // ses valeurs mêmes en 32 bits
    img::ToolColor keptColor(const img::ToolColor& c) const;
    // Couleur de la charge du Pinceau mélangeur, dans le même espace que les pixels peints.
    std::array<float, 4> mixerColor(const img::ToolColor& straight) const;
    std::array<float, 3> docColor(const std::array<float, 3>& c) const;
    img::TextContent docText(img::TextContent t, const img::TextContent* before = nullptr) const;
    // Ctrl + clic sur une vignette : la sélection devient la transparence du calque i, ou son masque de ce rang (-1 : le masque
    // choisi ; kAllMasks : le résultat de tous).
    static constexpr int kAllMasks = -2;
    void selectFromLayer(int i, bool fromMask, img::Mask::Op op = img::Mask::Op::Replace, int mask = -1);
    void selectFromVectorMask(int i, img::Mask::Op op = img::Mask::Op::Replace); // sa forme seule, même désactivé (PhotoCraft)

    // Sélection. combineSelection() applique une forme tracée par un outil, selon le mode de l'outil.
    // wide, dont le coin est en origin : la forme avec ce qui dépasse de l'image.
    void combineSelection(const img::Mask& shape, img::Mask::Op op, const QString& label, const img::Mask& wide = {}, QPoint origin = {});
    // Jusqu'où un contour garde ce qui dépasse : une fois l'image de chaque côté, entre 1 024 et 8 192 pixels
    QRect outlineRoom() const;
    // Les lettres de t, leur partie hors de l'image comprise (PhotoCraft #12074)
    void combineText(const img::TextContent& t, img::Mask::Op op, const QString& label);
    // Sélection › Modifier
    enum class Modify { Border, Smooth, Expand, Contract, Feather };
    void modifySelection(Modify kind, double value, bool atCanvasBounds);
    // Sélection › Etendre (contiguous) et Généraliser, avec la tolérance de la baguette magique
    void growSelection(int tolerance, bool allLayers, bool contiguous);
    // Baguette magique : région de couleur proche du point cliqué (calque actif ou tous les calques),
    // combinée à la sélection. false : clic hors du document ou rien à sélectionner.
    bool magicWand(QPoint at, int sampleSize, int tolerance, bool contiguous, bool antialias, bool allLayers, img::Mask::Op op);
    void selectAll();
    void deselect();
    void reselect();
    void invertSelection();
    bool canReselect() const { return !doc_.hasSelection() && !lastSelection_.empty(); }

    // Presse-papiers. copyImage() donne les pixels sélectionnés du calque actif (ou de l'image fusionnée),
    // recadrés sur la sélection, et leur position dans le document ; image vide s'il n'y a rien à copier.
    QImage copyImage(bool merged, QPoint* topLeft) const;
    // Des couches de couleur ciblées seules : Copier ne prend qu'elles, Coller n'écrit qu'en elles (PhotoCraft #2307, #2698)
    bool colorsTargeted() const { return !grayTarget() && !allColorsTargeted(); }
    img::PixelClip copyChannels(QImage* image, QPoint* topLeft) const; // vide : rien à copier
    // « Effacer » et « Couper ». Sur un masque, la sélection prend la couleur d'arrière-plan, comme dans Photoshop.
    bool clearSelected(const QString& label, const img::ToolColor& background = {255, 255, 255, 255}, bool cut = false);
    // Vue en coordonnées du document et origine éventuelle de la copie dans Imagine.
    struct PastePlacement {
        QRectF view;
        std::optional<QPoint> origin;
        bool sameDocument = false;
        bool inPlace = false;
        QSize canvas = {}; // taille du document copié, à la même résolution ; vide : inconnue
        std::optional<std::pair<uint64_t, QPoint>> board{}; // le plan de travail des calques copiés, et son origine
    };
    // Copier sans sélection prend les calques sélectionnés entiers (PhotoCraft #29629) : un document qui ne contient qu'eux, et
    // leur image pour les autres logiciels ; rien quand elle est vide
    bool canCopyLayers() const;
    bool canCopyWholeTarget() const; // sans sélection : le masque ou les couches ciblés, en entier (PhotoCraft #2928)
    img::Mask copyArea() const; // la sélection, ou toute la zone de travail pour cette cible
    std::shared_ptr<const img::Document> copyLayers(QImage* image, QPoint* topLeft, img::PixelClip* exact) const;
    std::optional<std::pair<uint64_t, QPoint>> copiedBoard() const;
    // Calque de réglage ou de remplissage : le collage fait un calque au-dessus au lieu d'écrire dans son masque, sauf si ce masque
    // est montré seul ou choisi dans le panneau Couches (PhotoCraft #9863)
    bool pastesAboveAdjustment() const
    {
        return alphaTarget() < 0 && !editingFilterMask() && activeIsAdjustment() && maskView() != 1 && !(maskChosen() && channelMask_ == doc_.activeLayer()->uid);
    }
    void maskChosenInChannels() { channelMask_ = maskChosen() ? doc_.activeLayer()->uid : 0; } // jusqu'au prochain choix de cible
    // Le masque de fusion est ciblé, sans être montré : copier et coller des calques entiers passent à côté (PhotoCraft #22344)
    bool layersPassMask() const { return alphaTarget() < 0 && editingMask() && !editingFilterMask() && maskView() == 0; }
    // whole : les calques copiés entiers dans Imagine
    bool canPasteLayers(bool whole = false) const; // vers une couche, un masque ou un mode sans calques, ce sont les pixels qui se collent
    // Un seul calque de pixels ou de texte copié entier : Coller dedans et dehors le refusent (PhotoCraft #29692)
    static bool copiedAsLayer(const img::Document& copied);
    bool pasteLayers(const img::Document& copied, const PastePlacement& placement, QSize size, QString* error);
    // Colle l'image sur un nouveau calque, puis retire la sélection. Dans le masque ou la couche alpha ciblés, s'il y en a un.
    // into : Coller dedans (1) ou dehors (−1) : le nouveau calque reçoit un masque de fusion, non lié, qui fait
    // apparaître (ou masque) la sélection ; 0 : Coller
    // exact : les valeurs copiées dans un document d'un autre format que le RVB 8 bits (copyExact, vide sinon)
    // Coller dedans et dehors : une sélection, et un calque actif affiché sauf vers une couche ou un masque (PhotoCraft #29687)
    bool canPasteInto() const;
    void pasteImage(const QImage& image, const PastePlacement& placement, int into = 0, const img::PixelClip* exact = nullptr);
    void pasteImage(const QImage& image, QPoint topLeft) { pasteImage(image, PastePlacement{{}, topLeft, false, true}); }
    img::PixelClip copyExact(bool merged, const QRect& copied) const;

    // Remplissages du calque actif, limités à la sélection. false : rien n'a changé.
    // pattern : remplit avec ce motif au lieu de la couleur
    bool fill(const img::ToolColor& color, const img::FillOptions& options, const QString& label, const img::Pattern* pattern = nullptr);
    // Remplir › Motif › Script. Le tracé sélectionné sert aux scripts qui en suivent un ; why : la raison d'un refus
    // La zone d'un remplissage sans sélection : le plan de travail qui contient tout le calque, sinon la zone de travail et les pixels du calque
    // hors d'elle, tant que la mémoire le permet ; canvasOnly : ces pixels sont trop loin, et ne seront pas remplis.
    // aside : les octets que le remplissage tient en plus pour chaque pixel
    img::Rect unselectedFillArea(bool* canvasOnly = nullptr, int aside = 0) const;
    void tellCanvasOnly(); // la barre d'état le dit
    bool fillScripted(const img::Pattern& pattern, img::ScriptedPattern script, const img::FillOptions& options, const QString& label, QString* why = nullptr);
    bool hasSelectedPath() const;

    // Panneau Tracés et outils Plume. Le tracé choisi n'entre pas dans l'historique ; les modifications, si.
    const std::vector<img::NamedPath>& paths() const { return doc_.paths; }
    int activePath() const { return doc_.activePath; }
    // Le tracé de travail est choisi, sans sélection et sans masque ni couche visé : Rotation et Symétrie le prennent (PhotoCraft #29734)
    bool turnsWorkPath() const;
    void nameTransform(const QString& label) { if (floating_) floating_->label = label; } // l'étape de la transformation en cours d'un tracé
    // Celui qui est choisi dans le panneau Tracés : comme activePath(), sauf que la forme d'un calque de forme devenu actif se
    // montre et se modifie sans y être choisie, −1 alors (PhotoCraft selected_path)
    int chosenPath() const;
    // Tracé du calque actif (masque vectoriel, forme d'un calque de forme), comme dernière ligne du panneau Tracés
    static constexpr int kLayerPath = -2;
    bool hasLayerPath() const;
    // Le tracé d'un texte actif, sur un tracé ou dans une forme et sans masque vectoriel : pathAt(kLayerPath) le donne dans l'image, et
    // pathEdited le remet dans le texte. Les outils de point le visent quand aucun tracé n'est choisi (PhotoCraft #9114, #12313)
    bool hasTypePath() const;
    bool replaceTypePath(img::Path path, const QString& label); // une étape, sans l'enregistrer dans une action
    bool editsTypePath() const { return doc_.activePath == -1 && hasTypePath() && aimsTypePath && aimsTypePath(); }
    std::function<bool()> aimsTypePath; // l'outil actif en modifie les points (posé par la vue)
    QString layerPathName() const; // « Rectangle 1 Tracé de forme », « Calque 1 Masque vectoriel »
    void syncLayerPath();          // tracé des outils d'après le calque actif (sa forme si c'est un calque de forme)
    // La forme du calque actif, pour les outils, sans la choisir dans le panneau Tracés si elle ne l'est pas déjà
    void aimLayerPath();
    // La même chose, sauf qu'un tracé enregistré ou de travail choisi le reste : les outils le visent d'abord (PhotoCraft target_path)
    void showShapePath();
    // Outils de forme. Mode Forme : un nouveau calque de forme « baseName n » rempli de color, ou la forme ajoutée
    // au calque de forme actif avec son opération ; mode Pixels : la forme remplie sur le calque actif.
    // commitNow faux : pas d'état d'historique (la Plume en mode Forme l'inscrit au lâcher)
    // live : la forme dynamique qui a donné shape (outils Rectangle et Ellipse)
    int newShapeLayer(const img::Path& shape, const img::ToolColor& color, const QString& baseName, std::optional<img::ShapeStroke> stroke = std::nullopt,
                      const QString& label = {}, bool commitNow = true, std::optional<img::LiveShape> live = std::nullopt, bool alignEdges = false, const img::ShapeFill& fill = {});
    // « Créer : Forme » des plumes (règle de PhotoCraft) : un calque de forme « Forme n » d'après le tracé de travail ou
    // un tracé enregistré ; le tracé de travail devient la forme (il quitte le panneau Tracés). -1 : pas de tracé
    int shapeFromPath(int index, const img::ToolColor& color, std::optional<img::ShapeStroke> stroke, bool alignEdges = false, const img::ShapeFill& fill = {});
    void setShapeAlignEdges(int i, bool on);
    // Contour d'un calque de forme (barre d'options), un état « Modifier le calque de forme »
    void setShapeStroke(int i, std::optional<img::ShapeStroke> stroke);
    // Coller les attributs de forme : le remplissage (nul : aucun) et le contour, sur tous ces calques en une étape
    void pasteShapeAttributes(const std::vector<int>& layers, const std::shared_ptr<const img::FillContent>& fill, const std::optional<img::ShapeStroke>& stroke);
    // L et H de la barre d'options : le tracé du calque de forme mis à cette taille, depuis son coin haut gauche
    void resizeShape(int i, double width, double height);
    // Forme dynamique d'un calque de forme (panneau Propriétés, barre des tâches) : le tracé refait d'après s, un état
    // « Modifier la forme » (« Edit Shape » de PhotoCraft). Faux si le calque n'a pas de forme dynamique valide
    bool editLiveShape(int i, const img::LiveShape& s);
    // L et H d'un trait dynamique (barre d'options de l'outil Trait, Transformer du panneau Propriétés) : sa longueur
    // et son épaisseur dans son propre repère (PhotoCraft #13250, #13265), un état « Mettre à l'échelle les tracés »
    bool resizeLine(int i, double length, double thickness);
    // Refus à montrer quand la taille passerait sous le minimum d'une pointe (PhotoCraft #23414) ; vide sinon
    QString lineSizeRefusal(int layer, double length, double thickness) const;
    // Cadre et pastilles de rayon sur l'image : un état pour toutes les formes. Faux si un calque est verrouillé
    bool scaleShapes(const std::vector<int>& layers, const img::Affine& m, size_t first = 0);
    // Outil Trait : une extrémité tirée le long du trait, ou un côté en travers. turned : il est passé de l'autre côté de lui-même
    bool dragLine(int layer, const img::LiveShape& line, bool turned = false);
    bool editShapeCorners(const std::vector<std::pair<int, img::LiveShape>>& edits);
    bool canFlipLine() const;
    void flipLine(img::Turn turn);
    // Calques de texte. newTextLayer ajoute le calque au-dessus du calque actif sans valider : la saisie se fait
    // par setLayerText (pixels redessinés, nom qui suit le texte tant qu'il n'a pas été changé, « Calque N » pour un texte vide), puis commitText
    // ou cancelText (retour à l'état validé)
    int newTextLayer(const img::TextContent& t, bool provisionalName = false, bool aboveSelected = false);
    // Couleurs indexées et Bitmap n'ont pas de calque de texte : un texte de point horizontal y devient, à la validation, une
    // sélection à la forme de ses lettres, peintes à bords nets dans l'image (PhotoCraft #12041, #17918)
    bool textBecomesPixels(const img::TextContent& t) const;
    void paintGlyphs(img::TextContent t, const QString& label);
    // Image › Analyse › Définir l'échelle de mesure (un état d'historique)
    void setPixelAspect(double ratio, const QString& name, const QString& label);
    void setMeasurementScale(const img::MeasurementScale& scale, const QString& label);
    // Image › Analyse › Placer le marqueur d'échelle : en haut de la pile, un groupe « Marqueur d'échelle de mesure »
    // avec la barre (« Graphisme du marqueur ») et, si label, le calque de texte ; un seul état d'historique
    // replace : les marqueurs déjà posés sont retirés dans le même état
    int placeScaleMarker(const img::Rect& bar, img::Rgba8 color, const std::optional<img::TextContent>& label, bool replace = false);
    std::vector<int> scaleMarkers() const; // les groupes des marqueurs d'échelle posés
    // Image › Variables : les définitions et les ensembles de données, gardés dans l'état courant de l'historique (sans
    // nouvel état, comme dans PhotoCraft)
    void setVariables(const img::Variables& v, bool even = false); // un état « Modifier les variables » ; `even` : même sans changement
    // Image › Appliquer l'ensemble de données : un état « Appliquer l'ensemble de données ». Un texte de calque verrouillé
    // ou une image de remplacement introuvable n'appliquent rien, mais l'essai reste un état (PhotoCraft) ; error :
    // l'alerte. Faux si rien n'est appliqué.
    bool applyDataSet(int index, const img::ImageLoader& load, QString& error);
    // Aperçu de la boîte Appliquer l'ensemble de données : le document tel que l'ensemble le laisserait, sans état
    // d'historique ; endDataSetPreview le remet comme avant
    bool previewDataSet(int index, const img::ImageLoader& load, QString& error);
    void endDataSetPreview();
    // Fichier › Importer › Ensembles de données variables : un état « Importer les ensembles de données » (ajouter
    // aucun ensemble ne change rien)
    bool importDataSets(std::vector<img::DataSet> sets, bool replace);
    void setLayerText(int i, const img::TextContent& t);
    // Première validation : le nom provisoire « Calque N » laisse la place à celui du texte
    void nameText(int i, const QString& provisional);
    void nameEmptiedText(int i);
    void commitText(const QString& label);
    void cancelText();
    // Redessine les calques de texte d'après leur texte (après un changement de géométrie)
    void renderTextLayers(bool all = false); // sauf ceux dont la police manque ; all : eux aussi
    static bool keepsTextPixels(const img::Layer& l);
    static void redrawText(img::Layer& l, const img::Affine& m); // après cette transformation de ses pixels et de son texte
    static void redrawText(img::Layer& l, const img::Affine& m, bool keeps); // hors du fil de l'interface : keeps y a été lu (keepsTextPixels)
    bool addToShapeLayer(const img::Path& shape, img::PathOp op, const QString& label);
    // Calque › Combiner les formes (règle de PhotoCraft) : avec plusieurs calques de forme sélectionnés, ils sont
    // fusionnés dans le plus haut (ses composants prennent op ; sans op, Fusionner les composants de forme) ;
    // avec un seul, ses composants sauf le premier prennent op (sans op : leurs opérations sont fondues).
    // Faux : rien n'a changé ; open dit alors si un sous-tracé ouvert empêche la fusion.
    bool combineShapes(std::optional<img::PathOp> op, const QString& label, bool* open = nullptr);
    bool canCombineShapes(bool merge = false) const;
private:
    // Le calque et ses effets, en pixels du document. whole : avec ses masques, son opacité et ce que Fusionner si lit de lui-même
    img::TileBuffer bakeStyled(const img::Layer& l, bool whole = false) const;
public:
    // Filtre › Rendu › Flamme, Cadre photo, Arbre (règle de PhotoCraft) : les primitives posées sur le calque de
    // pixels actif, dans la sélection, ou sur un nouveau calque nommé layerName si le calque actif n'a pas de
    // pixels (groupe, réglage, remplissage, forme, texte) ou si newLayer ; faux si rien n'est dessiné ou si les
    // pixels sont verrouillés
    bool renderArt(const std::vector<img::art::Prim>& prims, bool newLayer, const QString& layerName, const QString& label);
    // Aperçu dans l'image pendant la boîte, sans état d'historique : chaque appel repart du document d'avant ; une liste vide le
    // montre seul, endArtPreview le rend
    void previewArt(const std::vector<img::art::Prim>& prims, const QString& layerName);
    void endArtPreview();
    img::Document documentBeforeArt() const { return artBefore_ ? *artBefore_ : doc_; }
    bool fillShapePixels(const img::Path& shape, const img::ToolColor& color, const img::FillOptions& options, bool antialias, const QString& label);
    // Couleur de fond d'un calque de forme (barre d'options, double-clic sur la vignette)
    void setShapeColor(int i, const img::ToolColor& color);
    void setShapeFill(int layer, std::optional<img::FillContent> fill); // rien : aucune couleur
    // La même couleur (celle d'un outil) à ces textes entiers et au fond de ces formes, en une seule étape, ou dans la dernière si
    // join ; un texte à Tout verrouiller refuse l'ensemble, une forme verrouillée reste (PhotoCraft #5568, #9238)
    enum class Recolor { None, Done, Locked };
    Recolor recolorLayers(const std::vector<int>& texts, const std::vector<int>& shapes, const img::ToolColor& color, bool join = false);
    // Calque › Masque vectoriel : 0 Tout faire apparaître, 1 Tout masquer, 2 Tracé sélectionné
    bool addVectorMask(int kind);
    void deleteVectorMask();
    void setVectorMaskEnabled(bool on, int layer = -1);
    void setVectorMaskLinked(bool on, int layer = -1);
    // Calque › Pixellisation › Forme, Fond, Masque vectoriel
    enum class RasterizePart { Shape, Fill, VectorMask, Text, SmartObject };
    bool rasterizePart(RasterizePart part, bool commitNow = true, const QString& name = {}); // name : celui de l'étape
    // Les commandes du sous-menu Pixellisation, sur tous les calques choisis qu'elles concernent, en une étape (PhotoCraft #2244)
    enum class RasterizeKind { Layer, Type, Shape, FillContent };
    static bool rasterizes(const img::Layer& l, RasterizeKind kind);
    bool rasterizeSelected(RasterizeKind kind);
    bool rasterizeSmartObjects(const std::vector<int>& layers); // en une étape
    void setActivePath(int index);
    // Le tracé de travail non choisi se montre et se modifie quand même par les outils de tracé (PhotoCraft work_path_shown),
    // sauf caché par forgetPath() : jusqu'à ce qu'il soit choisi ou modifié. −1 si aucun, caché ou déjà choisi.
    int shownWorkPath(bool evenHidden = false) const;
    // Le tracé que visent les commandes : celui choisi, sinon le tracé de travail montré, sinon celui du calque actif
    // (PhotoCraft active_path_name)
    int targetPath() const;
    // Celui que visent la Sélection de tracé, Suppr et Ctrl+T : la forme du calque actif passe devant le tracé de travail non
    // choisi (PhotoCraft target_path)
    int toolPath() const;
    // Le tracé de travail ou enregistré choisi dans le panneau Tracés, que la Transformation manuelle prend avec tout outil ; −1
    // avec une sélection, un masque ou une couche visés (PhotoCraft panel_path, #29673)
    int panelPath() const;
    // Le tracé que les outils modifient : celui choisi, ou le tracé de travail quand editPath() le leur a donné. Modifier le
    // tracé de travail ne le choisit pas (PhotoCraft : direct_selection.target, à part de selected_path)
    int editedPath() const;
    // draws : la Plume le dessine ; il n'est choisi qu'à la fin du dessin
    void editPath(int index, bool draws = false);
    // Entrée, ou une sélection faite du tracé : plus aucun tracé choisi, et le tracé de travail reste dans le panneau sans
    // être montré. Le tracé du calque, lui, reste choisi.
    void forgetPath();
    // Fusionner les composants du masque vectoriel visé, sans changer le tracé choisi ni ce que le masque montre
    // (faux : refusé, un sous-tracé est ouvert)
    bool mergeVectorMask(const QString& label);
    // Tracé où la Plume dessine : le tracé choisi, sinon un nouveau tracé de travail (qui remplace l'ancien). shape : en mode
    // Forme, celui du calque de forme actif, même non choisi
    int drawingPath(bool shape = false);
    img::Path* pathAt(int index);
    // Après une modification d'un tracé : un état d'historique (commitNow faux : pendant un glissement)
    void pathEdited(const QString& label, bool commitNow = true, bool recorded = true);
    int newPath(const QString& name);            // « Nouveau tracé »
    void savePath(int index, const QString& name); // le tracé de travail devient un tracé enregistré
    void renamePath(int index, const QString& name);
    int duplicatePath(int index, const QString& name = {}); // en une étape ; sans nom, pathCopyName
    QString pathCopyName(const QString& name) const;       // « … copie », puis « … copie 2 » si ce nom est pris (PhotoCraft #31588)
    void deletePath(int index, const QString& label = {}); // label : le nom de l'état (par défaut selon le tracé)
    void addSavedPath(img::Path path, const QString& name, const QString& label); // après les tracés enregistrés, et choisi
    QString nextPastedPathName() const; // « Tracé collé n »
    QString nextPathName() const; // « Tracé n »
    // Symétrie de peinture (règles de PhotoCraft, symmetry_cmds.rs) : gardée dans les tracés du document, elle suit donc
    // l'historique et l'enregistrement. Celle qui est en vigueur, lue dans son tracé tel qu'il est maintenant :
    std::optional<img::Symmetry> symmetry() const;
    bool isSymmetryPath(int index) const; // la ligne index du panneau Tracés (kLayerPath : le calque actif) est-elle cette symétrie ?
    // Menu papillon : un nouveau tracé « Symétrie verticale 1 »… dans le panneau, en vigueur (« Nouveau tracé de symétrie »)
    bool newSymmetryPath(const img::Symmetry& symmetry);
    // « Créer un tracé de symétrie » : le tracé index devient la symétrie. Faux, avec la raison, s'il ne donne aucun axe.
    bool makeSymmetryPath(int index, QString* why = nullptr);
    bool disableSymmetry(); // « Désactiver la symétrie » : les tracés restent
    bool canRestoreSymmetry() const; // « Dernière symétrie utilisée » : aucune en vigueur, et le tracé de la dernière existe
    bool restoreSymmetry();
    // « Masquer la symétrie » (PhotoCraft #17380) : l'axe quitte le canevas, les traits restent reflétés. Un réglage de la vue,
    // sans état d'historique ; « Dernière symétrie utilisée » montre l'axe à nouveau.
    bool symmetryHidden() const { return symmetryHidden_; }
    bool newSymmetryCurve(img::SymmetryCurve curve); // Ondulation, Cercle, Spirale, Lignes parallèles
    void setSymmetryHidden(bool hidden);
    // « Tracé de détourage… » : le tracé enregistré index devient le tracé de détourage, avec sa flèche (0 à 100 pixels
    // de périphérique) ; index < 0 : plus de tracé de détourage. Un état d'historique (PhotoCraft : « Tracé de
    // détourage », « Effacer le tracé de détourage ») ; faux si rien ne change ou si le tracé n'est pas enregistré.
    bool setClippingPath(int index, double flatness);
    int clippingPath() const; // le rang du tracé de détourage, ou -1
    // Sélection d'après le tracé (« Définir une sélection »)
    bool selectionFromPath(int index, double feather, bool antialias, img::Mask::Op op, const std::vector<int>& subs = {}, const QString& label = {}); // subs : ces composants seuls
    // « Remplir le tracé » : la zone du tracé, comme Edition › Remplir (feather : rayon de contour progressif)
    img::Mask pathArea(int index, double feather, bool antialias, const std::vector<int>& subs); // vide : rien à remplir
    // Avec l'état source du panneau Historique ; rend la raison d'un refus
    QString fillPathHistory(int index, const img::FillOptions& options, double feather, bool antialias, const std::vector<int>& subs = {});
    bool fillPath(int index, const img::ToolColor& color, const img::FillOptions& options, double feather, bool antialias, const img::Pattern* pattern = nullptr,
                  const std::vector<int>& subs = {}); // subs : seuls ces composants (vide : tout le tracé)
    img::Path pathForPainting(int index, const std::vector<int>& subs);
    // Ajoute des composants au tracé choisi, sinon au tracé de travail ; le premier ajouté, ou −1 si le calque les refuse
    int pasteComponents(const std::vector<img::Subpath>& subs);
    // Tracé de travail d'après la sélection (tolérance en pixels)
    bool workPathFromSelection(double tolerance);
    bool workPathFromPath(img::Path p, const QString& label, bool dropSelection = false); // remplace le tracé de travail
    // Menu Texte, sur le calque de texte actif : un nouveau texte (lissage, orientation, conversion), ou
    // « Convertir en forme » (le calque devient un calque de forme de la couleur du texte)
    bool changeActiveText(const std::function<img::TextContent(const img::TextContent&)>& f, const QString& label);
    std::vector<int> selectedTextLayers() const; // les calques de texte choisis, du bas vers le haut
    // Les mêmes changements sur plusieurs calques de texte, en une étape (PhotoCraft #27881). changeTexts ne fait rien si
    // l'un d'eux est entièrement verrouillé
    bool changeTexts(const std::vector<int>& layers, const std::function<img::TextContent(const img::TextContent&)>& f, const QString& label);
    bool convertTextsToShapes(const std::vector<int>& layers);
    bool rasterizeTexts(const std::vector<int>& layers);
    // Styles de caractères et de paragraphes : f change les styles du document et le texte des calques ; les
    // calques de texte touchés sont redessinés, puis un état d'historique
    void addTextStyles(const img::TextStyles& styles); // les styles de caractères que le document n'a pas, sans état d'historique
    bool editTextStyles(const std::function<bool(img::Document&)>& f, const QString& label);
    // Aperçu de la boîte d'un style : le document d'origine, avec ce changement s'il y en a un, sans étape
    void previewTextStyles(const img::Document& original, const std::function<bool(img::Document&)>& f);
    // f ne change que la liste des styles, sans changer l'aspect d'un texte (ajout, copie, nom, suppression, options d'un
    // style inutilisé) : ni étape d'historique, ni nouveau dessin (PhotoCraft #27593)
    bool editTextStyleList(const std::function<bool(img::Document&)>& f);
    // Charger les styles de texte par défaut : ajoute au document les styles dont il n'a pas le nom, sans étape d'historique
    // ni changement de calque, même pendant une saisie ; rend ceux qui ont été ajoutés
    img::TextStyles loadTextStyles(const img::TextStyles& saved);
    // Image › Réglages sur le calque actif ou son masque, dosés par la sélection
    bool canAdjust(bool layerCopy = false) const;
    // Les réglages que Photoshop grise sur un calque de pixels masqué, et sur un masque de calque sauf « onMask »
    bool canSeparateFrequencies() const; // Filtre › Divers : le calque de pixels actif, ses pixels et toutes ses couches ciblés
    bool canAdjustHidden(bool onMask) const;
    bool adjust(const img::Adjustment& adj, const QString& label);
    // Image › Ton, Contraste, Couleur automatiques : Niveaux calculés sur la cible (dans la sélection)
    bool autoAdjust(img::AutoLevels kind);
    // Edition › Contour : bande le long de la sélection (sans sélection : du bord opaque du calque)
    bool canStroke() const;
    bool nothingToStroke() const; // ni sélection ni pixel à entourer
    // Calque › Cache : Retirer le cache noir / blanc (white), Supprimer la frange (width pixels)
    bool canMatte() const;
    bool canDecontaminate() const;
    bool canRemoveMatte() const; // le cache noir ou blanc
    bool removeMatte(bool white);
    bool defringe(int width);
    // Image › Recouvrement… (PhotoCraft) : document CMJN, pixels du calque actif ; width en pixels
    bool canTrap() const;
    bool trap(int width);
    bool stroke(int width, int location, const img::ToolColor& color, const img::FillOptions& options);
    // Edition › Atténuer : filtre, réglage, peinture ou remplissage des pixels, du masque ou d'une couche.
    // Rend le libellé de l'opération. fadePreview() montre le résultat, endFade() le valide
    // (« Atténuer … ») ou rend les pixels de l'état courant.
    std::optional<QString> fadeable() const;
    // Edition › Purger › Annuler et Historiques ; panel : panneau Historique › Effacer l'historique (un état source
    // devient l'état qui reste, au lieu de revenir à la source par défaut)
    bool purgeUndo();
    bool purgeHistory(bool panel = false);
    bool deleteHistoryFrom(int index); // panneau Historique › Supprimer
    // Historique enregistré avec le document (core/storedhistory.h), au choix pour chaque document ; .imagine seulement. Un
    // historique relu garde ce choix
    bool historyStored() const { return history_.isStored(); }
    void setHistoryStored(bool on);
    // À l'ouverture de path, dont read est le document tel que decodeDocument l'a rendu : relit son historique, s'il en a un, dans un
    // autre fil. Il prend sa place dès qu'il est prêt, ou au premier geste, qui l'attend (finishLate). Trop grand pour la mémoire, il
    // met ses états éloignés sur le disque de travail (scratch, s'il y en a un)
    void loadHistory(const QString& path, img::Document read, std::shared_ptr<img::SharedScratch> scratch = nullptr);
    inline static uint64_t historyRoom = 0; // pour les essais : la mémoire permise à un historique relu, à la place de celle mesurée
    bool loadingHistory() const { return historyLoad_ != nullptr; }
    // Un geste attend l'historique : la fenêtre montre une boîte tant que ended() est faux, dont Annuler pose stop. Vide : sans boîte
    std::function<void(const std::function<bool()>& ended, std::atomic<bool>& stop)> waitHistory;
    void purgeStoredHistory(); // ne laisse que l'état courant ; définitif
    bool switchBranch(int i);
    bool renameBranch(uint64_t id, const QString& name); // vide : « Branche N »
    bool deleteBranch(int i);
    static QString branchTitle(uint64_t id, const std::string& name);
    static int historyFileLimit(); // Options d'historique, en Mo
    static void setHistoryFileLimit(int mb);
    static constexpr int kMaxHistoryFile = 100000;
    // Panneau Historique : instantanés (history_cmds.rs de PhotoCraft) et source de la Forme d'historique
    // (history_source_cmds.rs). Ni l'un ni l'autre n'est un état d'historique, sauf le clic sur un instantané : le document
    // y revient en un nouvel état nommé d'après lui.
    QString nextSnapshotName() const; // « Instantané N »
    int newSnapshot(const QString& name, img::History::SnapshotFrom from = img::History::SnapshotFrom::Document); // son rang, -1 si refusé
    bool selectSnapshot(int i);
    bool renameSnapshot(int i, const QString& name);
    bool deleteSnapshot(int i);
    bool setHistorySource(int stateIndex);
    bool setHistorySourceSnapshot(int i);
    // Edition › Remplir, contenu « Historique » (règles de PhotoCraft) : la cible (calque, masque ou couche alpha) prend
    // dans la sélection ce qu'elle était dans la source de la Forme d'historique. Un calque que la source n'a pas y est
    // transparent (l'arrière-plan : blanc, #17465). Rend la raison d'un refus, vide si c'est fait.
    QString fillHistory(const img::FillOptions& options, const QString& label, const img::Mask* area = nullptr); // area : au lieu de la sélection
    std::shared_ptr<const img::ColorTable> indexedTable() const;
    // Couleurs indexées : seul un motif tiré d'une image de ce mode remplit (PhotoCraft #17476)
    bool patternFillsHere(const img::Pattern& pattern) const;
    QString patternRefusal() const;
    bool fillHistoryUsable() const; // une source de la taille, du mode et de la profondeur du document (#17464)
    // Options d'historique (menu du panneau Historique), gardées dans les réglages
    enum class HistoryOption { FirstSnapshot, SnapshotOnSave, NonLinear, NewSnapshotDialog, VisibilityUndoable };
    static bool historyOption(HistoryOption o);
    static void setHistoryOption(HistoryOption o, bool on);
    void fadePreview(int opacityPercent, img::BlendMode mode);
    void endFade(bool keep);
    // Un filtre garde l'alpha de la cible : masque de fusion, pixels transparents verrouillés, arrière-plan
    bool filterKeepsAlpha() const;
    // Couches données à un filtre Filter Factory : 1 (masque, couche alpha), 3 (arrière-plan, sans transparence) ou 4
    int filterPlanes() const;
    bool equalize(bool wholeLayer);
    // Aperçu d'un réglage pendant sa boîte de dialogue : chaque appel repart des pixels d'avant ; endPreview
    // garde le résultat (un état d'historique) ou rend les pixels d'avant
    void previewAdjustment(const img::Adjustment& adj);
    // Un calcul sur le calque cible (pixels, zone du document, sélection → zone modifiée), pour les filtres de
    // voisinage comme Tons foncés/Tons clairs
    using Filter = img::PlaneFilter;
    // Filtre appliqué tout de suite à la cible (calque ou masque), un état d'historique
    bool applyFilterNow(const Filter& filter, const QString& label, bool layerCopy = false,
                        const std::optional<img::Displacement>& displacement = {});
    // Le filtre d'une commande, sur le calque, le masque ou la couche d'un grand document, finira dans un autre fil (changeWhole)
    bool changesTargetLate() const;
    void previewFilter(const Filter& filter);
    // L'aperçu calculé dans un autre fil (LivePreview) : la cible sans l'aperçu, ou rien s'il doit passer par previewFilter ;
    // puis chaque résultat, avec la zone qu'il change
    std::optional<img::Plane> beginLivePreview();
    void showLivePreview(const img::TileBuffer& pixels, const img::Rect& changed);
    // Multicouche : les encres seules, dans l'ordre des couches, à montrer toutes ensemble.
    std::vector<img::Plane> beginInkPreview();
    void showInkPreview(std::vector<img::Plane> inks, const img::Rect& changed);
    // Un filtre qui se calcule aussi sur une partie de l'image, ou sur l'image réduite de scale (voir LiveFilter)
    struct PartialFilter {
        std::function<Filter(double scale)> make;
        double smallest = 0;
        int overlap = -1;
    };
    // La même chose pour un filtre dynamique en cours de réglage ; rien si son objet ne peut être calculé que par l'interface
    struct SmartLive {
        std::function<img::Plane()> input; // ce que le filtre reçoit ; pour le fil de calcul, comme les fonctions de smartLiveRender
        img::Mask mask;     // dose le résultat (vide : partout)
        img::Rect content;  // le contenu placé, d'après lequel certains filtres se cadrent
        bool partial = false; // le résultat de through, dosé, est ce que montre l'objet : une partie peut en être calculée seule
        std::function<PartialFilter(PartialFilter)> through; // le filtre, fondu selon ses options, puis ceux qui le suivent (vide : lui seul)
        std::function<img::Plane()> under; // ce que montre le masque là où il cache les filtres (vide : ce que le filtre reçoit)
    };
    std::optional<SmartLive> beginSmartLivePreview();
    std::function<img::Layer()> smartLiveRender(const Filter& filter); // l'objet refait avec ce filtre, à passer à showSmartLive
    // smart vide : un résultat partiel, qui ne change que les pixels
    void showSmartLive(const img::Plane& made, std::shared_ptr<const img::SmartObject> smart = {});
    void hidePreview(); // « Aperçu » décochée : les pixels d'avant, l'aperçu reste ouvert
    // Virage HDR : l'image est aplatie le temps de la boîte (sans état d'historique) ; annulée, elle revient
    void beginFlatPreview();
    void endFlatPreview(bool keep);
    bool endPreview(bool keep, const QString& label, bool layerCopy = false);
    img::Document documentBeforePreview(); // le document sans l'aperçu du filtre ou du réglage
    bool previewing() const { return preview_.has_value() || smartPreview_.has_value(); }

    // Filtres dynamiques (Photoshop) : sur un objet dynamique, un filtre du menu Filtre s'ajoute à ses filtres
    // dynamiques au lieu de changer ses pixels. beginSmartFilter annonce la commande (son identifiant) ; ses
    // réglages (relevés dans sa boîte) arrivent par setSmartFilterValues avant la validation ; replace : indice du
    // filtre remplacé (modifier un filtre dynamique), −1 pour en ajouter un.
    bool smartFilterTarget() const;
    bool takesSmartFilter() const; // un filtre de plus : pas sous un verrou des pixels, qui laisse modifier ceux en place (PhotoCraft #5655)
    std::optional<img::Plane> filterInput();
    std::optional<img::Displacement> editedDisplacement() const;
    // Les réglages du filtre dynamique que la commande en cours modifie, son déplacement compris ; vide : elle en ajoute un
    std::optional<std::vector<std::string>> editedFilterValues() const;
    void beginSmartFilter(const QString& command, int replace = -1, const QString& name = {});
    void setSmartFilterValues(const std::vector<std::string>& values) { smartValues_ = values; }
    const std::vector<std::string>& smartFilterValues() const { return smartValues_; }
    void endSmartFilter() { smartCommand_.clear(); smartReplace_ = -1; smartLater_.reset(); }
    // Les calculs partiels des filtres visibles qui suivent celui qu'on modifie, dans l'ordre ; vide : l'un d'eux n'en a pas
    void setLaterFilters(std::optional<std::vector<PartialFilter>> later) { smartLater_ = std::move(later); }
    bool smartFilterPending() const { return !smartCommand_.isEmpty(); }
    // Reconstruction d'un filtre dynamique lu dans un fichier : l'aperçu ne change rien et garde le filtre ici
    void setCapturingFilter(bool on)
    {
        capturing_ = on;
        captured_ = {};
        capturedPartial_ = {};
    }
    const Filter& capturedFilter() const { return captured_; }
    bool capturingFilter() const { return capturing_; }
    void capturePartial(PartialFilter filter) { capturedPartial_ = std::move(filter); } // son calcul partiel, s'il en a un
    const PartialFilter& capturedPartial() const { return capturedPartial_; }
    // Changement des filtres dynamiques d'un objet (calque i), un état d'historique
    bool editSmartFilters(int i, const QString& label, const std::function<void(img::SmartObject&)>& edit);
    // L'effet d'un filtre non pris en charge n'est que dans les pixels venus du fichier : un nouveau calcul le perdrait. Refusé,
    // avec un message, tant qu'il se montre et reste dans la pile (next : la pile d'après ; nul : la même) (PhotoCraft #15448)
    QString keptFilterRefusal(int i, const img::SmartObject* next = nullptr, int replaced = -1) const; // le même refus sans l'annoncer ; vide : rien ne s'y oppose
    // replaced : le filtre rouvert, qui prend un nouveau rendu (sa texture ou sa carte retrouvée) ; seuls les autres comptent
    bool keptFilterStays(int i, const img::SmartObject* next = nullptr, int replaced = -1);
    // Le masque filtrant qui manque à l'objet dynamique i : la sélection, qui est alors retirée, sinon blanc (PhotoCraft #30607)
    bool addFilterMask(int i);
    // Un filtre glissé à un autre rang de sa pile (0 : le premier appliqué, en bas) (PhotoCraft #4897)
    bool moveSmartFilter(int i, int from, int to);
    // Un filtre, ou tous (−1) avec leur masque si l'objet d'arrivée n'en a pas, glissés sur un autre objet dynamique, copiés avec
    // Alt : ils se posent en haut de sa pile (PhotoCraft #4271)
    bool canTransferSmartFilters(int from, int filter, int to) const;
    bool transferSmartFilters(int from, int filter, int to, bool copy);
    // Le même changement, dont le rendu made est déjà fait (Options de fusion)
    bool keepSmartFilters(int i, const QString& label, const img::Layer& made);
    // L'objet dynamique changed après edit, à calculer dans un autre fil : la fonction ne lit plus la session. Vide si un de ses filtres
    // ne peut être reconstruit que par l'interface
    std::function<img::Layer()> smartEditRender(img::Layer changed, const std::function<void(img::SmartObject&)>& edit) const;

    // Le temps de sa portée, applyFilterNow et editSmartFilters peuvent rendre un grand objet dynamique dans un autre fil. Le
    // document reste celui d'avant, puis reçoit le résultat et son état d'historique. Pour une commande de l'utilisateur, qui
    // n'attend pas le résultat
    class Later {
    public:
        explicit Later(Session* s) : session_(s), was_(s && s->later_)
        {
            if (s) s->later_ = true;
        }
        ~Later()
        {
            if (session_) session_->later_ = was_;
        }
        Later(const Later&) = delete;
        Later& operator=(const Later&) = delete;

    private:
        QPointer<Session> session_;
        bool was_;
    };
    // Une fenêtre montre ce document : les cartes de Dispersion liées d'un grand document se refont dans un autre fil. Sinon
    // elles se refont sur place
    void setLateLinks(bool on) { lateLinks_ = on; }
    void refreshLinks(); // sur place, dans l'état courant
    bool isLate() const { return late_ != nullptr; } // un tel rendu est en cours
    bool allowsLate() const { return later_; }
    bool isWholeLate() const { return late_ && late_->whole; } // de changeWhole : cancelLate l'abandonne
    // Attend ce rendu, ou l'historique qui se relit, et l'applique. Tout ce qui lit ou change le document pour de bon passe par ici ; un clic ou une touche aussi
    void finishLate();
    // Une commande qui refait le document entier : work, sur une copie, puis keep reçoit cette copie dans le fil de l'interface.
    // Demandée d'une fenêtre (Later) et plus longue que wholeWaitMs, elle finit dans un autre fil : wholeStarted est émis, le
    // document reste tel quel jusqu'au résultat, et cancelLate l'abandonne. work ne lit pas la session ; faux : rien ne change
    using WholeWork = std::function<bool(img::Document&)>;
    void changeWhole(const QString& label, WholeWork work, std::function<void(img::Document)> keep);
    // Sans Later, pendant une action jouée ou enregistrée : fait work dans un autre fil et attend, l'interface restant vivante.
    // Faux : abandonné ; vide : à faire ici
    std::function<std::optional<bool>(const QString& label, const std::function<void()>& work)> waitAside;
    bool stopped() const { return stopped_; }
    bool takeStopped() { return std::exchange(stopped_, false); } // un tel calcul vient d'être abandonné
    void cancelLate(); // un tel calcul seulement ; sans attendre
    inline static int wholeWaitMs = 300;
    bool bigEnoughForLate() const; // sinon, tout se calcule sur place
    // Les filtres dynamiques de doc reconstruits, ce que seule l'interface sait faire ; faux : doc ne se calcule que dans son fil
    bool readyApart(img::Document& doc) const;
    // Un trait des Correcteurs, réparé dans un autre fil : l'image garde son aperçu, et son état d'historique suit quand il est
    // prêt. Un trait des mêmes outils peut commencer sans l'attendre ; il se répare après lui, sur son résultat. Tout le reste
    // passe par finishLate, qui les attend : annuler, enregistrer ou fermer les trouve dans l'historique.
    struct Heal {
        QString label;
        img::Rect area;                          // ce que l'aperçu et la réparation touchent
        std::function<void(img::Plane&)> repair; // le calque d'avant le trait devient celui d'après
    };
    void startHeal(img::Plane before, Heal heal); // before : si aucun trait n'attend
    bool healing() const { return heals_ != nullptr; }
    // Un autre trait des mêmes outils se peint : rien ne change sous lui
    void holdHeals(bool on);
    // Le document d'avant un trait, calque ajouté par l'appui compris : Échap le rend tel quel, sans étape d'historique
    struct StrokeMark {
        img::Document doc;
        std::optional<img::LayerMask> filterMask;
        bool filterMaskDirty = false, editingMask = false;
        int layerCounter = 0;
    };
    StrokeMark strokeMark() const { return {doc_, filterMaskWork_, filterMaskDirty_, editingMask_, layerCounter_}; }
    void restoreStroke(StrokeMark mark);
    std::function<bool(QObject*, QEvent*)> healChains; // cet appui commence un tel trait
    // Un geste change peut-être ce que suit une carte de Dispersion, un masque dynamique ou un calque lié par propriété : les vues
    // montrent son effet dès qu'il est calculé, dans un autre fil. Sans rien de tel, rien à faire
    void followLinks();
    bool showsLive() const { return !live_.empty(); }
    bool computesLive() const { return liveJob_ || liveAgain_ || liveAsked_; }
    bool followsLinks() const { return lateLinks_ && (hasLinks_ || hasShared_ || hasMasks_ || hasDepths_); }
    // Les gestes que le document ne reçoit qu'à leur fin, tels que cette fin les rendra ; vides s'ils ne changent rien
    LiveGesture gradientGesture(QPointF from, QPointF to, const img::GradientOptions& options);
    LiveGesture puppetGesture(const img::PuppetWarp& w, img::Resample method) const;
    LiveGesture perspectiveGesture(const std::vector<img::PerspectivePlane>& planes, img::Resample method) const;
    LiveGesture contentAwareGesture(QRect dst, const QImage& scaled, img::Rgba8 background) const;
    int liveRuns() const { return liveRuns_; } // pour les essais
    img::Document shownDocument() const; // une copie du document avec ces calques
    [[nodiscard]] img::LiveLinkScope showLive(const img::Document& doc); // de même, sans copie, le temps de composer
    void dropLate(); // l'abandonne, le document gardant son état : à la fermeture
    img::OutlineResult outlineFill(const std::vector<img::PointF>& points, img::Rgba8 foreground, img::Rgba8 background,
                                   img::OutlineFillOptions options, bool newLayer);
    bool bucketFill(QPoint at, const img::ToolColor& color, int tolerance, bool contiguous, bool antialias, bool allLayers, const img::FillOptions& options,
                    const img::Pattern* pattern = nullptr);
    // Edition › Utiliser comme motif : l'image fusionnée dans le cadre de la sélection rectangulaire (sinon toute
    // l'image) ; vide si la sélection n'est pas un rectangle net
    std::optional<img::Pattern> patternFromImage() const;
    bool patternTooLarge() const; // la zone que prendrait le motif dépasse 8 000 pixels de côté
    // Pièce, « Utiliser le motif » : la sélection est réparée avec le motif
    bool patchWithPattern(const img::Pattern& pattern);
    // Sélection rapide : la trace (pixels du document) d'une forme de diamètre size, combinée selon op
    // Sélection d'objet : l'objet dans le rectangle r (ou dans le lasso, s'il a des points), ou sous le point p.
    // Alt sans « Soustraction d'objet » retire simplement la forme tracée, comme dans Photoshop
    bool objectSelection(QRect r, const std::vector<QPointF>& lasso, bool allLayers, img::Mask::Op op, bool objectSubtract, bool hardEdge = true);
    bool objectSelectionAt(QPointF p, bool allLayers, img::Mask::Op op, bool hardEdge = true, const img::QuickRegion* preview = nullptr);
    bool selectSubject(bool allLayers); // Sélection › Sujet
    bool canRemoveBackground() const;   // un calque de pixels ou un objet dynamique, verrouillé ou non
    bool removeBackground();            // faux : aucun sujet trouvé
    // Sélection › Sélectionner et masquer… (règles de PhotoCraft, select.refineEdge). La sélection de départ est la
    // sélection, sinon le masque de fusion du calque actif (targetMask : le masque d'abord) ; les retouches de l'espace
    // de travail s'y appliquent dans l'ordre, puis le contour est amélioré et le résultat va vers la sortie choisie
    enum class RefineOutput { Selection, LayerMask, NewLayer, NewLayerWithMask, NewDocument, NewDocumentWithMask };
    struct RefineEdgeOptions {
        img::RefineParams params;
        std::vector<img::EdgeStroke> strokes; // Outil Amélioration du contour, dans l'ordre
        std::vector<img::SelectionEdit> edits;
        bool decontaminate = false; // les sorties Sélection et Masque de fusion deviennent Nouveau calque avec masque de fusion
        float amount = 100;
        std::optional<RefineOutput> output; // vide : Masque de fusion sans sélection si le calque actif en a un, sinon Sélection
        bool sampleAllLayers = false;
        bool targetMask = false;
    };
    bool canSelectAndMask() const;
    bool selectAndMaskMode() const; // ni Bitmap ni Couleurs indexées // une sélection, ou un masque de fusion sur le calque actif
    img::Mask selectAndMaskStart(bool targetMask) const;
    RefineOutput defaultRefineOutput() const;
    // Les sorties Nouveau document rendent le document dans newDocument, que la fenêtre ouvre
    bool selectAndMask(const RefineEdgeOptions& o, std::optional<img::Document>* newDocument = nullptr);
    bool maskAllObjects();              // Calque › Masquer tous les objets ; faux si aucun objet
    bool selectSky(bool allLayers = true); // Sélection › Ciel (sur l'image fusionnée, ou le calque actif) ; faux si aucun ciel
    // Sélection › Zone de mise au point… : la zone nette (range et noise de 0 à 1), adoucie d'un pixel si soften ; vide
    // si rien n'est net
    std::optional<img::Mask> focusAreaMask(float range, float noise, bool soften) const;
    // Les pixels du calque actif seul, affiché ou non ; l'image fusionnée avec un masque ou une couche pour cible, ou un
    // calque vide et une sélection (PhotoCraft #27012)
    bool focusAreaMerged() const;
    bool focusAreaSelectsNothing() const; // groupe simple sans sélection : l'étape seule
    // Un groupe ordinaire est actif (ni plan de travail, ni cadre) ; et visé, sans « Échantillonner tous les calques » : le clic de
    // la Sélection d'objet y prend tout le document et le survol n'y montre rien (PhotoCraft #12863)
    bool plainGroupActive() const;
    bool plainGroupTargeted(bool allLayers) const;
    void focusAreaOfGroup() { commit(tr("Zone de mise au point")); }
    void selectMask(img::Mask mask, const QString& label) { setSelection(std::move(mask), label); } // un état d'historique
    // Ce que la sélection automatique peut prendre : tout ; ce qui n'est pas entièrement verrouillé (Déplacement donné par
    // Ctrl) ; ce qui peut bouger (outil Déplacement)
    enum class LayerPick { Any, Unlocked, Movable };
    bool hitsLayer(int i, QPoint p, LayerPick pick) const;
    // Le calque visible le plus haut qui a un pixel non transparent en p (group : son groupe le plus extérieur) ;
    // -1 s'il n'y en a pas
    int layerAt(QPoint p, bool group, LayerPick pick = LayerPick::Any) const;
    // Les calques dont le contenu touche le rectangle deviennent la sélection de calques (add : s'y ajoutent) ; faux si aucun
    // Calques que la touche [ ou ] parcourt au point p, du haut vers le bas (ni l'arrière-plan ni un calque verrouillé)
    std::vector<int> layersAt(QPoint p) const;
    // Limites du contenu visible d'un calque ou d'un groupe (vide pour l'arrière-plan)
    QRect layerOutline(int i) const;
    // Ce que mesurent les repères commentés : tout le calque, quelle que soit la sélection, ou tout le contenu d'un groupe,
    // calques masqués compris (PhotoCraft #28920)
    QRect wholeBounds(int i) const;
    bool selectLayersIn(QRectF area, bool group, bool add, LayerPick pick);
    // Calque › Alignement (0 à 5) et Calque › Répartition (0 à 5, 6 Horizontalement, 7 Verticalement) des calques
    // choisis ; message reçoit le refus
    bool alignLayers(int edge, QString* message = nullptr, bool toCanvas = false);
    bool distributeLayers(int kind, QString* message = nullptr);
    bool canAlign(bool toCanvas = false) const;      // deux calques (liés compris), une sélection ou un plan de travail
    bool canDistribute() const; // trois calques avec un contenu
    // Tranches : les tranches résolues (avec les automatiques), nom de base des tranches (le document)
    std::vector<img::ResolvedSlice> resolvedSlices() const;
    std::string sliceBaseName() const;
    uint32_t addSlice(QRect r, const QString& label);                 // tranche utilisateur ; 0 si r est vide
    bool setSliceRect(uint32_t id, QRect r, const QString& label);    // sans validation si label est vide
    bool deleteSlice(uint32_t id);
    bool clearSlices();                                                // Affichage › Effacer les tranches
    uint32_t promoteSlice(QRect autoRect);                             // tranche automatique → utilisateur
    // Les options d'une tranche automatique en font une tranche utilisateur, en une seule étape
    uint32_t promoteSlice(const img::Slice& options);
    bool setSliceOptions(uint32_t id, const img::Slice& options);
    // Calque › Nouvelle tranche d'après un calque : une par calque sélectionné ; rend celle du calque actif
    uint32_t layerBasedSlice();
    bool canSliceLayer(const img::Layer& l) const; // ni l'Arrière-plan, ni un calque qui a déjà la sienne
    enum class SliceOrder { Front, Forward, Backward, Back };
    bool reorderSlice(uint32_t id, SliceOrder order); // parmi les tranches utilisateur
    // Combiner les tranches : les deux tranches utilisateur choisies deviennent leur cadre commun, à la place et avec les
    // options de celle du dessous (PhotoCraft #26579)
    bool canCombineSlices() const;
    bool combineSlices();
    // Diviser la tranche : coupures intérieures, en pixels depuis le bord gauche (xs) et le bord haut (ys)
    bool divideSlice(uint32_t id, const std::vector<int>& xs, const std::vector<int>& ys);
    std::optional<std::vector<img::Slice>> dividedSlices(uint32_t id, const std::vector<int>& xs, const std::vector<int>& ys) const;
    void previewSlices(std::vector<img::Slice> slices); // aperçu, sans état d'historique
    void commitSlices(const QString& label);
    bool slicesFromGuides(); // Tranches d'après les repères : les cases des repères remplacent les tranches
    // Tranches choisies par l'outil Sélection de tranche (Maj + clic en ajoute) ; une tranche automatique se
    // choisit seule, par son rectangle
    const std::vector<uint32_t>& selectedSlices() const { return selectedSlices_; }
    std::optional<QRect> selectedAutoSlice() const { return selectedAuto_; }
    void selectSlices(std::vector<uint32_t> ids, std::optional<QRect> autoRect = std::nullopt);
    const img::Slice* slice(uint32_t id) const;
    bool moveSlicesBy(QPoint delta, const QString& label); // sans validation si label est vide
    // Aligner (0 à 5 : bords supérieurs, centres verticaux, bords inférieurs, bords gauches, centres horizontaux,
    // bords droits) ou répartir (6 à 11, dans le même ordre) les tranches choisies
    bool alignSlices(int mode);
    std::vector<int> guideShapes() const; // Nouveaux repères d'après la forme : les formes visibles choisies, ou celles des groupes choisis
    bool deletesEveryLayer() const;       // Supprimer ne laisserait aucun calque
    int statusItem = -1;                  // l'information de la barre d'état de ce document (PhotoCraft #27867)
    bool slicesLocked() const { return slicesLocked_; } // Affichage › Verrouiller les tranches
    // Repères : label vide = sans état d'historique (pendant un glisser)
    // Un nouveau repère sans couleur à lui prend celle des préférences du moment et la garde ; sur un plan de travail, il suit
    // la couleur des repères de plan de travail (PhotoCraft #18988)
    void setGuideColor(const QColor& c) { guideColor_ = c; }
    void addGuide(const img::Guide& g, const QString& label);
    void moveGuide(int i, double position, const QString& label);
    void setGuides(std::vector<img::Guide> guides, const QString& label);
    void removeGuides(std::vector<int> indices, const QString& label);
    void restoreSlices(std::vector<img::Slice> slices); // après un geste abandonné : aucune étape
    void setSlicesLocked(bool on) { slicesLocked_ = on; }
    bool quickSelection(const std::vector<QPointF>& points, float size, bool allLayers, img::Mask::Op op, bool enhanceEdge = false);
    // Gomme magique (règle de PhotoCraft) : efface la zone de la baguette autour de at ; l'arrière-plan devient
    // d'abord « Calque 0 » ; pixels transparents verrouillés (ou masque) : peint la couleur d'arrière-plan
    bool magicEraser(QPoint at, int tolerance, bool antialias, bool contiguous, bool allLayers, int opacity, img::Rgba8 background);
    bool gradient(QPointF from, QPointF to, const img::GradientOptions& options, bool classic = true); // classic : le mode de l'outil, pour le nom de l'étape
    // Dégradé prédéfini déposé sur l'image (panneau Dégradés, PhotoCraft 1a67d02b95) au pixel p du document : le calque visible
    // le plus haut sous le point le prend (forme : son fond ; calque de remplissage : son dégradé ; texte : une Incrustation en
    // dégradé ; pixels : un calque Dégradé au-dessus, écrêté) ; sinon un calque Dégradé au-dessus du calque actif. Rend le
    // calque touché ou créé, -1 si rien n'a changé (hors du document, calque verrouillé)
    int dropGradient(const img::GradientPreset& preset, QPoint p, std::array<float, 3> foreground, std::array<float, 3> background);
    int dropPattern(const img::Pattern& pattern, QPoint p); // de même pour un motif du panneau Motifs (PhotoCraft #31572)
    int dropFillLayer(int target, const img::FillContent& fill, const QString& kind); // leur nouveau calque, sur target
    int gradientDropTarget(QPoint p) const; // -1 : aucun calque

    // Géométrie du document. Toutes émettent sizeChanged() si la taille change.
    // fill : couleur de ce qui s'ajoute au calque Arrière-plan quand la zone de travail grandit
    // Outil Recadrage et Image › Recadrer (PhotoCraft) : cadre éventuellement incliné, remplissage d'après le contenu, taille
    // et résolution finales. La sélection disparaît ; sans « Supprimer les pixels rognés », l'arrière-plan devient un calque
    struct CropOptions {
        bool deletePixels = true, contentAware = false;
        bool keepSelection = false; // Image › Recadrer : elle suit la nouvelle origine ; l'outil l'enlève (PhotoCraft #30424)
        bool fitArtboard = true; // l'outil adapte le plan de travail unique, Image › Recadrer garde sa taille
        QSize target;          // vide : pas de rééchantillonnage
        double resolution = 0; // 0 : inchangée
        img::Resample resample = img::Resample::BicubicAutomatic; // vers target ; Au plus proche en Couleurs indexées
        img::Rgba8 fill{255, 255, 255, 255};
    };
    void cropFrame(const img::CropFrame& frame, const CropOptions& options);
    // Pourquoi « Remplissage d'après le contenu » ne peut pas servir avec le calque actif (vide : il peut)
    QString contentAwareCropRefusal() const;
    // Couleurs indexées, Bitmap et Multicouche suppriment toujours les pixels recadrés (PhotoCraft #17676)
    bool cropAlwaysDeletes() const;
    void crop(const QRect& r, bool deletePixels, const QString& label, img::Rgba8 fill = {255, 255, 255, 255});
    // Correction de perspective par recadrage : le quadrilatère q devient la zone de travail width × height ; ce que
    // l'arrière-plan gagne hors de l'image prend la couleur fill
    // Image › Taille de la zone de travail : r dans l'ancienne zone (les calques gardent ce qui dépasse)
    void resizeCanvas(const QRect& r, img::Rgba8 fill);
    bool perspectiveCrop(const img::Quad& q, int width, int height, img::Rgba8 fill, img::Resample method = img::Resample::BicubicAutomatic, double resolution = 0); // 0 : gardée
    void resizeImage(int width, int height, img::Resample method, double resolution = 0, bool scaleStyles = true, int noise = 0); // resolution 0 : inchangée
    void turn(img::Turn turn);      // tout le document
    void turnVectorMask(img::Turn turn);
    img::Layer* layerOrActive(int i); // i < 0 : le calque actif
    bool movesVectorMask() const { return editingVectorMask() && !doc_.activeLayer()->vmask->linked; } // délié et visé, il se déplace seul
    // Le calque actif, autour du centre de son contenu. Rend ce centre et l'endroit où il va, pour Transformer à nouveau ; rien
    // pour un masque, une couche ou un refus
    std::optional<std::pair<QPointF, QPointF>> turnLayer(img::Turn turn);
    // Cadre du calque de texte actif, seul choisi et sans sélection ni masque ; rien : le cadre de ses pixels
    std::optional<QRectF> loneTextFrame() const;
    // Pixels du calque (ou de l'objet dynamique) qui se transforme seul et en entier, d'avant la transformation : ce que
    // Propriétés suit pendant qu'elle est ouverte. Rien pour des pixels sélectionnés, un masque, un tracé, une forme, un texte
    std::optional<img::Rect> wholeTransformBounds() const;
    std::optional<QRect> loneTextBox() const; // le même en pixels entiers : la boîte de Transformation manuelle
    bool trimTransparentRefused() const { return doc_.hasBackground() && doc_.layer(0).visible; }
    bool trim(img::TrimBasis basis, img::TrimSides sides); // false : il ne resterait rien
    void revealAll();
    // Image › Rotation de l'image › Paramétrée ; les variantes du Bicubique y valent le Bicubique
    void rotateImage(double degrees, img::Rgba8 fill = {255, 255, 255, 255}, img::Resample method = img::Resample::Bicubic);
    // Outil Règle, « Redresser le calque » (règle de PhotoCraft) : tourne de façon que la ligne de mesure tombe
    // sur l'axe le plus proche. crop (par défaut pour l'arrière-plan) : tout le document tourne puis est recadré
    // sur le plus grand rectangle intérieur ; sinon le calque actif tourne autour du centre de la zone de travail.
    bool straighten(QPointF start, QPointF end, bool crop, img::Resample method = img::Resample::Bicubic); // method : sans recadrage
    // Avant un trait qui rend des pixels transparents (Gomme d'arrière-plan) : l'arrière-plan devient « Calque 0 »,
    // dans le même état d'historique que le trait
    void prepareTransparency();
    // Outil Œil rouge au point at (rien si aucune zone rouge n'est trouvée près du clic)
    bool redEye(QPoint at, int pupil, int darken, QRect box = {}); // box : rectangle tracé autour de l'œil
    // Outil Pièce : la sélection glissée de offset (règle de PhotoCraft) ; en mode destination, une sélection
    // rectangulaire nette suit la pièce
    bool patch(QPoint offset, const PatchSettings& settings);
    // Glisser de la Pièce : le calque réparé au décalage du pointeur, sans état d'historique (PhotoCraft patch_preview) ;
    // endContentMovePreview rend les pixels d'avant. Rien pour la Pièce d'après le contenu (calcul long, comme PhotoCraft)
    void previewPatch(QPoint offset, const PatchSettings& settings);
    // Aucun pixel visible du calque sous la sélection décalée de offset : la Pièce n'aurait rien à réparer
    bool patchAreaEmpty(QPoint offset) const;
    // Déplacement basé sur le contenu : la sélection est posée (fondue) à l'endroit visé ; en mode Déplacer, sa
    // place d'origine est remplie d'après le contenu. La sélection suit.
    // Transformer en cas de dépôt : l'échelle et la rotation du contenu (ContentMoveTransform). why : la raison d'un refus.
    bool contentAwareMove(QPoint offset, const PatchSettings& settings, const ContentMoveTransform& transform = {}, QString* why = nullptr);
    static img::ContentMove contentMoveOf(QPoint offset, const PatchSettings& settings, const ContentMoveTransform& transform);
    static QString contentMoveRefusal(img::ContentMoveCheck check);
    QString contentMoveProblem(QPoint offset, const PatchSettings& settings) const; // ce qui empêche ce déplacement, vide sinon
    // Aperçu de la boîte de Transformer en cas de dépôt (PhotoCraft content_aware_move_preview) : ce qu'il faut pour le
    // calculer hors du fil de l'interface (marge d'échantillonnage réduite), puis le montrer sur la cible sans état
    // d'historique ; endContentMovePreview rend les pixels d'avant
    struct ContentMoveInput {
        img::Plane target;
        img::Mask selection;
        img::Rect canvas;
        img::ContentMove move;
        bool keepAlpha = false;
        img::PixelSource sample;
    };
    std::optional<ContentMoveInput> contentMoveInput(QPoint offset, const PatchSettings& settings, const ContentMoveTransform& transform);
    void showContentMovePreview(const img::Plane& result, img::Rect changed);
    void endContentMovePreview();
    // Edition › Remplir › Contenu pris en compte (il faut une sélection)
    bool contentAwareFill(img::BlendMode mode, float opacity, bool preserveTransparency, const QString& label, bool adapt = true, const img::TurnedSources& turned = {});
    // Edition › Remplissage d'après le contenu… (règles de PhotoCraft) : pourquoi la commande n'est pas offerte (vide :
    // elle l'est) ; ni en Couleurs indexées, ni sur un calque masqué ou verrouillé lui-même, il faut un calque de pixels
    // et une sélection
    QString contentAwareFillUnavailable() const;
    enum class CafOutput { Current, NewLayer, Duplicate };
    // Ce que l'espace de travail lit, figé : le calque layer, l'image visible (Échantillonner tous les calques), la
    // sélection
    struct CafInput {
        img::Plane layer;
        img::PixelSource sample;
        img::Mask selection;
        img::Rect canvas;
    };
    CafInput contentAwareInput(int layer, bool sampleAll) const;
    // Le remplissage, en un état de l'historique ; le calque source reste celui de l'ouverture (layer). Faux avec la
    // raison dans error ; vrai sans rien changer quand la zone Automatique n'a rien à prendre parce que tout est à remplir
    // Supprimer et remplir la sélection (menu contextuel) : remplit sur place d'après l'entourage puis désélectionne, en un état
    bool deleteAndFillSelection(QString* error = nullptr);
    bool contentAwareFillWorkspace(int layer, const img::CafRequest& request, CafOutput output, bool sampleAll, QString* error = nullptr);
    // Outil Retirer : les traits partent ensemble, en un état ; sur un nouveau calque si c'est demandé, toujours
    // au-dessus d'un objet dynamique
    bool removeStrokes(const std::vector<img::RemoveArea>& strokes, const RemoveSettings& settings);
    // L'image affichée, figée maintenant (« Échantillonner tous les calques »)
    img::PixelSource imageSampler() const;
    img::Plane visibleImage() const; // l'image fusionnée du moment, en coordonnées du document

    // Calque « Arrière-plan » (Calque › Nouveau)
    bool activeIsBackground() const { return doc_.activeLayer() && doc_.activeLayer()->background; }
    // Avant un filtre qui rend des bords transparents (Grand-angle adaptatif) : l'arrière-plan devient « Calque 0 »,
    // sans état d'historique (celui du filtre le contient)
    void floatActiveBackground();
    // Ajoute un calque vide nommé au-dessus de l'actif sans état d'historique (le calcul qui suit fait l'état)
    void addLayerQuiet(const QString& name);
    void layerFromBackground(const QString& name, img::BlendMode mode = img::BlendMode::Normal, int opacity = 100);
    bool backgroundFromLayer(img::Rgba8 fill);

    // Transformation manuelle. beginTransform() retire du calque actif les pixels à transformer (ceux de la
    // sélection, sinon tout le calque) ; floatingImage() les donne pour l'aperçu, à floatingRect() dans le
    // document. endTransform(&m) les pose transformés et valide l'action ; endTransform(nullptr) les remet.
    // outline : Sélection › Transformer la sélection, seul le contour de la sélection se transforme
    // whole : le calque entier, quelle que soit la sélection ; blank : même si la sélection ne prend rien du calque, son
    // contour se transforme alors seul ; bare : l'aperçu montre les objets dynamiques sans leurs filtres (PhotoCraft #25570)
    // clear : la place quittée sur l'arrière-plan est transparente, sans la couleur d'arrière-plan (Marionnette)
    bool beginTransform(bool outline = false, bool whole = false, bool blank = false, bool bare = false, bool clear = false);
    // Ce que dit l'avis de la boîte ouverte quand elle déplace un objet qui a des filtres dynamiques, seul, avec d'autres
    // calques ou dans un groupe ; None : pas d'avis
    enum class FilterNotice { None, One, Several, Group };
    FilterNotice transformFilterNotice() const;
    std::function<img::Resample()> imageInterpolation; // Préférences › Interpolation de l'image, donnée par la vue
    std::function<img::ToolColor()> backgroundColor; // couleur d'arrière-plan du moment, donnée par la vue
    // Les encres dans lesquelles le premier plan ou l'arrière-plan qui montre cette couleur a été choisi, données par la vue
    std::function<std::optional<std::array<float, 4>>(img::Rgba8)> pickedInks;
    bool toolColors = true; // faux le temps d'un remplissage d'une autre couleur : pickedInks n'y compte pas
    bool isTransforming() const { return floating_.has_value(); }
    // Un groupe, ou plusieurs calques sélectionnés : la transformation emporte tous leurs calques, comme Photoshop
    bool transformingMany() const { return floating_ && !floating_->members.empty(); }
    // Les calques qu'une transformation emporterait ensemble (vide : le calque actif seul)
    std::vector<int> transformMembers() const;
    // L'arrière-plan choisi avec d'autres calques : la boîte, les rotations et les symétries le refusent, verrouillé
    // (PhotoCraft #11101, #28315) ; Transformer à nouveau l'emporte, lié ou choisi, et il devient un calque (#28318)
    bool backgroundAmong() const;
    // Un calque que seul un lien emporte est verrouillé en position, ou est l'arrière-plan (seul compté : backgroundOnly),
    // alors qu'aucun calque choisi ne l'est lui-même (PhotoCraft #28317)
    bool linkedHeld(bool backgroundOnly) const;
    bool linkedToBackground() const;
    // Un plan de travail visé seul, sans sélection : la Transformation manuelle est grisée (PhotoCraft)
    bool lockedArtboardTarget() const;
    bool againTakesBackground() const;
    bool beginTransformWithBackground(); // tous ces calques entiers, quelle que soit la sélection
    // Parmi eux, ceux qu'une sélection de pixels limite : les calques de pixels, de réglage et de remplissage choisis
    // eux-mêmes. Un groupe et ses calques, un texte, une forme et un objet dynamique se transforment entiers (PhotoCraft)
    bool limitedBySelection(int layer) const;
    // Pendant leur transformation, le cadre des pixels qu'un tel calque donne à la boîte
    std::optional<img::Rect> limitedFrame(int layer) const;
    // Le cadre commun que la Transformation manuelle ouvre sur plusieurs calques, choisis ou liés : leurs calques entiers, même
    // si une sélection n'en prend qu'une partie ; vide si elle ne prend rien d'eux. Rien pour un seul (PhotoCraft #25373)
    std::optional<img::Rect> severalFrame() const;
    // Ce qu'un calque donne à ce cadre : la boîte de texte d'un paragraphe horizontal, non son encre (PhotoCraft)
    static img::Rect memberFrame(const img::Layer& l);
    // La sélection suit la boîte
    bool transformingSelection() const { return floating_ && !floating_->selection.empty(); }
    bool transformingText() const; // un texte, seul ou parmi plusieurs calques : la boîte ne se tord pas
    bool transformingOutline() const { return floating_ && floating_->outline; }
    // Transformer la symétrie (PhotoCraft begin_symmetry) : la boîte entoure les axes d'une symétrie droite, à travers la
    // zone de travail, ou le tracé d'où vient la symétrie. La validation fait un état « Transformer le tracé ».
    bool beginSymmetryTransform();
    bool transformingSymmetry() const { return floating_ && floating_->symmetry; }
    // Une symétrie droite tourne, s'étire et se déplace, mais ne se déforme pas par une grille
    bool transformingStraightSymmetry() const { return transformingSymmetry() && floating_->symmetry->mode != img::SymmetryMode::Path; }
    // La boîte emporte un calque de forme dynamique seul (sa forme est cachée dans le document pendant la transformation)
    bool transformingLiveShape() const { return floating_ && floating_->shape && floating_->original.vmask && img::liveShape(*floating_->original.vmask); }
    // Un objet dynamique seul : sa barre n'a ni inclinaison ni interpolation (PhotoCraft #17883)
    // Cadre du contenu d'un objet dynamique (en pixels du contenu) et son placement : la boîte que prend sa
    // transformation ; vide pour un autre calque, un cadre d'image, un objet déformé ou au contenu illisible (PhotoCraft)
    std::optional<std::pair<QRectF, img::Homography>> smartBox(int i) const;
    bool placing() const { return placement_.has_value(); } // une image importée attend sa boîte
    bool transformsApart() const { return floating_ && !floating_->ofPath(); } // un tracé seul est toujours rapide
    bool transformingPixelLayer() const // un calque de pixels, seul
    {
        return floating_ && floating_->members.empty() && !floating_->outline && !floating_->maskOnly && !floating_->ofPath() && floating_->original.hasPixels() &&
               !floating_->original.smart && !floating_->original.text && !floating_->original.shape && !floating_->original.fill;
    }
    bool transformingSmartObject() const
    {
        return floating_ && floating_->members.empty() && !floating_->outline && !floating_->maskOnly && !floating_->ofPath() && floating_->original.smart &&
               floating_->smartCommand.isEmpty();
    }
    // Transformation libre du tracé (PhotoCraft begin_path) : le tracé de travail ou enregistré index se transforme
    // seul, sans pixels ; pathBeforeTransform() le donne tel qu'il était, pour l'aperçu. Faux sans point à transformer.
    bool beginPathTransform(int index, const std::vector<std::pair<int, int>>& knots = {}); // knots : ces points seulement
    const std::vector<std::pair<int, int>>& transformingKnots() const { return floating_->knots; }
    bool transformingPath() const { return floating_ && floating_->ofPath(); }
    int transformingPathIndex() const { return floating_ ? floating_->path : -1; }
    const img::Path& pathBeforeTransform() const { return floating_->pathBefore; }
    // Le masque de fusion se transforme seul : ciblé et délié ; lié, quand une sélection limite la transformation ou sur un
    // calque de réglage sans autre calque ni masque vectoriel à emporter (PhotoCraft lone_target, #22382)
    bool maskTransformTarget() const;
    // Un masque lié est refusé comme son calque quand la position de celui-ci est verrouillée ; un masque délié jamais
    bool maskTransformLocked() const;
    // Les verrous du calque, les siens et ceux de ses groupes, refusent sa transformation (PhotoCraft locks_refuse, #28136) ;
    // whole : il bouge en entier malgré la sélection
    bool transformLocked(int layer, bool whole = false) const;
    // Le calque de pixels ou l'objet dynamique actif, seul sélectionné, est masqué par son propre œil : ni transformation ni
    // déformation, de ses masques non plus ; une couche alpha ou le masque rapide se transforme à sa place (PhotoCraft
    // #25418, #28115). Texte, forme, remplissage, groupe et calque que seul son groupe masque ne sont pas concernés
    bool hiddenForTransform() const;
    // Le calque visé a son propre œil fermé : Couper, Effacer, Remplir, Contour et les filtres le refusent, son masque
    // compris ; un calque que seul son groupe masque les prend (PhotoCraft #10476, #27088). Une couche alpha ou le mode
    // Masque est modifié à sa place. Copier lit ses pixels
    bool hiddenForEdits() const { return alphaTarget() < 0 && doc_.hasActive() && !doc_.activeLayer()->visible; }
    // Édition › Transformation est grisé par un verrou plutôt que refusé par une alerte : un objet dynamique seul, ou un
    // calque de pixels limité par la sélection, même parmi d'autres ; ownMask : le masque visé suit sa propre règle
    bool transformGreyed(bool ownMask = true) const;
    // Les calques et groupes qu'une transformation emporte : les choisis et ceux qui leur sont liés (PhotoCraft box_targets)
    std::vector<int> transformBlocks() const;
    bool linkedBackground_ = false; // transformBlocks() prend aussi un arrière-plan seulement lié
    // Le cadre de la boîte : la sélection qui limite les pixels ou le masque, sinon leur contenu (PhotoCraft #5297)
    QRect floatingBox() const;
    QString resultTooLarge(double x0, double y0, double x1, double y1) const; // transformTooLarge, d'un seul résultat
    bool needsMaskedTransformPreview() const { return floating_ && (floating_->fixedMask || floating_->maskOnly || floating_->inPlace); }
    img::Document maskedTransformPreview(const img::Homography& h, img::Resample method, const img::Warp* warp, bool hardOutline = false) const;
    // Entre deux de ces aperçus, la zone que prennent les calques qui bougent, sans leurs effets ; vide : tout peut changer
    std::optional<img::Rect> transformedArea(const img::Document& was, const img::Document& now) const;
    int floatingTop() const; // le plus haut des calques en cours de transformation
    const QImage& floatingImage() const { return floating_->image; }
    QRect floatingRect() const { return floating_->rect; }
    bool floatsWholeLayer() const { return floating_->members.empty() && floating_->selection.empty() && !floating_->ofPath() && !floating_->outline; }
    // Le groupe d'écrêtage du calque qui se transforme, pour l'aperçu : sa base, ou les calques écrêtés sur lui (au
    // document, sans leur mode de fusion)
    const QImage& floatingClipBase() const { return floating_->clipBase; }
    const std::vector<QImage>& floatingClipped() const { return floating_->clipped; }
    const img::Layer& floatingLayer() const { return floating_->original; } // opacité et visibilité pour l'aperçu
    // Un objet dynamique se redessine avec l'Interpolation de l'image des Préférences, quelle que soit method (PhotoCraft #28338)
    void endTransform(const img::Affine* m, img::Resample method, const QString& label = {});
    // Torsion et Perspective : les pixels (ou la forme, ou le contour) passent par l'homographie
    void endTransformProjective(const img::Homography& h, img::Resample method, const QString& label = {});
    // Pourquoi le résultat d'une transformation est trop grand pour être calculé : plus que la mémoire de l'ordinateur (la règle de
    // Taille de l'image), ou au-delà de ce qu'une projection atteint. Vide : rien ne s'y oppose (PhotoCraft #6493, #7807)
    QString transformTooLarge(const img::Homography& h) const;
    QString transformTooLarge(const img::Warp& w) const;
    // Où arrive une boîte de pixels seulement déplacée : sur des pixels entiers, les moitiés vers le haut, pour garder les
    // valeurs (PhotoCraft #28955). Rien pour une échelle, une rotation, ou dès qu'un texte, une forme, un objet dynamique ou un
    // cadre suit : tous gardent alors le même décalage.
    std::optional<img::Affine> landing(const img::Homography& h) const;
    // hardOutline : contour net des calques de pixels (warpedLayerMesh)
    // La déformation enregistrée de l'objet dynamique qui se transforme, à rouvrir ; rien s'il n'en a pas, ou si un masque
    // lié l'a suivie. showStoredWarp choisit ce que montre l'aperçu : l'objet avec elle, ou les pixels qu'elle déforme.
    const img::StoredWarp* storedWarp();
    void showStoredWarp(std::optional<bool> overSource);
    // Transformation › Déformation d'un seul calque de texte : son style de Déformer le texte (PhotoCraft #3004). L'aperçu montre
    // le texte dessiné avec le style de w ; sans w, comme avant.
    bool transformsType() const;
    void showTypeWarp(const std::optional<img::Warp>& w);
    // Valide le style et un déplacement en pixels entiers, en une étape ; faux : rien n'a changé
    bool endTransformType(const img::Warp& w, int dx, int dy);
    QString typeWarpRefusal(const img::Warp& w); // pourquoi le texte ne peut pas prendre ce Cylindre ; vide s'il le peut
    void endTransformStoredWarp(const img::Warp& w, bool overSource); // w plane : la déformation est retirée
    void endTransformWarp(const img::Warp& w, img::Resample method, const QString& label = {}, bool hardOutline = false);
    // Déformation de la marionnette : les pixels flottants (la sélection, sinon le calque) passent par le maillage ;
    // le masque de fusion lié suit
    const img::Layer& floatingSource() const { return floating_->source; }
    void endTransformPuppet(const img::PuppetWarp& w, img::Resample method);
    // Le calque actif peut-il passer par la marionnette ou la déformation de perspective (un calque de pixels seul,
    // ni arrière-plan ni verrouillé)
    // un objet dynamique seul les reçoit comme filtre dynamique, même verrouillé en position. whole : la perspective, qui prend
    // le calque entier ; un objet dynamique la refuse tant qu'il y a une sélection (PhotoCraft #25055)
    bool canPuppetWarp(bool whole = false) const;
    bool warpsSeveral() const; // plusieurs calques choisis, ou un calque lié à un autre
    // Un calque de texte à qui il ne manque que d'être pixellisé : affiché, sans verrou, visé lui-même, sans sélection (PhotoCraft #29675)
    bool puppetWarpNeedsPixels() const;
    // Les mêmes, en filtre dynamique (core/smartwarp.h) : floatingSource() est ce que reçoit le filtre replace (−1 : un nouveau).
    // Valider passe par endTransformPuppet ou endTransformPerspective
    bool beginSmartWarp(const QString& command, int replace);
    bool smartWarping() const { return floating_ && !floating_->smartCommand.isEmpty(); }
    const std::vector<std::string>& openedSmartWarp() const { return floating_->smartOpened; } // ses réglages ; vide : nouveau
    // Les masques de l'objet ne se déforment pas avec lui : l'aperçu passe à travers. rect : sa place dans le document
    void maskSmartWarp(QImage& preview, const QRectF& rect) const;
    void endTransformPerspective(const std::vector<img::PerspectivePlane>& planes, img::Resample method);
    // Edition › Echelle basée sur le contenu (règles de PhotoCraft) : les pixels flottants (la sélection, sinon
    // le contenu du calque) passent à dst par coutures ; leur place est vidée comme par Effacer (la couleur
    // d'arrière-plan sur l'arrière-plan). protectChannel : une couche alpha du document, ou -1
    void endContentAwareScale(QRect dst, float amount, int protectChannel, bool skinTones, img::Rgba8 background);
    // L'aperçu de cette échelle, sur une copie réduite : de 256 pixels de côté au plus, le temps d'un geste, ou (fine) à la taille
    // que des coutures finissent en une seconde ou deux ; image vide si elle ne serait pas plus grande. À appeler de n'importe quel fil
    std::function<QImage(bool fine)> contentAwarePreview(QSize size, float amount, int protectChannel, bool skinTones) const;
    // Faux quand cet aperçu, posé sur le document, est ce que la validation montrera : un calque simple et rien au-dessus
    bool contentAwareInPlace() const;
    // Le document avec scaled étiré sur dst à la place des pixels du calque : ses masques, son mode, son style et les
    // calques qui le couvrent agissent (PhotoCraft #17296)
    img::Document contentAwareDocument(QRect dst, const QImage& scaled, img::Rgba8 background) const { return contentAwareDocument(doc_, *floating_, dst, scaled, background); }

    QPointer<QObject> textView; // la vue (CanvasWidget) où l'on tape du texte, une seule par document

protected:
    bool eventFilter(QObject* watched, QEvent* event) override; // pendant un rendu à part

signals:
    void wholeStarted(const QString& label); // changeWhole continue dans un autre fil
    void wholeEnded();
    void healed(); // les traits réparés à part sont dans le calque
    void textViewChanged(); // elle a changé, ou son texte
    void sizeChanged(); // émis avant pixelsChanged : la vue refait sa pyramide
    void pixelsChanged(const QRect& r);
    void firstLayerEffect(uint64_t uid);
    void clippingPreviewChanged(img::ClippingPreview mode);
    void liveViewsWanted(LiveViews& views); // ce que montre chaque vue
    void liveGestureAsked(bool& unseen); // une vue tient-elle un geste que le document ne reçoit qu'à sa fin ?
    void liveLinksChanged(const std::vector<img::Rect>& areas, const LiveViews& views); // les calques liés en direct se montrent autrement
    void layerDropChanged(); // seule la toile montre la pile temporaire
    void countsChanged(); // repères ou groupes de l'outil Comptage
    void rulerCleared();  // la ligne de l'outil Règle a été retirée du document (Taille de l'image)
    void rulerMoved();    // elle a pu suivre la géométrie du document, ou revenir avec un état de l'historique
    void timelineChanged(); // montage créé, supprimé, déplacé ou réglé
    void notesChanged(); // annotations ou note choisie
    void pathsChanged(); // tracés, tracé choisi ou points d'un tracé
    void slicesChanged();
    void guidesChanged();
    void paintTargetChanging(); // la vue termine le trait sur sa cible et abandonne les aperçus différés
    void textStylesChanged(const img::TextStyles& before); // le texte en cours de saisie suit aussi
    void aboutToLockAll(); // les calques choisis vont être entièrement verrouillés
    void aboutToPickLayer(uint64_t uid); // un clic sur une ligne du panneau Calques
    void activeLayerOnlyChanged();
    void layersChanged(); // pile, calque actif ou propriétés d'un calque
    void gradientSelectionChanged();
    void selectionChanged();
    void selectionMade(); // un outil, une couche ou un tracé vient d'en faire une : son contour se montre sans les extras
    void refused(const QString& why); // modification refusée : la barre d'état dit pourquoi
    void historyLost(const QString& why); // celui du fichier n'a pas pu être relu
    void quickMaskEmptied(); // sortie avec un masque tout noir après une entrée avec sélection
    void historyChanged();
    void committed(const QString& label); // un état de plus dans l'historique, sous ce nom
    void titleChanged();
    void samplersChanged();

private:
    uint64_t changes_ = 0;
    void beforeTargetChange();
    enum class Nudge { None, First, Join, Recorded };
    Nudge nudge_ = Nudge::None;
    std::optional<uint64_t> eyeSweep_; // glisser sur les yeux en cours : l'état qu'il a fait, ou 0
    bool sweepModified_ = false;       // le document était déjà modifié avant lui
    QString nudgeTarget_;
    struct TypedLevel {
        uint64_t layer = 0, state = 0, back = 0;
        bool fill = false;
        bool operator==(const TypedLevel&) const = default;
    };
    std::optional<TypedLevel> typedLevel_; // la dernière opacité tapée, tant que rien ne l'a suivie
    void commitLevel(bool fill, bool typed);
    QElapsedTimer nudgeAt_;
    bool pickable(int i, LayerPick pick) const;
    int outerGroup(int i) const;
    bool maskEditPending_ = false; // densité ou contour progressif du masque changés, pas encore validés
    bool vectorMaskEdit_ = false;  // … ceux du masque vectoriel
    bool vectorDensityEdit_ = false, vectorFeatherEdit_ = false; // lequel des deux, pour nommer l'étape
    int selectedNote_ = -1;
    std::vector<std::pair<uint64_t, int>> deletedNotes_; // états nés d'une suppression d'annotation, et son rang
    std::optional<std::string> historyLog_; // le journal entier, celui du fichier compris
    bool imageAssets_ = false;
    bool rawOriginal_ = false;
    bool upright_ = false;
    std::vector<uint32_t> selectedSlices_;
    std::optional<QRect> selectedAuto_;
    QString saveFolder_;
    uint64_t fromBackgroundUid_ = 0; // celui qu'a pris le calque tiré de l'arrière-plan
    uint64_t backgroundUid_ = 0; // identifiant de l'ancien arrière-plan, pour Arrière-plan d'après un calque
    QColor guideColor_;
    void colorGuide(img::Guide& g) const;
    bool slicesLocked_ = false;
    struct LayerDrop {
        int layer, ref, depth;
        bool into, copy;
        bool operator==(const LayerDrop&) const = default;
    };
    std::optional<LayerDrop> dropTarget_;
    bool restyleTexts(const std::function<bool(img::Document&)>& f); // refait le rendu des textes que f change
    std::unique_ptr<img::Document> dropPreview_;
    struct DrawnArt {
        img::Rect area{};
        bool created = false; // sur un nouveau calque
    };
    std::optional<DrawnArt> drawArt(const std::vector<img::art::Prim>& prims, bool newLayer, const QString& layerName);
    std::unique_ptr<img::Document> artBefore_;
    DrawnArt artShown_;
    struct Preview {
        img::TileBuffer pixels; // le calque (ou le masque) avant l'aperçu
        img::Rect shown;        // zone modifiée par le dernier aperçu
    };
    std::optional<img::Document> flatSaved_;
    bool dataSetPreview_ = false; // Appliquer l'ensemble de données : l'aperçu est montré
    img::ApplyResult applyDataSetNow(int index, const img::ImageLoader& load, QString& error); // document d'avant l'aplatissement de Virage HDR
    std::optional<Preview> preview_;
    bool appliesImage_ = false;
    std::vector<img::TileBuffer> inksBefore_; // aperçu d'un filtre sur toutes les encres : les couches d'avant
    void restoreInks();
    bool inkFilter_ = false; // la commande en cours est un filtre qui prend toutes les encres
    // Aperçu d'un filtre dynamique : l'objet d'avant
    struct SmartPreview {
        std::shared_ptr<const img::SmartObject> smart;
        img::TileBuffer pixels;
        int x = 0, y = 0;
        img::Rect shown;
        std::shared_ptr<const img::SmartObject> live; // le même objet, où chaque filtre a son calcul (beginSmartLivePreview)
    };
    std::optional<SmartPreview> smartPreview_;
    QString smartCommand_, smartName_;
    int smartReplace_ = -1;
    std::vector<std::string> smartValues_;
    bool capturing_ = false;
    Filter captured_;
    PartialFilter capturedPartial_;
    std::optional<std::vector<PartialFilter>> smartLater_;
    // Masque filtrant en cours de modification : une copie peinte par les outils, remise dans l'objet à chaque état
    bool editingFilterMask_ = false;
    std::optional<img::LayerMask> filterMaskWork_;
    uint32_t filterMaskLayer_ = 0;
    bool filterMaskDirty_ = false;
    void syncFilterMask();
    void leaveFilterMask(); // le masque filtrant n'est plus la cible
    // Les filtres de cet objet, calculés une fois tant que son masque filtrant est la cible (dans un autre fil sur un grand document) :
    // un trait ne refait ensuite que le dosage de ce qu'il a peint
    struct FilterRender {
        img::FilterMaskRender render;
        std::atomic<bool> cancel{false};
        bool anywhere = false;          // se calcule dans n'importe quel fil
        std::shared_future<void> ready; // en dernier : détruit d'abord, il attend le calcul
        FilterRender(const img::Layer& l, const img::Rect& canvas) : render(l, canvas) {}
        ~FilterRender() { cancel = true; }
    };
    std::shared_ptr<FilterRender> filterRender_;
    const std::shared_ptr<FilterRender>& filterRenderFor(int i);
    img::LayerMask takeFilterMask(const img::Layer& l); // la copie peinte, à la profondeur du document
    void applyFilterMask(int i, img::LayerMask m);
    void showFilterMask(int i, const img::Layer& made);
    void showLiveFilterMask();
    bool liveFilterMask_ = false;
    bool liveFilterMaskWaits_ = false; // les filtres se calculent encore dans leur fil
    QRect liveFilterMaskBehind_;       // peint pendant ce calcul, à montrer peu à peu
    int liveFilterMaskSlow_ = 0; // dosages de suite trop longs pour suivre le trait
    QRect liveFilterMaskArea_;   // peint depuis le dernier dosage
    QTimer liveFilterMaskTimer_;
    QElapsedTimer liveFilterMaskClock_;
    bool commitFilterMaskLate(const QString& label, img::History::Change change); // faux : à faire sur place
    struct Late {
        std::thread thread;
        std::atomic<bool> cancel{false};
        uint32_t layer = 0;                            // uid
        std::shared_ptr<const img::SmartObject> before; // l'objet qu'avait ce calque
        std::function<img::Layer()> render;
        std::optional<img::Layer> made;
        std::function<void(int, const img::Layer&)> keep; // dans le fil de l'interface
        std::function<void(int)> again;                   // tout refaire sur place : l'objet a changé, ou la mémoire a manqué
        // Cartes de Dispersion liées : le document à refaire, à la place d'un seul calque
        std::optional<img::Document> linked, linkedBefore;
        bool linkedDone = false;
        struct Whole {
            QString label;
            WholeWork work;
            std::function<void(img::Document)> keep;
            img::Document made;
            uint64_t state = 0; // l'état d'où il part
            bool done = false, changed = false, shown = false;
        };
        std::unique_ptr<Whole> whole;
        std::promise<void> ended;
        uint64_t id = 0;
    };
    uint64_t lateId_ = 0;
    // Les objets et calques de filtre dont la carte suit un calque changé sont refaits, dans cet état d'historique ; un grand
    // document les reçoit après l'état, d'un autre fil
    bool lateLinks_ = false;
    // Calques liés par propriété : ce que le prochain état doit savoir, et les filtres dynamiques qu'il reçoit après coup
    img::LinkMoment linkMoment_;
    bool transformed_ = false; // une transformation s'enregistre
    std::vector<std::pair<uint64_t, uint64_t>> sharedFilters_;
    void shareProperties(bool later);
    void warnLocked(const std::vector<uint64_t>& layers);
    void startLinks();
    // Les mêmes calques pendant un geste, pour les vues seulement (livelinks.cpp)
    struct LiveJob;
    bool hasLinks_ = false, hasShared_ = false, hasMasks_ = false, hasDepths_ = false; // cartes de Dispersion, propriétés liées, masques dynamiques, cartes de profondeur
    void noteLinks();
    bool wrapped_ = false; // le geste déplace des calques en les faisant revenir par le bord opposé
    bool liveAsked_ = false, liveAgain_ = false, liveTransforms_ = false;
    int liveRuns_ = 0;
    std::shared_ptr<LiveJob> liveJob_; // un à la fois ; les changements reçus entre-temps font un seul calcul de plus
    std::shared_ptr<img::LiveLinks> liveLinks_; // dans livePool_ seulement
    img::LiveLinkList live_; // d'abord les réglages liés, montrés sans attendre un calcul
    void showSettings(img::LiveLinkList settings);
    std::vector<img::Rect> liveAreas_; // où l'image n'est pas celle du document
    QThreadPool livePool_;
    QTimer liveRest_; // entre deux calculs
    void startLive();
    void liveDone(const std::shared_ptr<LiveJob>& job);
    void stopLive(); // sans attendre
    void dropLive();
    void keepLinks(const img::Document& before, const img::Document& made);
    void launchLate(std::unique_ptr<Late> late);
    std::unique_ptr<Late> late_;
    bool later_ = false, stopped_ = false;
    void showSmartFilters(int i, const img::Layer& made); // ce rendu à la place du calque
    bool startLate(std::unique_ptr<Late> late); // faux : à calculer sur place
    std::optional<img::Layer> resolvedForLate(img::Layer l) const;
    void keepSmartFilter(const QString& label, int replace, const std::vector<std::string>& values);
    bool smartFilterPreview(const Filter& filter, const std::optional<img::Displacement>& displacement = {});
    img::Layer smartLayerBefore() const; // l'objet actif sans l'aperçu
    // Le rendu de l'objet l avec ce filtre ; la fonction ne lit plus la session
    std::function<img::Layer()> smartRender(img::Layer l, const Filter& filter, const std::optional<img::Displacement>& displacement) const;
    bool endSmartPreview(bool keep, const QString& label);
    // workChosen : ce que workChosen() disait avant. area : où l'image a changé ; sans elle, partout
    void afterRestore(QSize before, std::optional<bool> workChosen = {}, std::optional<QRect> area = {}, bool quickPlaced = false, bool selectionOnly = false);
    void stepHistory(const std::function<bool()>& step, bool keepWorkChosen = true, bool command = false, bool jump = false); // un pas dans l'historique, puis afterRestore ; command : Annuler ou Rétablir du menu Édition
    std::optional<bool> workChosen() const; // le tracé de travail est choisi, ou rien ne l'est ; vide : aucun, ou un autre l'est
    bool legacyUndo_ = false;
    // Annuler ou Rétablir du menu Édition est le dernier changement de l'historique : pas de dernier état à reprendre (PhotoCraft #29663)
    bool undoOrRedoLast_ = false;
    void moveBack(bool command);
    void moveForward(bool command);
    bool fadeBlocked_ = false; // Purge ou changement de visibilité de la cible hors historique
    void geometryChanged(QSize before, const QString& label, bool whole = false); // whole : le document entier, chaque calque a son résultat
    void setModified(bool m);
    void pasteIntoTarget(const QImage& rgba, const PastePlacement& placement, int into, const img::PixelClip* exact, const QString& label);
    void pasteIntoColors(const QImage& rgba, const PastePlacement& placement, int into, const img::PixelClip* exact, const QString& label);
    void selectPasted(const std::vector<uint8_t>& pasted);
    void setSelection(img::Mask mask, const QString& label);
    void makeSelection(img::Mask mask, const QString& label); // setSelection, d'un outil, d'une couche ou d'un tracé
    void applyLoadedSelection(img::Mask source, img::Mask::Op op, const QString& label);
    // Une couleur ou un motif sur la cible. Un ton direct garde de l'encre : le motif et les modes de fusion se posent sur son ton
    // (PhotoCraft #28466)
    img::Rect fillTarget(img::Plane& target, const std::function<img::Rect(const img::Rect&)>& paint, const img::Mask& area);
    img::Rect fillTarget(img::Plane& target, const img::ToolColor& color, const img::Mask& area, const img::FillOptions& options);
    bool painted(const img::Rect& changed, const QString& label, img::History::Change change = img::History::Change::PixelEdit);
    bool changeTarget(const Filter& filter, const QString& label);
    struct FadeSource {
        int step;
        const img::Plane *before, *after; // dans l'historique, pour la durée de l'aperçu
    };
    std::optional<FadeSource> fadeSource() const;

    friend class ScratchDisk; // ses anciens états passent sur le disque
    img::Document doc_;
    std::optional<img::Path> hiddenWork_; // tracé de travail caché, tel qu'il était
    std::optional<int> editsWork_;        // les outils modifient le tracé de travail, tant que ce tracé-ci reste choisi
    bool editsLayer_ = false;             // de même pour la forme du calque actif, un tracé enregistré restant choisi
    bool drawsWork_ = false;              // la Plume est en train de le dessiner
    struct TypePath {
        uint64_t uid = 0; // calque ; 0 : à relire
        img::TextShape shape;
        std::array<double, 6> m{};
        img::Path path;
    };
    TypePath typePath_;
    bool layerPathChosen_ = false;        // la forme du calque actif est choisie dans le panneau Tracés, pas seulement montrée
    struct {
        uint64_t layer = 0;
        size_t count = 0;
        GradientStop stop;
    } gradientSelection_;
    img::History history_;
    struct HistoryLoad {
        std::thread thread;
        std::atomic<bool> cancel = false;
        std::promise<void> ended;
        bool awaited = false; // par une boîte, déjà
        img::StoredHistory history;
        QString error;
    };
    std::unique_ptr<HistoryLoad> historyLoad_;
    struct HealQueue;
    std::unique_ptr<HealQueue> heals_;
    void finishHeals();
    void finishHistory();
    void watchGestures(); // tant que l'un ou l'autre est en cours
    QString path_, untitled_;
    bool fresh_ = true; // aucun état depuis l'ouverture : l'instantané d'ouverture prend encore le nom du document
    std::optional<img::DocumentColor> converting_;
    std::optional<uint64_t> saveSnapshot_; // instantané du dernier enregistrement (Options d'historique)
    uint64_t saveSnapshotStateId_ = 0;
    struct Placement {
        img::Document before;
        QString label;
        bool editingMask;
        StagedCopy copy = StagedCopy::None;
        int counter = 0; // les noms « Calque N » d'avant
        QString file = {}; // l'image importée, pour l'étape d'une action
        bool linked = false;
    };
    std::optional<Placement> placement_;
    QList<PendingPlace> pendingPlaces_; // les chemins attendent leur tour dans le document destinataire
    LinkedFiles linkedFiles_;
    QPointer<Session> smartParent_;
    uint64_t smartContentsId_ = 0;
    bool modified_ = false;
    uint64_t revision_ = 1;
    bool fileReplaced_ = false;
    std::optional<std::pair<qint64, QDateTime>> fileStamp_; // taille et date de path_ à la dernière lecture ou écriture
    int layerCounter_ = 0;
    std::optional<uint64_t> frameBoth_; // le cadre et son contenu partagent une seule ligne dans Calques
    bool editingMask_ = false;
    uint64_t iconTarget_ = 0;  // le calque d'adjustmentIconChosen(), jusqu'au prochain choix de cible
    uint64_t channelMask_ = 0; // calque dont le masque a été choisi dans le panneau Couches
    uint64_t contentsShown_ = 0;    // le calque de vectorMaskShown()
    img::LayerMask* maskAt(img::Layer* layer, int k); // k = -1 : le masque choisi du calque actif, le premier d'un autre
    bool changeMasks(const std::function<void(img::LayerMask& list, int chosen)>& change, const QString& label);
    uint64_t vectorMaskTarget_ = 0; // le calque dont le masque vectoriel est visé ; 0 : aucun
    // Noms donnés par l'utilisateur aux calques de texte, même égaux au texte : ils restent (PhotoCraft #26495)
    std::vector<uint64_t> clickedLayers_; // toggleLayerSelected : les calques choisis, dans l'ordre des clics
    bool clicksHold(const std::vector<int>& picked) const;
    std::map<uint64_t, std::string> typedNames_;
    // Graine reçue par un calque Grain à sa première modification : l'aperçu et la validation donnent le même motif, et une
    // autre ouverture du fichier un autre
    std::map<uint64_t, int> firstGrainSeeds_;
    void noteTypedName(const img::Layer& l) { if (l.text) typedNames_[l.uid] = l.name; }
    bool nameFollowsText(const img::Layer& l) const;
    uint64_t provisionalText_ = 0; // calque dont le nom « Calque N » attend la fin de la saisie
    int insertChannel(img::AlphaChannel channel, bool inkFirst = false); // inkFirst : avant les couches alpha ; toujours avant la couche temporaire du mode Masque
    img::ChannelId quickMaskInk_{}; // encre ciblée avant le mode Masque
    // Cibler une couche alpha a masqué l'œil du mode Masque : il revient quand elle n'est plus la cible. Masqué à la main, il
    // le reste (PhotoCraft #28367)
    bool quickHiddenByAlpha_ = false;
    int quickRow() const; // le rang de la couche du mode Masque, -1 sans elle
    void addSymmetryPath(const QString& type, img::Path path, std::optional<img::SymmetryMode> mode, std::optional<img::SymmetryCurve> curve = {});
    void leaveAlphaTarget();
    img::Document opened_;
    bool activeLayerOnly_ = false;
    std::optional<std::array<double, 9>> savedFrom_;
    QSize savedSize_;
    img::Document::OpenedSize savedOpenedSize_;
    int alphaTarget_ = -1;     // couche alpha ciblée (panneau Couches)
    bool inkPass_ = false;     // eachInk en cours : ses états attendent la dernière encre
    std::optional<std::pair<QString, img::History::Change>> inkStep_;
    int jointAlpha_ = -1;      // celle ciblée avec les couleurs : à lire par jointAlpha()
    bool fillInks(const std::optional<img::ToolColor>& color, img::FillOptions o, const QString& label, const img::Mask& where,
                  const std::function<img::Rect(img::Plane&, const img::FillOptions&)>& pattern);
    bool canJoinColors(int k) const;
    bool canExtendTarget(int c) const;
    void extendTarget(int c);
    static constexpr uint8_t kAllColors = 0xff; // quel que soit le nombre de couches du mode
    uint8_t colorTarget_ = kAllColors; // couches de couleur ciblées
    // Les couches ciblées et montrées, qui ne sont pas un état de l'historique : un changement de mode remplace les couches de
    // couleur, celle qui était ciblée laisse la place à la composite et toutes se montrent ; une couche alpha reste la
    // cible, seule si elle l'était. Annuler rend la vue d'avant (PhotoCraft #29067)
    struct ChannelView {
        int alpha = -1;
        uint8_t color = kAllColors;
        std::array<bool, 4> shown{};
        std::vector<bool> alphas;
        bool hidden = false; // aucune couche de couleur montrée
        bool quickByAlpha = false; // quickHiddenByAlpha_
        bool mask = false; // le masque de fusion était la cible (PhotoCraft #27478)
        bool maskAlone = false; // et se montrait seul
        img::ChannelId ink{}; // quickMaskInk_
    };
    struct ModeView {
        uint64_t from = 0, to = 0; // états de l'historique, avant et après
        std::optional<ChannelView> before; // sans vue, annuler n'y touche pas
        bool deletion = false; // rétabli, les couches de couleur sont actives (PhotoCraft #28363)
        std::optional<ChannelView> after = {}; // rétabli : Nouvelle couche et Opérations ciblent leur couche (PhotoCraft #29057, #29235)
        bool mask = false; // rétabli, le masque ajouté redevient la cible (PhotoCraft #31478)
        bool quick = false; // Multicouche, entrée ou sortie du mode Masque : rétablie, l'encre ciblée est retenue ou rendue (PhotoCraft #20748)
    };
    void keepView(uint64_t from, const ChannelView& view, bool deletion);
    void keepStepView(ModeView kept); // to est rempli ici
    void commitNewChannel(img::AlphaChannel channel, const QString& label);
    std::vector<ModeView> modeViews_;
    ChannelView channelView() const;
    void changeChannelMode(const ChannelView& before, img::ColorMode was);
    void followChannels(const std::vector<img::AlphaChannel>& was); // la cible suit sa couche, dont le rang a pu changer
    void replaceKeepingChannels(img::Document doc, const QString& label);
    std::vector<img::AlphaChannel> savedChannels_; // celles du fichier, sans leurs pixels
    void noteSavedChannels(const img::Document& doc);
    void noteSavedGeometry(const img::Document& doc);
    void targetColors(); // les couches de couleur sont la cible, sans changer ce qui est montré
    void fixChannelView(); // rien de montré : les couches de couleur reviennent (PhotoCraft)
    std::optional<std::pair<uint64_t, std::vector<std::pair<uint64_t, bool>>>> showOnly_; // calque montré seul, et l'affichage d'avant
    std::vector<std::pair<uint64_t, img::BlendMode>> blendBefore_; // calques d'un mode survolé, et leur mode
    img::Mask lastSelection_; // pour « Resélectionner »
    std::vector<QPoint> samplers_; // outil Échantillonnage de couleur (pixels du document)
    std::vector<int> samplerModes_;

    void carryUnderBox();
    void commitUnderBox(const QString& label, img::History::Change change = img::History::Change::Other);
    struct Floating {
        bool asPixels = false; // rien que des pixels ou un masque : un simple déplacement arrive sur des pixels entiers
        bool shape = false; // calque de forme : le tracé se transforme
        bool outline = false; // Transformer la sélection : seul le contour
        bool fixedMask = false; // le masque reste aux coordonnées du document pendant le déplacement des pixels
        bool maskOnly = false; // masque délié ciblé : il se transforme seul (PhotoCraft)
        int mask = 0;          // lequel, dans la liste du calque
        bool inPlace = false;  // un groupe dont le contenu se fond dans les calques de dessous : l'aperçu recompose la pile
        int path = -1;         // tracé du panneau Tracés transformé seul (Transformation libre du tracé)
        img::Path pathBefore;
        QString label;         // nom de l'étape d'un tracé transformé ; vide : le sien
        std::optional<img::Symmetry> symmetry; // Transformer la symétrie : celle d'avant ; pathBefore : ce que la boîte montre
        std::vector<std::pair<int, int>> knots; // Transformation manuelle des points : ceux qui suivent la boîte
        bool ofPath() const { return path != -1 || symmetry; } // kLayerPath compris : les points du calque actif
        int layer = 0;
        img::Layer original, source; // calque avant la transformation ; pixels transformés
        img::Mask selection;
        QImage image;
        QRect rect;
        QRect box;             // le cadre de la boîte quand l'image, sans les filtres dynamiques, a le sien ; vide : rect
        bool bare = false;     // source est l'objet dynamique sans ses filtres
        QString smartCommand;  // déformation d'un objet dynamique en filtre : sa commande, celui qu'on modifie, ses réglages
        int smartReplace = -1;
        std::vector<std::string> smartOpened;
        bool dropSelection = false;          // Transformer à nouveau avec l'arrière-plan : la sélection disparaît
        std::vector<int> members;            // groupe ou plusieurs calques : chacun se transforme
        std::vector<img::Layer> originals;   // ces calques avant la transformation
        // Ceux que selection limite (vide : aucun) : la partie qui bouge, le calque sans elle, et le cadre de la partie
        struct Part {
            img::Layer source, rest;
            img::Rect frame;
        };
        std::vector<std::optional<Part>> parts;
        QRect limits;                        // le cadre de ce que la sélection prend, autour duquel les symétries tournent
        std::vector<std::optional<img::Layer>> bares; // les objets dynamiques sans leurs filtres, pour l'aperçu
        const img::Layer* bareOf(size_t k) const { return k < bares.size() && bares[k] ? &*bares[k] : nullptr; }
        const Part* part(size_t k) const { return k < parts.size() && parts[k] ? &*parts[k] : nullptr; }
        QImage clipBase;                     // base d'écrêtage du calque, qui reste en place (vide : calque non écrêté)
        std::vector<QImage> clipped;         // calques écrêtés sur lui, qui restent en place
        // Déformation enregistrée rouverte, et les pixels à montrer : avec elle, puis sans elle dans le document ou
        // avant le placement
        struct Pixels {
            img::Layer source;
            QImage image;
            QRect rect;
        };
        std::optional<img::TextContent> typed; // le texte que montre l'aperçu, avec son style en cours
        bool typedTooLarge = false;            // trop grand pour être dessiné
        std::optional<img::ToolColor> hole; // ce que laisse une partie de l'arrière-plan : la couleur d'arrière-plan
        bool storedAsked = false;
        std::shared_ptr<const img::StoredWarp> stored;
        std::array<std::optional<Pixels>, 3> shown;
        int showing = 0;
    };
    // Une partie choisie de l'arrière-plan part sur la couleur d'arrière-plan et le laisse arrière-plan ; entier, il devient
    // un calque ordinaire (PhotoCraft #28099)
    bool staysBackground(const img::Layer& l, const Floating& f) const { return l.background && f.hole && !f.selection.empty(); }
    void endSmartWarp(Floating f, std::string value);
    void endBent(Floating f, bool moves, std::function<bool(img::Document&, img::Layer&, const Floating&)> bend, const QString& label);
    // Une transformation, dite par ses fonctions, qui ne lisent pas la session
    struct Bend {
        std::function<img::Layer(const img::Layer&)> pixels, maskPart; // des pixels ; la partie sélectionnée d'un masque
        std::function<void(img::LayerMask&)> mask;                     // un masque lié entier
        std::function<void(img::Layer&)> vector;                       // le masque vectoriel lié
        std::function<void(img::Layer&)> shape;                        // le tracé d'un calque de forme
        std::function<bool(img::Layer&)> smart;                        // un objet dynamique et ses masques liés ; faux : ce n'en est pas un
        std::function<void(img::Layer&, bool)> text;                   // le texte lui-même, qui garde ou non ses pixels ; vide : il reste
        std::function<img::Mask(const img::Mask&, int, int)> selection;
    };
    void bendPixels(Floating f, const QString& name, Bend bend);
    static void bendLayer(img::Layer& l, const Bend& bend, bool keepsText);
    void endTransformWhole(const Floating& f, const QString& name, Bend bend);
    void endTransformOutline(Floating f, const QString& label, Bend bend);
    void endTransformMask(Floating f, const QString& name, Bend bend);
    void endTransformMany(Floating f, const QString& name, Bend bend);
    void restoreMany(const Floating& f); // les calques d'avant
    void transformApart(const QString& name, QRect before, uint64_t uid, WholeWork work, std::function<void()> keep = {});
    void carryLinkedMasks(img::Layer& l, const img::Affine& m) const;
    void vacate(img::Layer& l, const Floating& f) const; // retire de l la partie qui se transforme
    void renderClipGroup(Floating& f) const;
    std::optional<img::Resample> drawnMethod() const; // avec quoi un objet dynamique se dessine à neuf
    bool indexedPixels() const; // Couleurs indexées : la table n'a pas les mélanges d'un lissage (PhotoCraft #27070)
    // La sélection qui prend les pixels d'une transformation. En Couleurs indexées, un pixel part entier s'il est au moins à
    // moitié sélectionné, et reste sinon.
    img::Mask liftingSelection(bool pixels = true) const;
    bool beginTransformMany(const std::vector<int>& members, bool whole, bool blank, bool bare);
    // Fin de la transformation d'un tracé seul : map (nul : annulée) passe sur ses points
    void endSymmetryTransform(const Floating& f, const std::function<void(img::Path&)>* map);
    void endPathTransform(const Floating& f, const std::function<void(img::Path&)>* map, const QString& label);
    std::optional<Floating> floating_;
    static img::Document contentAwareDocument(const img::Document& doc, const Floating& f, QRect dst, const QImage& scaled, img::Rgba8 background);
    // Le calque d'avant, passé par le maillage ou les plans, et la place de ce qui a bougé ; vide : rien ne bouge
    // follow : la sélection que couvrent les pixels déformés, quand une partie seule l'est
    static std::optional<img::Rect> bendPuppet(img::Layer& layer, const Floating& f, const img::PuppetWarp& w, img::Resample method, std::optional<img::Mask>* follow = nullptr);
    static std::optional<img::Rect> bendPerspective(img::Layer& layer, const Floating& f, const std::vector<img::PerspectivePlane>& planes, img::Resample method);
    static img::SmartFilter warpFilter(const Floating& f, std::string value);
    LiveGesture smartWarpGesture(std::string value) const;
    std::optional<img::GradientOptions> gradientOptions(const img::GradientOptions& options) const; // pour la cible ; vide : elle refuse
    static img::Document transformPreview(const img::Document& doc, const Floating& f, const img::Homography& h, img::Resample method, const img::Warp* warp, bool hardOutline);
    // La symétrie retirée par « Désactiver la symétrie », propre au document : le nom de son tracé, ou son calque
    struct LastSymmetry {
        std::string path;
        uint64_t layer = 0;
    };
    std::optional<LastSymmetry> lastSymmetry_;
    bool symmetryHidden_ = false;
    struct MovedPiece {
        img::LiftedPixels piece;
        img::Plane from; // la cible avant la coupe
        QPoint by;       // décalage total depuis la coupe
        bool copy = false;
        // Ce que le document doit être encore pour que la pièce flotte
        uint64_t state = 0, layer = 0;
        int channel = -1;
        bool gray = false;
        img::Plane placed;
        img::Mask selection;
    };
    std::optional<MovedPiece> movedPiece_;
    void keepFloating();
    bool resumed_ = false; // le déplacement en cours reprend movedPiece_
    bool liftCopies_ = false;
    std::optional<img::LiftedPixels> lifting_; // pixels sélectionnés en cours de déplacement
    void keepWholeOutline(img::Mask whole, QPoint origin, const img::Mask& shown);
    void forgetWholeOutline(const img::Mask& shown);
    struct WholeOutline {
        img::Mask whole;
        QPoint origin;
        img::Mask shown; // la part dans l'image, qui dit si elle est encore la sélection
    };
    std::vector<WholeOutline> wholeOutlines_; // les dernières, qu'Annuler peut rendre
    std::optional<WholeOutline> movingOutline_;
    std::optional<WholeOutline> wholeOutlineOf(const img::Mask& shown) const; // vide : rien ne dépasse de l'image
    QPoint liftedBy_;
    img::Plane liftedFrom_; // la cible avant le déplacement (rendue si rien n'a bougé)
    img::Mask liftedSelection_; // la sélection d'avant, reprise par un simple clic
    bool wrapMoves_ = false;
};
