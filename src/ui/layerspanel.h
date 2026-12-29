// Panneau « Calques », disposé comme celui de Photoshop : filtre, mode de fusion et opacité, verrous et
// fond, liste (œil à gauche, vignette du calque, vignette du masque de fusion, nom), boutons du bas. Ce qui
// n'est pas encore fait est grisé.
//
// Clics sur les vignettes, comme dans Photoshop : clic, la vignette devient la cible des outils ; Maj + clic
// sur le masque, l'active ou le désactive ; clic entre les deux, lie ou délie le masque ; Ctrl + clic, la
// sélection devient la transparence du calque ou le masque.
//
// Arrière-plan : nom en italique et cadenas ; un clic sur le cadenas ou un double-clic le change en calque.
//
// Groupes : triangle pour ouvrir ou fermer, contenu en retrait. Ctrl + clic sur une ligne l'ajoute à la
// sélection ou l'en retire, Maj + clic sélectionne une plage.
#pragma once

#include <QColor>
#include <QHash>
#include <QImage>
#include <QPointer>
#include <QSet>
#include <QVariant>
#include <QWidget>

#include "session.h"

#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace img {
class Document;
}

class QMouseEvent;
class QComboBox;
class QListWidget;
class QListWidgetItem;
class QSpinBox;
class QTimer;
class QToolButton;
class Session;
namespace img { class Document; }

class LayersPanel : public QWidget {
    Q_OBJECT
public:
    explicit LayersPanel(QWidget* parent = nullptr);
    static constexpr int kLeastWidth = 208; // largeur minimale de la colonne (PhotoCraft LAYERS_COLUMN_MIN)
    void typeOpacity(int percent, bool fill); // touches de chiffre de la vue
    void setSession(Session* session);
    void refresh() { rebuild(); } // état venu d'ailleurs (fichier lié disparu)
    // Menu du bouton « Créer un calque de remplissage ou de réglage » (fourni par la fenêtre)
    void setAdjustmentMenu(class QMenu* menu);
    QMenu* adjustmentMenu() const;
    // Menu du bouton « Ajouter un style de calque » (fx)
    void setStyleMenu(class QMenu* menu);
    // Calque › Renommer le calque… : le nom du calque actif passe en édition dans la liste
    void editActiveName();
    void nameNeighbour(bool down); // Tab dans le champ du nom

