// Sélection › Sélectionner et masquer… : l'espace de travail de Photoshop, d'après PhotoCraft (craft-libs
// imaging/ui/select_mask et mask_view, app ui-egui/dialogs/select_mask_ui.rs et canvas/select_mask_view.rs). Barre
// d'options en haut, outils à gauche, aperçu au centre, panneau Propriétés à droite (Mode d'affichage, Mode
// d'affinage, Détection des contours, Améliorations globales, Paramètres de sortie). Les retouches des outils, les
// traits du Pinceau Améliorer le contour et les réglages forment une session annulable (Ctrl+Z, Ctrl+Maj+Z) ; OK la
// donne à Session::selectAndMask, Annuler ne change rien.
#pragma once

#include "session.h"
#include "taskspacekeys.h"

#include "core/document.h"
#include "core/mask.h"
#include "core/refineedge.h"

#include <QDialog>
#include <QImage>

#include <algorithm>
#include <array>
#include <memory>
#include <optional>
#include <vector>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QFormLayout;
class QLabel;
class QPushButton;
class QSlider;
class QSpinBox;
class QToolButton;
class QWidget;
class QFutureWatcherBase;
class QGroupBox;
class SelectMaskView;

// Ouvre l'espace de travail sur le document de la session ; targetMask : le masque de fusion est ce qui est amélioré
// (ouvert depuis le masque). Rend vrai si OK a été choisi ; options reçoit alors ce que Session::selectAndMask applique.
bool runSelectMask(QWidget* parent, Session* session, bool targetMask, Session::RefineEdgeOptions* options);

class SelectMaskDialog;
SelectMaskDialog* currentSelectMaskDialog(); // pour les tests : la boîte ouverte (nullptr sinon)

class SelectMaskDialog : public QDialog {
public:
    // Contexte de traduction propre à la boîte (pas de Q_OBJECT)
    static QString tr(const char* text);

    // Outils de la colonne, dans l'ordre de Photoshop (W : Sélection rapide et Sélection d'objet, L : Lasso et Lasso polygonal)
    enum class Tool { Quick, RefineEdge, Brush, Object, Lasso, PolygonalLasso, Hand, Zoom };
    // Les sept affichages, dans l'ordre du menu (celui de F)
    enum class View { OnionSkin, MarchingAnts, Overlay, OnBlack, OnWhite, BlackAndWhite, OnLayers };
    // Pellicule et Sur les calques partagent le même rendu avec Zone de mise au point.
    static void maskPreviewLayers(img::Document& shown, const img::Mask& coverage, View view, double opacity);
    using Output = Session::RefineOutput;
    // Réglages du panneau Propriétés : dans la session (annulables) et dans les paramètres mémorisés
    struct Refine {
        double radius = 0, smooth = 0, feather = 0, contrast = 0, shiftEdge = 0, amount = 100;
        bool smartRadius = false, decontaminate = false;
        Output output = Output::Selection;
        bool operator==(const Refine&) const = default;
    };
    // Ce que OK applique et que l'historique de l'espace de travail garde
    struct State {
        std::vector<img::SelectionEdit> edits;
        std::vector<img::EdgeStroke> strokes;
        Refine refine;
        bool operator==(const State&) const = default;
    };
    // Limites de PhotoCraft : 4096 retouches, 100 000 points en tout ; de même pour les traits
    static constexpr size_t kMaxEdits = 4096, kMaxEditPoints = 100000, kMaxStrokes = 4096, kMaxStrokePoints = 100000;

    SelectMaskDialog(QWidget* parent, Session* session, bool targetMask);
    ~SelectMaskDialog() override;

    // Pour les tests et la vue
    const State& state() const { return state_; }
    Tool tool() const { return tool_; }
    void setTool(Tool t);
    View view() const { return view_; }
    void setView(View v);
    bool addMode() const { return add_; }
    void setAddMode(bool add);
    double brushSize() const;         // la taille de l'outil (celle du Pinceau pour un outil sans taille)
    void setBrushSize(double v);
    double hardness() const { return hardness_; }
    void setHardnessFromResize(double v); // Alt + glisser du bouton droit, vers le bas : la dureté du Pinceau
    bool sampleAllLayers() const { return sampleAll_; }
    bool realTime() const { return realTime_; }
    bool highQuality() const { return highQuality_; }
    int reduction() const { return k_; } // pixels du document par pixel de l'aperçu
    const QImage& preview() const { return image_; }
    const img::Mask& coverage() const { return coverage_; } // ce que l'aperçu montre, à la taille de l'aperçu
    const std::vector<img::Edge>& ants() const { return ants_; }
    // Point de l'aperçu réduit, dans le document : son dernier pixel peut dépasser de l'image, pas le contour (PhotoCraft #10506)
    QPointF antPoint(int x, int y) const { return QPointF(std::min(x * k_, w_), std::min(y * k_, h_)); }
    QString errorText() const;
    int documentWidth() const { return w_; }
    int documentHeight() const { return h_; }
    bool canUndo() const { return pos_ > 0; }
    bool canRedo() const { return pos_ + 1 < history_.size(); }
    void undo();
    void redo();
    void reset();                              // Réinitialiser : session par défaut, en un pas d'historique
    void selectSubject();                      // bouton Sélectionner un sujet
    void clearSelection();                     // bouton Effacer la sélection
    void invert();                             // bouton Inverser
    Session::RefineEdgeOptions options() const; // ce que OK applique
    bool previewPending() const { return scheduled_ || watcher_; }

