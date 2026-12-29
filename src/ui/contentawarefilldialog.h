// Edition › Remplissage d'après le contenu… : l'espace de travail de Photoshop, d'après PhotoCraft (craft-libs
// imaging/ui/fill, app ui-egui/dialogs/caf_ui). Barre d'options en haut (celle de l'outil actif), outils à gauche
// (Brosse d'échantillonnage, Lasso, Main, Zoom), l'image au centre avec la zone d'échantillonnage teintée et la zone de
// remplissage en pointillés, à droite le panneau Aperçu et le panneau Remplissage d'après le contenu (Incrustation de la
// zone d'échantillonnage, Options de la zone d'échantillonnage, Paramètres de remplissage, Paramètres de sortie). Le
// choix de la zone, les traits de la brosse et les retouches du Lasso forment une session annulable (Ctrl+Z,
// Ctrl+Maj+Z). Appliquer remplit et laisse l'espace ouvert, OK remplit et le ferme, Annuler le ferme (ce qui a été
// appliqué reste).
#pragma once

#include "session.h"
#include "taskspacekeys.h"

#include "core/heal.h"
#include "core/psd/atn.h"

#include <QDialog>
#include <QImage>

#include <array>
#include <atomic>
#include <memory>
#include <optional>
#include <thread>
#include <vector>

class QCheckBox;
class QComboBox;
class QLabel;
class QProgressBar;
class QPushButton;
class QSlider;
class QSpinBox;
class QToolButton;
class QWidget;
class CafView;

class ContentAwareFillDialog;
ContentAwareFillDialog* currentContentAwareFillDialog(); // pour les tests : l'espace ouvert (nullptr sinon)
// Ouvre l'espace de travail sur le calque actif et la sélection ; rend vrai si un remplissage a été fait
// Les réglages retenus du dernier remplissage fait dans l'espace de travail : une étape d'action vide se joue avec eux (PhotoCraft
// #14254). sampleAll absent : l'image visible quand le calque est vide. Avant tout remplissage, un nouveau calque.
struct ContentFillMemory {
    img::CafRequest request;
    std::optional<bool> sampleAll;
    Session::CafOutput output = Session::CafOutput::NewLayer;
};
ContentFillMemory rememberedContentFill();
QStringList contentFillDetails(const img::atn::Op& op); // pour le panneau Actions
extern const char* const kCustomAreaNotRemembered; // refus d'une étape vide après un remplissage Personnalisé
// given : les réglages d'une étape dont la boîte s'ouvre ; done reçoit les remplissages faits, un par Appliquer ou OK
bool runContentAwareFill(QWidget* parent, Session* session, const std::optional<img::atn::Op>& given = {}, std::vector<img::atn::Op>* done = nullptr);

class ContentAwareFillDialog : public QDialog {
public:
    static QString tr(const char* text);

    enum class Tool { Brush, Lasso, Hand, Zoom };
    enum class LassoMode { New, Add, Subtract, Intersect };
    using Output = Session::CafOutput;
    // La session : annulable dans l'espace de travail
    struct State {
        img::CafSampling sampling = img::CafSampling::Auto;
        std::vector<img::SamplingStroke> strokes;
        std::vector<img::CafFillEdit> edits;
        bool operator==(const State&) const = default;
    };
    // Limites de PhotoCraft (MAX_CAF_EDITS, MAX_CAF_POINTS)
    static constexpr size_t kMaxStrokes = 1000, kMaxEdits = 1000, kMaxPoints = 200000;

    ContentAwareFillDialog(QWidget* parent, Session* session);
    ~ContentAwareFillDialog() override;

    // Pour les tests et la vue
    const State& state() const { return state_; }
    Tool tool() const { return tool_; }
    void setTool(Tool t);
    double brushSize() const { return brush_; }
    void setBrushSize(double v);
    bool brushAdd() const { return brushAdd_; }
    void setBrushAdd(bool add);
    LassoMode lassoMode() const { return lassoMode_; }
    void setLassoMode(LassoMode m);
    int expandBy() const { return by_; }
    void setExpandBy(int v);
    void expandFillArea(bool grow); // boutons Dilater et Contracter
    void resetFillArea();           // icône Réinitialiser de la barre du Lasso
    void setSampling(img::CafSampling s);
    bool sampleAllLayers() const { return sampleAll_; }
    void setSampleAllLayers(bool on);
    void setColorAdaptation(img::ColorAdaptation c);
    void setRotationAdaptation(img::RotationAdaptation r);
    void setScale(bool on);
    void setMirror(bool on);
    Output output() const { return output_; }
    void setOutput(Output o);
    bool showOverlay() const { return showOverlay_; }
    void setShowOverlay(bool on);
    img::CafRequest request() const;
    void setSettings(const img::CafRequest& request, bool sampleAll, Output output); // ceux d'une étape d'action
    const std::vector<img::atn::Op>& fills() const { return fills_; } // les remplissages faits
    bool apply();      // Appliquer : faux si le remplissage est refusé (la raison s'affiche)
    void resetAll();   // Réinitialiser (pied de l'espace)
    void resetSampling();
    void resetFillSettings();
    bool canUndo() const { return pos_ > 0; }
    bool canRedo() const { return pos_ + 1 < history_.size(); }
    void undo();
    void redo();
    QString errorText() const;
    QString hintText() const;
    int reduction() const { return k_; }
    int documentWidth() const { return w_; }
    int documentHeight() const { return h_; }
    const QImage& image() const { return image_; }     // l'image visible, réduite de k
    const QImage& tint() const { return tint_; }       // la teinte de la zone d'échantillonnage, à la même taille
    const std::vector<uint8_t>& samplingArea() const { return mask_; } // par pixel réduit, après les traits
    const std::vector<uint8_t>& fillArea() const { return holePx_; }
    const img::Rect& window() const { return window_; }
    bool previewReady() const { return !preview_.isNull() && !unfilled_; }
    const QImage& previewImage() const { return preview_; } // un pixel par pixel du document
    const QImage& smallPreview() const { return smallPreview_; } // réduite, pour un remplissage de plus de 4096 px ; sinon vide
    img::Rect previewRect() const { return previewRect_; }
    int previewRuns() const { return runs_; }
    void waitPreview(); // attend l'aperçu demandé (tests)
    bool tintHidden() const { return hideTint_; }