    // Ce qu'un clic sur une vignette demande (voir plus haut).
    enum class Click { LayerThumb, MaskThumb, VectorMaskThumb, VectorMaskProperties, MaskToggle, VectorMaskToggle, Link, VectorMaskLink, SelectPixels, SelectMask, SelectVectorMask, Expand, ExpandAll, Toggle, Range,
                       Unlock,      // clic sur le cadenas de l'arrière-plan : il devient « Calque 0 »
                       FromBackground, // double-clic sur l'arrière-plan : boîte « Nouveau calque »
                       EditAdjustment, // double-clic sur la vignette d'un calque de réglage
                       ToggleClip,     // Alt + clic sur la ligne : masque d'écrêtage, comme dans Photoshop
                       Style,          // double-clic hors du nom et des vignettes, ou sur un effet : Style de calque
                       FxExpand,       // triangle à côté de « fx » : liste des effets ouverte ou fermée
                       ColorMenu,      // clic droit sur l'œil : l'afficher ou le masquer, seul ou non, et sa couleur
                       ShowOnly,       // Alt + clic sur l'œil : ce calque seul, ou l'affichage d'avant
                       EditText,       // double-clic sur la vignette d'un calque de texte : saisie du texte
                       EditContents,   // double-clic sur la vignette d'un objet dynamique : Modifier le contenu
                       MaskAlone,      // Alt + clic sur la vignette du masque : le masque seul, en gris
                       MaskOverlay,    // Alt + Maj + clic : le masque en surimpression
                       FilterMask,     // clic sur la vignette du masque filtrant : il devient la cible
                       FilterMaskToggle, // Maj + clic : masque filtrant désactivé ou activé
                       SmartFilterEdit,  // double-clic sur un filtre dynamique : sa boîte
                       SmartFilterOptions, // double-clic sur son icône de réglages : Options de fusion
                       MaskRow, MaskRowToggle, MaskRowLink, SelectMaskRow, MaskRowAlone, MaskRowOverlay, // les mêmes sur la ligne d'un masque composé
                       Row };          // clic sur une ligne de filtre : le calque devient actif
    // Partie d'une ligne sous un clic droit : chacune a son menu, comme dans Photoshop
    enum class MenuPart { Layer, Thumbnail, Mask, VectorMask, Effects, Empty };
    // Couleurs du calque (Pas de couleur, Rouge…) ajoutées à un menu, pour les calques sélectionnés
    void addColorItems(QMenu* menu);
    void collapseAllGroups(); // « Réduire tous les groupes »
    // Options de filtrage › Afficher les filtres : la ligne du filtre des calques, gardée d'une session à l'autre
    void setFiltersShown(bool on);
    bool filtersShown() const;
    enum class ThumbnailSize { None, Small, Medium, Large };
    ThumbnailSize thumbnailSize() const { return thumbnailSize_; }
    bool clipThumbnails() const { return clipThumbnails_; }
    void setThumbnails(ThumbnailSize size, bool clip);
    void setPixelStretch(double stretch); // correction du format des pixels de la vue : les vignettes de pixels la suivent
    void editOptions();
    // Pendant un recadrage (hors mode classique), l'image et l'arrière-plan que le cadre donnera remplacent les calques
    // (PhotoCraft #17661). `background` : la couleur de sa ligne, s'il y en a une
    void setCropPreview(bool on, const QImage& image = {}, const std::optional<QColor>& background = {});
    bool cropPreview() const { return cropPreview_; }
    // Une boîte de Transformation manuelle ouverte retient les lignes et une partie de l'en-tête (Session::headerHold)
    std::function<bool()> boxChanged; // la boîte a bougé, hors de l'Échelle basée sur le contenu
    void transformMoved();
    std::function<bool()> endBox; // applique la transformation ouverte ; faux si elle reste
    // L'appui sur une ligne de cet aperçu a validé le cadre : la ligne de calque qui a pris sa place reçoit le clic (PhotoCraft
    // #21144). Faux ailleurs
    bool clickPastCrop(QObject* target, const QMouseEvent* press);
    void collapseEffects(const img::Document& doc); // un fichier s'ouvre avec ses listes d'effets et de filtres fermées

    // Filtre de la liste, comme Photoshop : Type (boutons), Nom, Effet, Mode, Attribut, Couleur, Objet dynamique,
    // Sélectionné, Plan de travail, Groupe ; l'interrupteur à droite active ou désactive le filtrage
    enum class Filter { Kind, Name, Effect, Mode, Attribute, Color, SmartObject, Selected, Artboard, Group };
    void setFilter(Filter f);
    Filter filter() const;
    void setFilterOn(bool on);
    bool filtering() const; // un filtre agit sur la liste
    std::vector<int> listedLayers() const { return visibleLayers(); } // les calques qui ont une ligne, du haut vers le bas
    void deselectHidden(); // après un changement du filtre dans la barre
    // Clic dans l'image : les calques que le filtre ne liste pas sont désélectionnés aussitôt ; vrai s'il ne reste rien
    bool refuseHiddenPick();
    // Fait défiler jusqu'à la ligne du calque actif ; ses groupes fermés s'ouvrent d'abord si openGroups. Rend la ligne montrée
    QListWidgetItem* revealActive(bool openGroups);
    void findLayers();      // Sélection › Rechercher les calques : filtre Nom, le champ prend la saisie
    void toggleIsolate();   // Sélection › Isoler les calques : activer ou couper le filtre Sélectionné
    bool isolating() const { return filter() == Filter::Selected && filterOn_; }
    enum class Step { Above, Below, Top, Bottom };
    void navigate(Step step, bool add = false);
    class QLineEdit* nameFilter() const { return nameFilter_; }
    QToolButton* kindButton(int k) const { return kindButtons_[k]; } // pixels, réglage, texte, forme, objet dynamique
    QToolButton* smartButton(int k) const { return smartButtons_[k]; } // filtre Objet dynamique
    QComboBox* filterValue(Filter f) const; // liste de l'effet, du mode, de l'attribut ou de la couleur
    int rowCount() const;
    void fillNameClicked(int layer); // clic simple sur le nom d'un calque de dégradé
    void setRollover(int layer); // calque survolé dans la vue : sa ligne est teintée (−1 : aucun)
    static inline QColor rolloverColor{74, 132, 255}; // Limites du calque au survol › Couleur du panneau
    bool rolloverTinted(int row) const;