    // Geste des outils (points du document), comme la vue les donne
    void press(QPointF doc, bool alt, bool shift, int clicks, double zoom);
    void move(QPointF doc, bool shift, double zoom);
    void release(QPointF doc, double zoom);
    bool gestureOpen() const { return gesture_.has_value(); }
    bool polygonOpen() const { return !polygon_.empty(); }
    const std::vector<QPointF>& polygon() const { return polygon_; }
    void closePolygon();
    void dropPolygon();
    void cancelGesture();
    // Ce que la vue dessine du geste en cours
    struct Gesture {
        Tool tool;
        bool add;
        std::vector<QPointF> points;
    };
    const std::optional<Gesture>& gesture() const { return gesture_; }
    // Les touches de l'espace de travail (aussi pour les tests)
    bool handleKey(int key, Qt::KeyboardModifiers mods, bool press, bool autoRepeat);
    void runCommand(const QStringList& ids, int key, bool autoRepeat); // une touche de la catégorie « Espaces de travail »
    void updateTitle(double zoomPercent);

private:
    void keyPressEvent(QKeyEvent* e) override;
    void keyReleaseEvent(QKeyEvent* e) override;
    void buildUi();
    void loadSettings();
    void saveSettings();
    void syncControls(); // les commandes suivent l'état (annulation, réinitialisation)
    void syncToolControls();
    void syncViewControls();
    void fillOutputs();
    void refineEdited(bool settle); // un réglage du panneau a changé ; settle : un pas d'historique
    void settle();                  // un pas d'historique si l'état a changé
    bool addEdit(img::SelectionEdit e);
    bool addStroke(img::EdgeStroke s);
    void setError(const QString& text);
    void schedule();
    void startPreview();
    std::optional<img::SelectionEdit> builtEdit(const Gesture& g, double zoom) const;
    std::optional<img::EdgeStroke> builtStroke(const Gesture& g) const;
    void finishGesture(double zoom);

    bool targetMask_;
    int w_ = 0, h_ = 0;
    struct PreviewWorker;
    std::shared_ptr<PreviewWorker> worker_;
    QFutureWatcherBase* watcher_ = nullptr;
    int k_ = 1;

    State state_;
    std::vector<State> history_;
    size_t pos_ = 0;
    bool dragging_ = false; // un curseur est tiré : un seul pas à la fin

    Tool tool_ = Tool::Quick, lastW_ = Tool::Quick, lastL_ = Tool::Lasso;
    bool add_ = true;
    std::array<double, 3> sizes_{30, 30, 30}; // Sélection rapide, Pinceau Améliorer le contour, Pinceau
    double hardness_ = 100;
    bool sampleAll_ = false;

    View view_ = View::OnionSkin;
    std::array<double, 7> opacities_{50, 100, 50, 100, 100, 100, 100};
    bool showEdge_ = false, showOriginal_ = false, hideView_ = false;
    int hideKey_ = 0; // la touche maintenue qui masque l'affichage
    const taskspaces::Keymap keys_{"selectMask"};
    QColor overlayColor_{255, 0, 0};
    bool indicatesSelected_ = false;
    bool realTime_ = true, highQuality_ = false, remember_ = false;

    std::optional<Gesture> gesture_;
    std::vector<QPointF> polygon_;
    bool polygonAdd_ = true;
    QPointF polygonMouse_;

    QImage image_;
    img::Mask coverage_;
    std::vector<img::Edge> ants_;
    bool scheduled_ = false;

    SelectMaskView* view_w_ = nullptr;
    QToolButton *addButton_ = nullptr, *subtractButton_ = nullptr;
    QWidget *sizeBox_ = nullptr, *hardnessBox_ = nullptr;
    QSpinBox *size_ = nullptr, *hardnessSpin_ = nullptr;
    QCheckBox* sampleAllBox_ = nullptr;
    QPushButton *subjectButton_ = nullptr, *hairButton_ = nullptr;
    std::array<QToolButton*, 6> slots_{}; // W, R, B, L, H, Z
    QCheckBox* rememberBox_ = nullptr;
    QComboBox* viewCombo_ = nullptr;
    QFormLayout* viewForm_ = nullptr;
    QWidget* opacityRow_ = nullptr;
    QSlider* opacitySlider_ = nullptr;
    QSpinBox* opacitySpin_ = nullptr;
    QCheckBox *showEdgeBox_ = nullptr, *showOriginalBox_ = nullptr, *realTimeBox_ = nullptr, *highQualityBox_ = nullptr;
    QWidget* overlayRows_ = nullptr;
    QPushButton* colorButton_ = nullptr;
    QComboBox* indicates_ = nullptr;
    struct SliderRow {
        QSlider* slider = nullptr;
        QDoubleSpinBox* spin = nullptr;
        double scale = 1; // valeur = position du curseur / scale
    };
    SliderRow radius_, smooth_, feather_, contrast_, shift_, amount_;
    QCheckBox *smartRadius_ = nullptr, *decontaminate_ = nullptr;
    QComboBox* output_ = nullptr;
    QLabel* error_ = nullptr;
    bool syncing_ = false;
    QString name_;
};