    // Gestes de l'outil (points du document)
    void press(QPointF doc, Qt::KeyboardModifiers mods);
    void move(QPointF doc);
    void release(QPointF doc);
    bool gestureOpen() const { return gesture_.has_value(); }
    struct Gesture {
        Tool tool;
        bool add;                   // brosse
        img::CafFillEdit::Op op;    // lasso
        std::vector<QPointF> points;
    };
    const std::optional<Gesture>& gesture() const { return gesture_; }
    bool handleKey(int key, Qt::KeyboardModifiers mods, bool press, bool autoRepeat);
    void runCommand(const QStringList& ids); // une touche de la catégorie « Espaces de travail »
    void updateTitle(double zoomPercent);

private:
    void keyPressEvent(QKeyEvent* e) override;
    void keyReleaseEvent(QKeyEvent* e) override;
    void done(int r) override;
    void buildUi();
    void loadSettings();
    void saveSettings() const;
    std::vector<img::atn::Op> fills_;
    void syncControls();
    void syncToolControls();
    bool settle();                // un pas d'historique si l'état a changé
    bool replan(std::string* why = nullptr); // la zone de l'option et la zone de remplissage, sans les traits
    void restate();               // la zone d'échantillonnage réduite : la zone de l'option et les traits
    void rebuildTint();
    void refreshImage();          // l'image visible réduite (à l'ouverture et après Appliquer)
    const Session::CafInput& input();
    void setError(const QString& text);
    void setHint(const QString& text);
    void schedulePreview();
    void startPreview();
    struct PreviewResult;
    void finishPreview(int run, std::shared_ptr<PreviewResult> r);
    void stopPreview();
    bool addStroke(img::SamplingStroke s);
    bool addEdit(img::CafFillEdit e);
    img::SamplingStroke proxyStroke(const img::SamplingStroke& s) const;
    void fillChanged(); // un réglage de remplissage : un nouvel aperçu

    Session* session_;
    int layer_ = -1;
    QString layerName_;
    int w_ = 0, h_ = 0, k_ = 1, pw_ = 0, ph_ = 0;
    img::Rect canvas_;
    std::optional<Session::CafInput> input_;
    bool inputAll_ = false;
    QImage image_, tint_;
    // Le plan sans les traits (pleine taille) et ses plans réduits
    img::Rect window_, planRect_;
    std::vector<uint8_t> basePx_, holePx_, mask_;
    std::vector<img::Edge> ants_;

    State state_;
    std::vector<State> history_;
    size_t pos_ = 0;

    Tool tool_ = Tool::Brush;
    double brush_ = 20;
    bool brushAdd_ = true;
    LassoMode lassoMode_ = LassoMode::New;
    double feather_ = 0;
    bool antialias_ = true;
    int by_ = 3;
    bool sampleAll_ = false;
    img::ColorAdaptation color_ = img::ColorAdaptation::Default;
    img::RotationAdaptation rotation_ = img::RotationAdaptation::None;
    bool scale_ = false, mirror_ = false;
    Output output_ = Output::NewLayer;
    bool showOverlay_ = true, indicatesExcluded_ = false, hideTint_ = false;
    const taskspaces::Keymap keys_{"fill"};
    int opacity_ = 50;
    QColor overlayColor_{133, 208, 68};
    bool applied_ = false;

    std::optional<Gesture> gesture_;
    std::vector<uint8_t> liveMask_; // la zone pendant un trait de la brosse

    // Aperçu calculé à part, annulable
    struct Job {
        std::thread thread;
        std::atomic<bool> cancel{false};
    };
    std::unique_ptr<Job> job_;
    bool pending_ = false, unfilled_ = false;
    QImage preview_, smallPreview_;
    img::Rect previewRect_;
    int runs_ = 0;

    CafView *view_ = nullptr, *previewView_ = nullptr;
    std::array<QToolButton*, 4> slots_{};
    QWidget *brushBar_ = nullptr, *lassoBar_ = nullptr;
    QToolButton *addButton_ = nullptr, *subtractButton_ = nullptr;
    std::array<QToolButton*, 4> lassoButtons_{};
    QSpinBox *size_ = nullptr, *bySpin_ = nullptr, *opacitySpin_ = nullptr, *zoomSpin_ = nullptr;
    QSpinBox* featherSpin_ = nullptr;
    QCheckBox *antialiasBox_ = nullptr, *showOverlayBox_ = nullptr, *sampleAllBox_ = nullptr, *scaleBox_ = nullptr, *mirrorBox_ = nullptr;
    QSlider* opacitySlider_ = nullptr;
    QPushButton* colorButton_ = nullptr;
    QComboBox *indicates_ = nullptr, *colorCombo_ = nullptr, *rotationCombo_ = nullptr, *outputCombo_ = nullptr;
    std::array<QToolButton*, 3> samplingButtons_{};
    QWidget* overlayBody_ = nullptr;
    QLabel *error_ = nullptr, *previewStatus_ = nullptr;
    QProgressBar* progress_ = nullptr;
    bool syncing_ = false;
};