    // Suite du dépôt d'un calque sur « Créer un calque », « Créer un groupe » ou « Supprimer le calque »
    void droppedOnButton(int row, const QString& button, bool alt);
    void droppedMaskOnTrash(bool alt);
    void droppedVectorMaskOnTrash(bool alt); // le masque vectoriel du calque actif, après « Supprimer le masque vectoriel ? »
    // Effets et filtres dynamiques glissés, de code −2 (tous les effets), −3 (tous les filtres), −10 − k (filtre k) ou un effet :
    // le repère, vide si rien ne s'y pose, et le dépôt
    QRect fxDropMark(uint64_t uid, int code, QPoint pos) const { return fxDrop(uid, code, pos).mark; }
    bool dropFx(uint64_t uid, int code, QPoint pos, bool copy);
    bool droppedFxOnTrash(uint64_t uid, int code);
    bool deletePickedFilter(); // la ligne choisie parmi les filtres dynamiques, ou tous ; faux sans une telle ligne
    void toggleFxList(uint64_t uid);
    void maskReleased(uint64_t uid);
    bool dropMask(int from, int to, bool vector, bool copy); // avec la question quand un masque ou un tracé est déjà là
    QRect previewDrop(int row, QPoint pos, bool copy);
    void clearDropPreview();
    bool dropLayers(int row, QPoint pos, bool copy); // dans la liste, y compris à la même place avec un autre retrait

protected:
    void resizeEvent(QResizeEvent* event) override;
    bool holdsPress(QObject* watched, QEvent* event);
    bool eventFilter(QObject* watched, QEvent* event) override; // calques déposés sur les boutons du bas, pointeur sorti de la liste

signals:
    void isolationChanged(bool on);
    void escapePressed(); // Échap dans la liste, pour le canevas
    void deletePressed(); // Suppr ou Retour arrière dans la liste, de même
    void thumbnailClicked(int layer, bool mask); // vignette du calque ou de son masque
    void propertiesRequested(); // double-clic sur le masque vectoriel
    void layerHovered(int layer); // −1 : le pointeur a quitté la liste
    void artboardLockClicked();
    void artboardRowClicked(); // un plan de travail choisi seul par un clic sur sa ligne
    void fieldLeft();          // Entrée ou Échap dans Opacité ou Fond
    void editAdjustment(int layer); // Propriétés du calque de réglage
    void duplicateDialogRequested(); // Alt + dépôt d'un calque sur « Créer un calque »
    void newLayerDialog();          // Alt + clic sur « Créer un calque »
    void newGroupDialog(bool fromLayers); // Alt + clic sur « Créer un groupe »
    void blankVideoEmpty(); // Ctrl + clic sur la vignette d'un calque vidéo vide : aucun pixel à sélectionner
    void refused(const QString& why); // commande de calque impossible dans ce mode de couleurs
    void editStyle(int layer, int kind); // boîte Style de calque ; kind −1 : Options de fusion
    void editTextRequested(int layer);   // double-clic sur la vignette d'un calque de texte
    void editContentsRequested(int layer); // double-clic sur la vignette d'un objet dynamique
    void editSmartFilterRequested(int layer, int index);    // double-clic sur un filtre dynamique
    void smartFilterOptionsRequested(int layer, int index); // double-clic sur son icône : Options de fusion
    void contextMenuRequested(int layer, LayersPanel::MenuPart part, QPoint globalPos); // layer −1 : hors des lignes

private:
    static int thumbnailSide(ThumbnailSize size);
    void rebuild();
    bool filterDeselects() const; // les filtres Sélectionné et Plan de travail gardent la sélection
    std::vector<int> hiddenSelected() const; // calques sélectionnés que le filtre ne liste pas
    void settleHidden(); // une commande a rendu actif un calque non listé, ou en a retiré un de la liste
    QSet<uint64_t> settledHidden_; // ceux que la dernière lecture a laissés sélectionnés
    QVariantList settledFilter_;
    void updateThumbnails();
    int layerIndexOfRow(int row) const; // la liste montre le calque du haut en premier
    static void recordFilterEye(const img::Document& doc, int layer, int filter, bool on);
    std::vector<int> visibleLayers(bool applyFilter = true) const; // du haut vers le bas
    struct DropTarget {
        int ref = -1;
        bool into = false;
        int depth = 0;
        QRect mark; // cadre du groupe ou trait à la profondeur visée
    };
    DropTarget dropTarget(QPoint pos) const;
    void dropped(int start, int toRow);     // une ligne glissée ailleurs dans la liste
    void clicked(int row, Click what, Qt::KeyboardModifiers mods = {});
    void targetComposite(bool same);
    void updateLoadCursor(std::optional<QPoint> pos, Qt::KeyboardModifiers mods); // pos vide : le pointeur a quitté la liste
    int clipLineRow(QPoint pos) const; // la ligne du calque posé sur la ligne entre deux calques qu'Alt + clic écrête ou libère ; −1 ailleurs
    QPoint hoverAt_;
    std::unique_ptr<QObject> modifierWatch_; // Alt, Ctrl et Maj changent le pointeur sans que la souris bouge
    void deleteTarget();
    void toggleVisible(int layer);
    void target(int layer);

