// Barre d'options, sous les menus : les réglages de l'outil actif, dans l'ordre de Photoshop.
// Les réglages qui ne sont pas encore faits sont présents mais grisés.
#pragma once

#include "toolstate.h"
#include "core/document.h"

#include <QToolBar>

#include <functional>
#include <optional>
#include <vector>

class QCheckBox;
class QHBoxLayout;
class QLabel;
class QLineEdit;
class QPushButton;
class QRadioButton;
class QButtonGroup;
class QComboBox;
class QFontComboBox;
class QDoubleSpinBox;
class QSlider;
class QSpinBox;
class QStackedWidget;
class QToolButton;
class GradientPicker;
class GradientPickerBox;
class Session;

// Icône d'un style de dégradé (noir vers blanc), celle des boutons de la barre d'options
QIcon gradientStyleIcon(img::GradientType type, QSize size);
QIcon artboardBackgroundIcon(const img::Artboard& shown);

// Les champs ont la largeur de PhotoCraft, élargie quand la police du système y couperait la plus longue de leurs valeurs
void widenFields(QWidget* page);

class OptionsBar : public QToolBar {
    Q_OBJECT
public:
    // La liste des paramètres prédéfinis et Redresser du recadrage (la barre des tâches du recadrage les reprend)
    QComboBox* cropPresetCombo() const { return cropPreset_; }
    QToolButton* cropStraightenButton() const { return cropStraighten_; }
    void chooseCropPreset(int index) { cropPresetChosen(index); }
    explicit OptionsBar(ToolState* tools, QWidget* parent = nullptr);

    // À appeler quand l'outil ou ses réglages changent ailleurs (barre d'outils, raccourcis).
    void setObjectPreviewKey(const QString& key);
    void setGripEnabled(bool on) { grip_->setEnabled(on); } // la poignée qui détache la barre (PhotoCraft #19792)
    void setViewAngle(double degrees); // angle de l'affichage du document actif
    // Textes de la Règle, dans l'ordre X, Y, L, H, A, L1, L2 ; vide : aucune ligne
    void setRuler(const QStringList& values, bool clearable, bool straightens);
    bool rulerUsesScale() const;
    void refresh();
    void enableTextButtons(bool warp, bool orientation); // Texte déformé et orientation, dans les pages des outils Texte
    void setNarrow(bool on); // « Activer la barre d'options étroite »
    void setRulerUnit(int unit); // X et Y de la transformation s'y montrent
    void lend(std::optional<Tool> shown); // montre la page d'un autre outil le temps d'une boîte ; vide : celle de l'outil en main
    void showShiftAdds(bool on); // Maj tenue sur l'image : Ajouter paraît choisi
    // Touche de mode de fusion de l'outil actif, dans son propre menu : un pas (1 ou -1), ou 0 et ce mode
    void pickBlendMode(int step, img::BlendMode mode);
    void loadMixer(bool clean); // Charger ou Nettoyer la forme du Pinceau mélangeur
    void askResetTools();      // tous, après confirmation
    void resetTools(bool all); // réglages de départ de l'outil actif, ou de tous les outils
    // L et H des outils de forme : la taille du calque de forme actif (vide : aucun, les champs sont grisés)
    void setHasSelection(bool has);
    void setPerspectivePending(bool on); // Recadrage de perspective : Annuler et Valider, le temps d'un cadre
    void setCropPending(bool ends, bool edited); // ends : Annuler et Valider se montrent ; edited : Réinitialiser a un cadre à défaire
    // line : la longueur et l'épaisseur d'un trait dynamique, à deux décimales et sans lien (PhotoCraft #13250, #19754)
    void setShapeSize(std::optional<QSizeF> size, bool line = false, bool pathEdited = true); // pathEdited : le tracé de la forme est visé
    enum class StrokeChange { Color, Width, Style };
private:
    void narrowButtons();
    bool narrow_ = false;
    void pathOptionsRows(class QFormLayout* form); // Options de tracé : épaisseur et couleur
public:
    static std::vector<std::pair<QString, QColor>> pathColors(); // couleurs nommées des tracés, « Par défaut » en tête
private:
    void pathAlignButtons(class QHBoxLayout* l);   // Alignement et Disposition des tracés
public:
    void setPenDraftSize(std::optional<QSizeF> size); // la forme qu'une plume dessine : L et H la montrent (PhotoCraft #12907)
private:
    std::optional<QSizeF> penDraft_;
    struct ShapePage;
    void showShapeSize(const ShapePage& p);
    void shapeAppearanceRow(ShapePage& page);       // Fond, Contour, L et H (formes et plumes en mode Forme)
    void refreshShapeAppearance(const ShapePage& p); // leurs valeurs d'après les réglages
public:
    // La cible des outils (calque, arrière-plan, masque) : grise les modes de peinture qu'elle ne peut pas prendre.
    void setDocumentTarget(Session* session);
    // Une couche alpha ou le mode Masque ciblé : les outils de forme y peignent, et leur mode Forme se lit « Pixels »
    bool shapeIntoChannel() const { return intoChannel_; }
    void setPaintTarget(bool transparency, bool colour, const std::vector<img::BlendMode>& greyedGradient = {}, bool indexed = false);
    // Dégradé : forced, un calque Dégradé choisi, retouché en mode Dégradé quel que soit le choix (case Mode grisée) ;
    // maskControls, un masque de fusion ciblé (Mode et Opacité restent montrés en mode Dégradé, PhotoCraft bar.rs)
    void setGradientTarget(bool forced, bool maskControls, bool fillChosen);
    void popupGradientPreset(QPoint globalPos);
    void focusToolOpacity(); // Pinceau et Pinceau de sélection
    void addAdjustmentBrushControls(class CommandTaskBar* bar, bool masked); // masked : un calque de réglage masqué est actif
    // « Effacer de l'historique » grisé (coche gardée) quand l'état source n'a pas le calque actif (PhotoCraft #17692)
    void setEraseHistoryAvailable(bool available, bool showsChoice);
    void setRemoveWaiting(bool waiting);
    void showCompareView(int view, bool splits);
    // Les trois vues, ici et dans la barre des tâches ; sans vues divisées, les deux premières sont grisées (PhotoCraft #28254)
    static void fillCompareViews(QComboBox* list, int view, bool splits);
    void setComparing(bool on); // Comparer avec l'original : Zoom, Main et Fermer la comparaison remplacent la barre
    void setContentMoveBox(bool up); // Déplacement basé sur le contenu : boîte de Transformer en cas de dépôt posée

public:
    void showNote(const img::Note* note); // outil Annotation : la note choisie, ou nullptr
    void pickNoteColor(const QColor& color);
    void setNotesPanelVisible(bool visible);
    void setPathReady(bool ready); // un tracé à convertir : boutons Créer des outils de forme
    void setCloneSourceVisible(bool visible); // boutons du Tampon de duplication et du Correcteur
    std::function<std::optional<img::Symmetry>()> symmetryInForce; // la symétrie de peinture du document actif
    std::function<bool()> symmetryHidden; // « Masquer la symétrie » choisie dans le document actif
    std::function<std::pair<bool, bool>()> symmetrySources; // « Dernière symétrie utilisée » et « Tracé sélectionné » : possibles ?
    std::function<std::pair<QSize, double>()> cropDocument; // taille et résolution du document actif
    void setCropState(bool background, const QString& contentAwareRefusal, bool selectionFrame, bool deleteForced, bool upright = false);
    std::function<bool()> componentsChosen; // outil Sélection de tracé : des composants sont-ils choisis ?
    void showCount(const img::Document* doc); // outil Comptage : groupes et nombre du document actif