    QPointer<Session> session_;
    QMenu* menu_ = nullptr; // menu des couleurs ouvert
    int fieldBefore_ = 100;  // Opacité ou Fond à l'arrivée du clavier
    QToolButton* link_ = nullptr; // « Lier les calques »
public:
    void refreshThumbnails() { updateThumbnails(); } // l'écran a changé, pas les pixels
    int colorChoice_ = -1; // pour les tests : choix du menu des couleurs sans l'ouvrir
    int menuChoice_ = -1;  // pour les tests : choix du menu des filtres dynamiques sans l'ouvrir
    void openSmartFilterMenu(int layer, int code) { smartFilterMenu(layer, code, {}); }
private:
    QComboBox* blend_;
    QWidget* blendPopup_ = nullptr; // la fenêtre de sa liste
    QSpinBox* opacity_;
    QSpinBox* fill_ = nullptr; // opacité de fond
    QListWidget* list_;
public:
    static constexpr const char* kLayersMime = "application/x-imagine-layers"; // calques glissés hors du panneau
private:
    QWidget *header_, *footer_, *filterRow_;
    class QListWidget* cropRows_ = nullptr;
    bool cropPreview_ = false;
    Session::HeaderHold hold_;
    std::unique_ptr<img::Document> resting_; // les calques d'avant la boîte ouverte
    void readBox();
    const img::Document& shownDoc() const;
    void stackHeader();
    // Les lignes de l'en-tête, et celles qui en reçoivent la fin dans une colonne étroite (vides sinon)
    class QHBoxLayout *filterLine_ = nullptr, *filterMore_ = nullptr, *blendLine_ = nullptr, *blendMore_ = nullptr, *lockLine_ = nullptr,
                      *fillMore_ = nullptr, *footLine_ = nullptr;
    class QLabel *opacityLabel_ = nullptr, *lockLabel_ = nullptr, *fillLabel_ = nullptr;
    int footGap_ = 0;
    std::function<void()> stopEyes_;
    void keepTyped();
    QTimer* opacityCommit_;
    bool levelTyped_ = false; // la valeur attendue vient du champ en saisie, pas d'un glissement
    QTimer* fillCommit_ = nullptr; // valide le réglage d'opacité une fois qu'il ne bouge plus
    QToolButton* locks_[5] = {}; // transparence, image, position, imbrication automatique, tout
    QToolButton* addMask_ = nullptr;
    QToolButton* addAdjustment_ = nullptr;
    std::vector<int> rows_;      // index du calque de chaque ligne
    int rollover_ = -1;          // calque survolé dans la vue
    // −1 : ligne du calque ; −2 : « Effets » ; −3 : « Filtres dynamiques » ; −10 − k : filtre dynamique k ; sinon
    // index de l'effet dans le style
    std::vector<int> effects_;
    std::optional<std::pair<uint64_t, int>> filterPick_; // la ligne de filtre dynamique choisie seule : son calque, et son code dans effects_
    int pickedFilterRow() const; // -1 : aucune, ou elle n'est plus montrée
    void pickFilter(std::optional<std::pair<uint64_t, int>> pick);
    void smartFilterMenu(int layer, int code, QPoint globalPos); // clic droit sur une ligne de filtre dynamique
    QVariantList filterState() const; // chaque document garde son filtre (PhotoCraft #11554)
    void setFilterState(const QVariantList& state); // vide : Type, rien d'activé
    // Ce que le filtre Sélectionné retient d'un document
    struct Isolation {
        QSet<uint64_t> listed;  // identifiants des calques choisis à l'activation du filtre, et de ceux créés depuis
        QSet<uint64_t> removed; // ceux que le document n'a plus : une annulation qui en ramène un le liste de nouveau
        QSet<uint64_t> known;   // les calques du document à la dernière lecture
        QSet<uint64_t> pending; // apparus sans nouvelle étape d'historique (geste en cours)
        uint64_t top = 0, state = 0; // la plus récente étape d'historique vue, et l'étape courante d'alors
    };
    struct SessionFilter {
        QVariantList criteria;
        Isolation isolation;
        int scroll = 0;
    };
    QHash<const QObject*, SessionFilter> filterStates_;
    struct FxDrop {
        int layer = -1;  // le calque d'arrivée
        int filter = -1; // le nouveau rang du filtre dans sa propre pile
        QRect mark;
    };
    FxDrop fxDrop(uint64_t uid, int code, QPoint pos) const;
    QSet<uint64_t> fxClosed_; // calques dont la liste des effets est fermée (uid)
    QToolButton* fx_ = nullptr;
    bool listsClosedContents() const;
    std::vector<bool> filterMatches() const; // indépendamment de l'ouverture des groupes
    bool passes(int layer) const; // critères individuels
    QComboBox* filterKind_ = nullptr;
    class QStackedWidget* filterPages_ = nullptr;
    QToolButton* kindButtons_[5] = {};
    QToolButton* smartButtons_[5] = {}; // liés à jour, liés modifiés, liés manquants, incorporés, bibliothèques
    class QLineEdit* nameFilter_ = nullptr;
    QComboBox *effectFilter_ = nullptr, *modeFilter_ = nullptr, *attributeFilter_ = nullptr, *colorFilter_ = nullptr;
    QToolButton* filterSwitch_ = nullptr;
    bool previewReorder_ = true;
    bool maskBadges_ = false;
    double pixelStretch_ = 1;
    ThumbnailSize thumbnailSize_ = ThumbnailSize::Small;
    bool clipThumbnails_ = false;
    bool filterOn_ = true;
    void captureIsolation();
    void followIsolation(); // les calques créés ou revenus depuis la dernière lecture
    Isolation isolation_;
};