    QToolButton* searchButton() const { return search_; }
    QToolButton* workspaceButton() const { return workspaces_; } // MainWindow remplit son menu

protected:
    bool event(QEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

signals:
    void gripDragged(QPoint global, QPoint held, bool dropped); // held : la prise, dans la barre
    void compareToolChosen(Tool tool);
    void compareClosed();
    void compareViewChosen(int view); // CanvasWidget::CompareView
    void allToolsReset();
    void homeRequested();
    void searchRequested();
    void mixerCommand(const QString& id); // Charger ou Nettoyer la forme : la commande qui s'enregistre dans une action
    void familyHovered(const QString& family);
    void shapeColorTried(bool stroke, const QColor& color); // de même, le fond ou le contour de la forme
    void textColorTried(const QColor& color); // sélecteur de couleurs du texte ouvert ; invalide : l'essai finit
    void toolLetterTyped(char key, bool shift); // une lettre d'outil tapée dans Adoucissement ou dans le sélecteur d'outils prédéfinis
    void brushSettingsToggled(); // bouton du panneau Paramètres de forme
    void removeAnswered(bool apply); // outil Retirer : ✓ ou ⊘ pour les traits en attente
    void contentMoveAnswered(bool apply); // Déplacement basé sur le contenu : ✓ ou ⊘ pour la boîte de Transformer en cas de dépôt
    void cloneSourceToggled();   // bouton du panneau Source de duplication
    void toolPresetChosen(int index);  // sélecteur d'outils prédéfinis : outil numéro index de ToolPresetLibrary
    void toolPresetManagerRequested(); // « Gestionnaire des paramètres prédéfinis… » du sélecteur
    void toolPresetCreateRequested();  // « Créer un outil prédéfini »
    void brushPresetChosen(int index); // sélecteur de formes prédéfinies : forme BrushLibrary::at(index)
    void recentBrushChosen(int index); // sa rangée des formes récentes : ToolState::recentBrushes
    void transformSymmetryRequested();
    void lastSymmetryRequested();
    void pathSymmetryRequested();
    void hideSymmetryRequested(); // masque l'axe, ou le montre à nouveau
    void symmetryRequested(int mode);  // menu Symétrie : un img::SymmetryMode, ou -1 pour la désactiver
    void mergeComponentsRequested(); // menu des opérations de tracé : Fusionner les composants de forme
    void changed();
    void adjustmentBrushRefreshed();
    void adjustmentLayerRequested(int entry); // « Ajouter un nouveau réglage »
    void artboardBackgroundChosen();
    void artboardSizeChosen(int width, int height, const QString& preset); // taille du plan choisi, ou du prochain ; preset : vide si elle est saisie
    void colorsChanged(); // couleurs de premier plan et d'arrière-plan posées par une option (Pinceau de réglage)
    void zoomActualRequested();
    void fitOnScreenRequested();
    void fillScreenRequested(); // « Plein écran » des outils Zoom et Main
    void cropCommitRequested();
    void cropCancelRequested();
    void canvasFocusRequested(); // une ligne choisie à la souris dans une liste : le clavier revient au canevas
    void cropRefitRequested();  // les proportions ou L x H x Résolution ont changé
    void cropSelectionRequested();
    void cropSwapRequested();
    void cropResetRequested();
    void pathSelectionRequested();        // « Créer : Sélection… » des plumes
    void pathMaskRequested();             // « Créer : Masque » : masque vectoriel d'après le tracé choisi
    // Alignement des tracés : group 0 Aligner (index : img::PathAlign), 1 Répartir (idem), 2 Répartir l'espacement
    // (0 horizontalement, 1 verticalement) ; Disposition des tracés : how 0 premier plan, 1 avancer, 2 reculer, 3 arrière
    void pathAlignRequested(int group, int index);
    void pathArrangeRequested(int how);
    void pathShapeRequested();            // « Créer : Forme » : calque de forme d'après le tracé choisi
    void shapeFillChanged(); // Aucune couleur ou Couleur… choisi pour le Fond (appliqué aussi au calque de forme actif)
    void shapeFillGradientRequested();
    void shapeStrokeChanged(StrokeChange change);
    void shapeAlignEdgesChanged(bool on);
    void shapeStrokePaintRequested(img::FillContent::Kind kind);
    void shapeSizeRequested(double width, double height); // L et H tapés : la taille du calque de forme actif
    // Outils Texte : réglages changés (au texte en cours ou au calque de texte actif), orientation, ✓ et annuler
    void textOptionsChanged();
    void textPanelsToggled(); // Caractère et Paragraphe
    void warpTextRequested(); // bouton « Créer un texte déformé »
    void objectRefreshRequested();
    void subjectRequested(); // « Sélectionner le sujet » (Sélection d'objet, Sélection rapide, Baguette magique)
    // « Sélectionner et masquer… » des outils de sélection : ouvre l'espace de travail même sans sélection (PhotoCraft #18178)
    void selectAndMaskRequested();
    // Outil Sélection de tranche : ordre (0 premier plan, 1 en avant, 2 en arrière, 3 arrière-plan), Promouvoir,
    // Diviser…, aligner ou répartir (0 à 11, voir Session::alignSlices), options de la tranche
    void sliceOrderRequested(int order);
    void slicePromoteRequested();
    void sliceDivideRequested();
    void sliceAlignRequested(int mode);
    void sliceOptionsRequested();
    void slicesFromGuidesRequested();
    // Outil Déplacement : aligner (0 à 5) et répartir (0 à 5) les calques choisis
    void alignRequested(int edge);
    void alignToChanged();
    void autoAlignRequested();
    void distributeRequested(int kind);
    void textOrientationRequested();
    void textCommitRequested();
    void textCancelRequested();
    void pathOpChosen(img::PathOp op);    // opération choisie (appliquée aussi aux sous-tracés choisis)
    void referencePointShown(bool on); // case « Afficher le point de référence »
    void transformEdited(); // une valeur de la transformation a été tapée dans la barre
    void transformCommitRequested();
    void warpToggleRequested();      // bouton « Passer du mode Transformation manuelle au mode Déformation »
    void warpGridRequested(int columns, int rows); // Grille : 1 × 1 par défaut
    void warpResetRequested();
    void warpPicked();               // choix fait dans la barre : Entrée revient au canevas, qui valide (PhotoCraft #27757)
    void warpEdited();               // style, valeurs ou fractionnement armé changés dans la barre
    // Déformation de la marionnette : options changées (dans ToolState::transform.puppet), boutons de la barre
    void puppetEdited();
    void puppetRemoveAllRequested();
    void puppetDepthRequested(int delta);
    void puppetRotationRequested(bool fixed, double degrees);
    // Déformation de perspective : mode Disposition (false) ou Déformation (true), redressement (0 vertical,
    // 1 horizontal, 2 les deux), Supprimer la déformation
    void perspectiveModeRequested(bool warping);
    void perspectiveStraightenRequested(int how);
    void perspectiveResetRequested();
    void transformCancelRequested();
    void straightenRequested(bool keepSize); // Règle : « Redresser le calque » (Alt : sans recadrer)
    void rulerClearRequested();
    void rulerScaleToggled();
    void usePatternRequested(); // Pièce : « Utiliser le motif »
    // Outil Comptage
    void countGroupChosen(int group);
    void countRenameRequested();
    void countVisibilityToggled();
    void countNewGroupRequested();
    void countDeleteGroupRequested();
    void countClearRequested();
    void countColorRequested();
    void countSizesEdited(int marker, int label);
    // Outil Annotation
    void notesClearAllRequested();
    void noteAuthorEdited(const QString& author); // pour la note choisie
    void noteColorEdited(const QColor& color);
    void notesPanelRequested();
    void viewAngleRequested(double degrees);
    void clearSamplersRequested(); // Échantillonnage de couleur : « Effacer tout » // Rotation de l'affichage : angle tapé, ou 0 (« Réinitialiser la vue »)

private:
    void placeEnd();
    QWidget* end_ = nullptr; // Rechercher et l'espace de travail, au bout de la barre
    QToolButton* search_ = nullptr;
    QToolButton* workspaces_ = nullptr;
    struct BrushPage {
        img::BrushSettings* settings = nullptr;
        QToolButton* preset = nullptr;
        QSlider *size = nullptr, *hardness = nullptr;
        QSpinBox *opacity = nullptr, *flow = nullptr;
        QToolButton* pressureSize = nullptr;
        QComboBox* mode = nullptr;       // pinceau et crayon
        QComboBox* eraserMode = nullptr; // gomme : pinceau, crayon, pavé
        QCheckBox* autoErase = nullptr;  // crayon
        bool showsHistory = true; // la case montre le choix enregistré
        QCheckBox* eraseHistory = nullptr; // gomme : « Effacer de l'historique »
        QCheckBox *aligned = nullptr, *impressionist = nullptr; // Tampon de motif
        QSpinBox *patternScale = nullptr, *patternAngle = nullptr;
        QComboBox* artStyle = nullptr;     // Forme d'historique artistique
        QSpinBox *artArea = nullptr, *artTolerance = nullptr;
        QWidget* widget = nullptr;
    };
    QWidget* brushPage(BrushPage& page, img::BrushSettings* settings, Tool tool);
    QToolButton* brushSettingsButton(); // ouvre ou referme le panneau Paramètres de forme
    QToolButton* cloneSourceButton();   // ouvre ou referme le panneau Source de duplication
    // Lissage (%) et son menu d'options, pour la forme rendue par settings
    void smoothingControls(QHBoxLayout* l, const QString& objectName, std::function<img::BrushSettings*()> settings);
    QToolButton* airbrushButton(std::function<img::BrushSettings*()> settings); // Aérographe
    QToolButton* pressureOpacityButton(std::function<img::BrushSettings*()> settings); // pression pour l'opacité
    QSpinBox* angleField(QHBoxLayout* l, std::function<img::BrushSettings*()> settings); // « Angle » de la forme, en degrés
    QToolButton* symmetryButton(); // papillon : le menu des symétries de peinture
    // Page des outils de sélection : les quatre modes, puis les réglages de la famille d'outils.
    enum class SelectKind { Marquee, Lasso, Magnetic, Wand, Patch, ContentMove, Object };
    QCheckBox *objectFinder_ = nullptr, *objectAllLayers_ = nullptr, *objectSubtract_ = nullptr, *objectHardEdge_ = nullptr;
    QToolButton* objectShowAll_ = nullptr;
    QButtonGroup *objectRefreshMode_ = nullptr, *objectOverlayShow_ = nullptr;
    QComboBox *objectMode_ = nullptr, *objectOverlayColor_ = nullptr;
    QSpinBox *objectOverlayOpacity_ = nullptr, *objectOverlayOutline_ = nullptr;
    bool shiftAdds_ = false;
    struct SelectPage {
        QWidget* widget = nullptr;
        QToolButton* ops[4] = {};
        QCheckBox* antialias = nullptr;
        QDoubleSpinBox* feather = nullptr;
    };
    void selectPage(SelectPage& page, SelectKind kind);
    void styleControls(QHBoxLayout* l, const char* name, std::function<RectStyle*()> target);
    QWidget* slicePage();
    QWidget* sliceSelectPage();
    QWidget* slice_ = nullptr;
    QWidget* sliceSelect_ = nullptr;
    std::vector<QWidget*> sliceUserButtons_; // actifs avec une seule tranche utilisateur choisie
    QPushButton* slicePromote_ = nullptr;
    QPushButton* sliceGuides_ = nullptr;
    QPushButton* sliceHideAuto_ = nullptr;
    QToolButton* sliceAlign_[12] = {};
    QCheckBox* moveAuto_ = nullptr;
    QComboBox* moveAutoKind_ = nullptr;
    QCheckBox* moveControls_ = nullptr;
    QToolButton* moveAlign_[12] = {};
    QToolButton* moveAutoAlign_ = nullptr;
    QMenu* moveAlignTo_ = nullptr;
    std::vector<std::function<void()>> styleSyncs_;
    std::function<void()> syncMarquee_;
    bool updateDocumentUnits();
    QSize documentSize_{1, 1};
    double documentDpi_ = 72;
    SelectPage object_;
    QWidget* movePage();
    QWidget* cropPage();
    QWidget* transformPage();
    QWidget* comparePage();
    QWidget* warpPage();
    QToolButton* warpGuidesButton();
    void openCustomWarpGrid(); // Grille › Personnalisé… : boîte Taille de grille personnalisée

public:
    void setAlphaChannels(const QStringList& names); // liste Protéger de l'échelle basée sur le contenu

private:
    QWidget* bucketPage();
    QWidget* outlineFillPage();
    void syncOutlineFill();
    QWidget* magicEraserPage();
    QWidget* cloneStampPage();
    QWidget* rulerPage();
    QWidget* redEyePage();
    QWidget* healingPage();
    QWidget* spotHealingPage();
    QWidget* removePage();
    QSpinBox* removeSizeField();
    QToolButton* patternButton(bool stamp = false);
    QWidget* countPage();
    QWidget* selectionBrushPage();
    QWidget* mixerPage();
    QWidget* adjustmentBrushPage();
    QWidget* framePage();
    QWidget* artboardPage();
    void refreshArtboardPage();
    void refreshFramePage();
    QWidget* perspectivePage();
    QWidget* notePage();
    QWidget* quickSelectPage();
    QWidget* gradientPage();
    QWidget* eyedropperPage();
    QWidget* viewPage(bool zoomTool);
    void syncBrush(BrushPage& page);
    // Outils de retouche : une page par outil, dans l'ordre de Photoshop
    struct RetouchPage {
        Tool tool = Tool::Blur;
        QWidget* widget = nullptr;
        QToolButton *preset = nullptr, *pressureSize = nullptr;
        QSlider *size = nullptr, *hardness = nullptr;
        QComboBox *mode = nullptr, *range = nullptr, *spongeMode = nullptr;
        QSpinBox *strength = nullptr, *exposure = nullptr, *flow = nullptr;
        QCheckBox *protect = nullptr, *finger = nullptr, *allLayers = nullptr, *protectTones = nullptr, *vibrance = nullptr;
        // Remplacement de couleur
        QToolButton* sampling[3] = {};
        QComboBox *limits = nullptr, *toleranceControl = nullptr;
        QSpinBox* tolerance = nullptr;
        QCheckBox *antialias = nullptr, *protectFg = nullptr;
    };
    QToolButton* presetButton(QSlider** size, QSlider** hardness);
public:
    // Clic droit dans l'image avec un outil de peinture : le sélecteur de formes prédéfinies de la page affichée
    bool popupBrushPreset(QPoint globalPos);
    // Maj + clic droit : « Modifier la forme… », puis le réglage Mode (ou Gamme) de l'outil ; faux pour un outil sans ce menu
    bool popupPaintModes(QPoint globalPos, bool marked = true); // marked : le mode choisi est coché
    void popupShapePicker(QPoint globalPos); // outil Forme personnalisée : le sélecteur de formes, au pointeur
private:
    void retouchPage(RetouchPage& page, Tool tool);
    void syncRetouch(RetouchPage& page);
    RetouchPage retouch_[8];

    ToolState* tools_;
    QStackedWidget* stack_;
    QWidget* grip_ = nullptr;
    QToolButton* home_ = nullptr;
    QToolButton* toolIcon_;
    class ToolPresetList* toolPresets_ = nullptr;
    BrushPage brush_, pencil_, eraser_, history_, patternStamp_, artHistory_;
    SelectPage marquee_, lasso_, magnetic_, wand_, patch_, contentMove_;
    QToolButton* magneticPressure_ = nullptr;
    QSpinBox *magneticWidth_ = nullptr, *magneticContrast_ = nullptr, *magneticFrequency_ = nullptr;
    QComboBox* contentMoveMode_ = nullptr;
    QCheckBox* moveOnDrop_ = nullptr;
    QToolButton *moveBoxCancel_ = nullptr, *moveBoxApply_ = nullptr;
    QRadioButton *patchSource_ = nullptr, *patchDestination_ = nullptr;
    QToolButton *removeAdd_ = nullptr, *removeSubtract_ = nullptr, *removeColor_ = nullptr, *removeApply_ = nullptr, *removeCancel_ = nullptr;
    QCheckBox *removeEach_ = nullptr, *removeNewLayer_ = nullptr;
    QSpinBox* removeOpacity_ = nullptr;
    QComboBox* patchKind_ = nullptr;
    QSpinBox *moveStructure_ = nullptr, *moveColor_ = nullptr, *patchStructure_ = nullptr, *patchColor_ = nullptr, *patchDiffusion_ = nullptr;
    QCheckBox *moveAll_ = nullptr, *patchAll_ = nullptr, *patchTransparent_ = nullptr;
    QWidget *patchNormal_ = nullptr, *patchContent_ = nullptr; // réglages propres à chaque sorte de pièce
    // Baguette magique
    QComboBox* wandSample_ = nullptr;
    QSpinBox* wandTolerance_ = nullptr;
    QCheckBox *wandContiguous_ = nullptr, *wandAllLayers_ = nullptr;
    QWidget* crop_ = nullptr;
    QWidget* perspective_ = nullptr;
    QWidget *pen_ = nullptr, *freeformPen_ = nullptr, *curvaturePen_ = nullptr, *pathSelect_ = nullptr;
    std::vector<QToolButton*> pathOpButtons_;
    QToolButton* pathOpButton();
    QWidget* penPage(Tool tool);
    QCheckBox *penMagnetic_ = nullptr, *penMagneticMenu_ = nullptr, *penPressure_ = nullptr;
    QSpinBox *penWidth_ = nullptr, *penContrast_ = nullptr, *penFrequency_ = nullptr;
    void refreshMagneticPen();
    QWidget* pathSelectPage();
    QToolButton* pathOptionsGear(QFormLayout*& form);
    QCheckBox* alignEdgesCheck();
    // Pages des outils de forme
    struct ShapePage {
        Tool tool{};
        QWidget* page = nullptr;
        QComboBox* mode = nullptr;
        QWidget *shapeOnly = nullptr, *pathOnly = nullptr, *pixelsOnly = nullptr;
        QToolButton *fill = nullptr, *ops = nullptr, *stroke = nullptr, *strokeType = nullptr;
        QDoubleSpinBox* strokeWidth = nullptr;
        QDoubleSpinBox *width = nullptr, *height = nullptr;
        QToolButton* keepRatio = nullptr;
        QComboBox* blend = nullptr;
        QSpinBox* opacity = nullptr;
        QCheckBox* antialias = nullptr;
        QDoubleSpinBox *radius = nullptr, *starIndent = nullptr, *weight = nullptr, *arrowWidth = nullptr, *arrowLength = nullptr, *arrowConcavity = nullptr;
        QSpinBox* sides = nullptr;
        QCheckBox *arrowStart = nullptr, *arrowEnd = nullptr;
        QButtonGroup* constraint = nullptr; // roue dentée du Rectangle et de l'Ellipse : ShapeGear::Constraint
        QDoubleSpinBox *fixedWidth = nullptr, *fixedHeight = nullptr, *ratioWidth = nullptr, *ratioHeight = nullptr;
        QCheckBox* fromCenter = nullptr;
        QToolButton* customShape = nullptr; // « Forme : » de la Forme personnalisée
    };
    std::vector<ShapePage> shapePages_;
    void pathMakeRow(QHBoxLayout* l, const QString& prefix);
    bool pathReady_ = false;
    std::vector<ShapePage> penShapePages_; // Fond, Contour, L et H des plumes en mode Forme
    std::optional<QSizeF> shapeSize_;
    bool shapePathEdited_ = true;
    bool shapeLine_ = false;
    // Pages des outils Texte
    struct TypePage {
        QWidget* page = nullptr;
        QToolButton *orient = nullptr, *warp = nullptr;
        QFontComboBox* family = nullptr;
        QComboBox *style = nullptr, *size = nullptr, *antialias = nullptr;
        QToolButton* align[3] = {};
        QToolButton *color = nullptr, *cancel = nullptr, *commit = nullptr;
        bool vertical = false;
    };
    std::vector<TypePage> typePages_;
    QWidget* typePage(Tool tool);
    QString textSizeText() const; // corps montré ; vide pour des corps différents
    void fillTextStyles(QComboBox* style, const QString& family);
    bool textEditing_ = false;
    int fontPreview_ = 1;

public:
    void setSliceState(int userSelected, bool autoSelected, bool guides);
    void setAlignState(bool align, bool distribute, bool autoAlign, bool boards = false); // tranches choisies : nombre de tranches utilisateur, tranche automatique
    void setFrameBusy(bool on); // Accueil et Outils prédéfinis, grisés pendant une saisie, une transformation ou un recadrage
    void setTextEditing(bool on); // boutons ✓ et annuler de la saisie de texte
    // Texte › Taille de l'aperçu de la police : -1 aucune, 0 petite, 1 moyenne, 2 grande, 3 très grande, 4 énorme
    void setFontPreviewSize(int size);
    int fontPreviewSize() const { return fontPreview_; }
    static int fontPreviewPixels(int size); // hauteur de l'exemple dans la liste des polices

private:
    QWidget* shapePage(Tool tool);
    void readShapePages();
    QLineEdit *perspectiveW_ = nullptr, *perspectiveH_ = nullptr, *perspectiveResolution_ = nullptr;
    QComboBox* perspectiveUnit_ = nullptr;
    void syncPerspective();
    void perspectiveTyped(QLineEdit* field);
    QCheckBox* perspectiveGrid_ = nullptr;
    // Transformation manuelle
    QWidget* transform_ = nullptr;
    QCheckBox* referenceShown_ = nullptr;
    QWidget* toWarp_ = nullptr; // bascule Transformation manuelle / Déformation
    QWidget* referenceGrid_ = nullptr;
    QButtonGroup* referenceAnchors_ = nullptr;
    QToolButton* transformRelative_ = nullptr;
    QDoubleSpinBox *transformX_ = nullptr, *transformY_ = nullptr, *transformW_ = nullptr, *transformH_ = nullptr;
    int transformSizeUnit_ = 6; // L et H de la transformation (Preferences::unitNames)
    void showTransformUnits();
    QDoubleSpinBox *transformAngle_ = nullptr, *transformSkewX_ = nullptr, *transformSkewY_ = nullptr;
    QToolButton* transformLink_ = nullptr;
    QComboBox* transformMethod_ = nullptr;
    // Echelle basée sur le contenu : la page de transformation sans rotation ni inclinaison, avec ses réglages
    QList<QWidget*> freeOnly_, casOnly_, objectHidden_; // objectHidden_ : absents pour un objet dynamique
    QWidget* objectSmoothing_ = nullptr;
    QSpinBox* casAmount_ = nullptr;
    QComboBox* casProtect_ = nullptr;
    QToolButton* casSkin_ = nullptr;
    // Déformation
    QWidget* warp_ = nullptr;
    QWidget* puppet_ = nullptr;
    QComboBox *puppetMode_ = nullptr, *puppetDensity_ = nullptr, *puppetRotation_ = nullptr;
    QSpinBox* puppetExpansion_ = nullptr;
    QCheckBox* puppetMesh_ = nullptr;
    QDoubleSpinBox* puppetAngle_ = nullptr;
    QToolButton *puppetUp_ = nullptr, *puppetDown_ = nullptr;
    QWidget* puppetPage();
    QWidget* perspectiveWarpPage_ = nullptr;
    QToolButton *perspectiveLayout_ = nullptr, *perspectiveWarp_ = nullptr;
    QList<QToolButton*> perspectiveStraighten_;
    QList<QToolButton*> perspectiveEnds_; // Recadrage de perspective : Annuler et Valider
    QList<QToolButton*> cropEnds_; // Recadrage : Annuler et Valider
    QToolButton* cropReset_ = nullptr;
    QToolButton* perspectiveReset_ = nullptr;
    QWidget* perspectiveWarpPage();
    std::array<QToolButton*, 3> warpSplit_{}; // transversalement, verticalement, horizontalement
    QLabel* warpSplitLabel_ = nullptr;
    QComboBox *warpGrid_ = nullptr, *warpStyle_ = nullptr;
    QToolButton* warpVertical_ = nullptr;
    QDoubleSpinBox *warpBend_ = nullptr, *warpH_ = nullptr, *warpV_ = nullptr;
    QCheckBox* cropDelete_ = nullptr;
    bool cropUpright_ = false; // un document Bitmap ne se tourne pas : Redresser est grisé (PhotoCraft #17678)
    bool cropForced_ = false; // le mode du document impose « Supprimer les pixels recadrés »
    QComboBox *cropPreset_ = nullptr, *cropUnit_ = nullptr, *cropFill_ = nullptr;
    QLineEdit *cropWidth_ = nullptr, *cropHeight_ = nullptr, *cropResolution_ = nullptr;
    QToolButton *cropStraighten_ = nullptr, *cropGuides_ = nullptr;
    bool cropBackground_ = true; // le document a un arrière-plan
    double featherBefore_ = 0; // l'adoucissement d'avant la saisie
    void giveCanvasFocus(int tries = 50); // quand la liste de recadrage est refermée
    bool cropSelection_ = false; // cadre de départ fourni par la sélection
    QString cropRefusal_;        // pourquoi le remplissage d'après le contenu est grisé
    void syncCrop();
    void cropPresetChosen(int index);
    QList<QStringList> cropUserPresets() const; // nom, puis CropSettings::save()
    QWidget *move_, *bucket_, *gradient_, *eyedropper_, *hand_, *zoom_, *empty_;
    QWidget* compare_ = nullptr;
    std::optional<Tool> lent_;
    bool comparing_ = false;
    QWidget* rotate_ = nullptr;
    QWidget* sampler_ = nullptr;
    QComboBox *eyedropperSize_ = nullptr, *samplerSize_ = nullptr, *eyedropperLayers_ = nullptr;
    QWidget* colorSamplerPage();
    QComboBox* sampleSizeCombo(bool wand = false);
    QDoubleSpinBox* rotateAngle_ = nullptr;
    class AngleDial* rotateDial_ = nullptr;
    QCheckBox* rotateAll_ = nullptr;
    QWidget* rotateViewPage();
    // Règle
    QWidget* ruler_ = nullptr;
    QLabel* rulerValues_[7] = {}; // X, Y, L, H, A, L1, L2
    QPushButton *straighten_ = nullptr, *rulerClear_ = nullptr;
    QCheckBox* rulerScale_ = nullptr;
    // Tampon de duplication
    QWidget* clone_ = nullptr;
    QToolButton *clonePreset_ = nullptr, *clonePressure_ = nullptr;
    QSlider *cloneSize_ = nullptr, *cloneHardness_ = nullptr;
    QComboBox *cloneMode_ = nullptr, *cloneSample_ = nullptr;
    QToolButton *cloneIgnoreAdjustments_ = nullptr, *healIgnoreAdjustments_ = nullptr;
    QSpinBox *cloneOpacity_ = nullptr, *cloneFlow_ = nullptr;
    QCheckBox* cloneAligned_ = nullptr;
    // Gomme magique
    QWidget* magicEraser_ = nullptr;
    QWidget* redEye_ = nullptr;
    // Supprimer
    QWidget* remove_ = nullptr;
    QToolButton* removePressure_ = nullptr;
    QSpinBox* removeSize_ = nullptr;
    QCheckBox* removeAll_ = nullptr;
    // Correcteur localisé
    QWidget* spot_ = nullptr;
    QToolButton *spotPreset_ = nullptr, *spotPressure_ = nullptr;
    QSlider *spotSize_ = nullptr, *spotHardness_ = nullptr;
    QComboBox* spotMode_ = nullptr;
    QRadioButton* spotTypes_[3] = {};
    QCheckBox* spotAll_ = nullptr;
    // Correcteur
    QWidget* heal_ = nullptr;
    QToolButton *healPreset_ = nullptr, *healPressure_ = nullptr;
    QSlider *healSize_ = nullptr, *healHardness_ = nullptr;
    QComboBox *healMode_ = nullptr, *healSample_ = nullptr;
    QCheckBox* healAligned_ = nullptr;
    QSpinBox *redEyePupil_ = nullptr, *redEyeDarken_ = nullptr;
    QSpinBox *magicTolerance_ = nullptr, *magicOpacity_ = nullptr;
    QCheckBox *magicAntialias_ = nullptr, *magicContiguous_ = nullptr, *magicAllLayers_ = nullptr;
    // Pot de peinture
    struct OutlineControls {
        QWidget* page = nullptr;
        QComboBox *shape = nullptr, *style = nullptr, *position = nullptr, *source = nullptr, *mode = nullptr;
        QSpinBox *width = nullptr, *opacity = nullptr;
        QDoubleSpinBox* feather = nullptr;
        QCheckBox *antialias = nullptr, *allLayers = nullptr, *newLayer = nullptr;
        bool transparency = true, indexed = false;
    } outline_;
    QComboBox* bucketMode_ = nullptr;
    QSpinBox *bucketOpacity_ = nullptr, *bucketTolerance_ = nullptr;
    QCheckBox *bucketAntialias_ = nullptr, *bucketContiguous_ = nullptr, *bucketAllLayers_ = nullptr;
    // Dégradé
    QRadioButton* healPatternSource_ = nullptr;
    QRadioButton* sampledSource_ = nullptr;
    QToolButton* healPattern_ = nullptr;
    QWidget* count_ = nullptr;
    QWidget* selectionBrush_ = nullptr;
    QWidget* mixerPage_ = nullptr;
    QWidget* adjBrushPage_ = nullptr; // Pinceau de réglage
    QWidget* framePage_ = nullptr;    // outil Image
    QWidget* artboardPage_ = nullptr; // outil Plan de travail
    QComboBox* artboardPreset_ = nullptr;
    QSpinBox *artboardWidth_ = nullptr, *artboardHeight_ = nullptr;
    QToolButton* artboardAdd_ = nullptr;
    QAction* artboardAutoNest_ = nullptr;
    QComboBox* artboardBackground_ = nullptr;
    QToolButton* artboardColor_ = nullptr;
    QToolButton* frameShapes_[5] = {};
    QWidget *frameSidesBox_ = nullptr, *frameRadiusBox_ = nullptr, *frameStarBox_ = nullptr, *frameCustomBox_ = nullptr;
    QSpinBox *frameSides_ = nullptr, *frameStar_ = nullptr;
    QCheckBox* frameSmooth_ = nullptr;
    QDoubleSpinBox *frameRadius_ = nullptr, *frameStrokeWidth_ = nullptr;
    QToolButton *frameCustom_ = nullptr, *frameStroke_ = nullptr;
    QComboBox* frameStrokeAlign_ = nullptr;
    QComboBox* adjBrushKind_ = nullptr;
    QToolButton *adjBrushOps_[2] = {}, *adjBrushPreset_ = nullptr, *adjBrushPressureSize_ = nullptr, *adjBrushChoose_ = nullptr;
    QSlider *adjBrushSize_ = nullptr, *adjBrushHardness_ = nullptr;
    QCheckBox* adjBrushOverlay_ = nullptr;
    QSpinBox *adjBrushOpacity_ = nullptr, *adjBrushFlow_ = nullptr;
    QPointer<Session> documentTarget_;
    bool intoChannel_ = false;
    std::array<float, 4> mixerForeground() const;
    void refreshMixerLoad();
    QToolButton *mixerPreset_ = nullptr, *mixerLoad_ = nullptr, *mixerLoadAfter_ = nullptr, *mixerCleanAfter_ = nullptr;
    QSlider *mixerSize_ = nullptr, *mixerHardness_ = nullptr;
    QSpinBox *mixerWet_ = nullptr, *mixerCharge_ = nullptr, *mixerMix_ = nullptr, *mixerFlow_ = nullptr;
    QCheckBox* mixerSampleAll_ = nullptr;
    QToolButton* mixerPressureSize_ = nullptr;
    static QComboBox* overlayColors(const std::array<QRgb, 13>& colors);
    QComboBox* selBrushColor_ = nullptr;
    QToolButton* selBrushOps_[2] = {};
    QSpinBox* selBrushOpacity_ = nullptr;
    QToolButton* selBrushPreset_ = nullptr;
    QSlider *selBrushSize_ = nullptr, *selBrushHardness_ = nullptr;
    QWidget* note_ = nullptr;
    QToolButton *noteColor_ = nullptr, *notesPanelToggle_ = nullptr;
    QLineEdit* noteAuthor_ = nullptr;
    void refreshNoteColor();
    QLabel* countTotal_ = nullptr;
    QComboBox* countGroup_ = nullptr;
    int countIndex_ = 0; // groupe choisi dans la liste (pour revenir après « Renommer… »)
    QToolButton *countVisible_ = nullptr, *countDelete_ = nullptr, *countColor_ = nullptr;
    QPushButton* countClear_ = nullptr;
    QSpinBox *countMarker_ = nullptr, *countLabel_ = nullptr;
    QWidget* quick_ = nullptr;
    QToolButton* quickOps_[3] = {};
    QToolButton* quickPreset_ = nullptr;
    QSlider* quickSize_ = nullptr;
    QCheckBox *quickAllLayers_ = nullptr, *quickEnhance_ = nullptr;
    QComboBox* bucketSource_ = nullptr;
    QToolButton* bucketPattern_ = nullptr;
    std::vector<std::pair<QToolButton*, bool>> patternButtons_; // vrai : le motif propre au Tampon de motif
    std::vector<QWidget*> patchNeedsSelection_;
    class GradientMenu;
    GradientMenu* gradientMenu_ = nullptr;
    GradientPicker* gradientPicker_ = nullptr;
    GradientPickerBox* gradientBox_ = nullptr;
    QToolButton* gradientPreview_ = nullptr;
    QToolButton* gradientTypes_[5] = {};
    QComboBox* gradientMode_ = nullptr;
    QSpinBox* gradientOpacity_ = nullptr;
    QCheckBox* gradientTransparency_ = nullptr;
    QComboBox* gradientMethod_ = nullptr;
    QCheckBox *gradientReverse_ = nullptr, *gradientDither_ = nullptr;
    QComboBox* gradientKind_ = nullptr; // Dégradé ou Dégradé classique
    QWidget *gradientModeLabel_ = nullptr, *gradientOpacityLabel_ = nullptr;
    bool gradientForced_ = false, gradientMaskControls_ = false, gradientFillChosen_ = false;
    void syncPathColors();
    void syncGradientCells();
    QToolButton *zoomIn_ = nullptr, *zoomOut_ = nullptr;
    // Cases des outils Zoom et Main, avec le réglage de ToolState qu'elles suivent
    std::vector<std::pair<QCheckBox*, bool ToolState::*>> viewChecks_;
    bool syncing_ = false;
    // Crayon en Derrière ou Effacer sur une cible sans transparence : la liste montre Normal, le réglage reste (PhotoCraft #20490)
    bool pencilTransparency_ = true;
    void showArtHistoryMode();
    bool ownPaletteMode() const;
    QComboBox* blendModeCombo() const; // la liste Mode de l'outil en main, s'il en a une à modes de fusion
    void nameNormalMode(QComboBox* combo, bool inBitmap); // « Normal » ou « Seuil »
    void showAdjustmentBrushKinds();
    bool pencilShowsNormal() const;
    void showPencilMode();
};
