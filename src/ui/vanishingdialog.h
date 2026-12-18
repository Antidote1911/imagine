// Filtre › Point de fuite… (Ctrl+Alt+V) : l'espace de travail de PhotoCraft (craft-imaging ui/vanishing_point), dans
// la disposition de Photoshop : titre « Point de fuite (calque, 66 %) », outils Modification de plan (V), Création de plan
// (C), Tampon (S), Main (H) et Zoom (Z) à gauche ; en haut la barre d'options de l'outil (Taille de la grille ; Diamètre,
// Dureté, Opacité, Aligné), Coller et Largeur, Nouveau calque, OK et Annuler ; l'image avec les plans (grille bleue,
// jaune si la perspective est douteuse, rouge si elle est invalide).
//
// Création de plan : quatre clics, dans n'importe quel ordre. Modification de plan : un clic choisit un plan ; un coin se
// déplace, un nœud de bord fait glisser le bord dans la perspective du plan ; Ctrl et un nœud de bord détachent un plan
// perpendiculaire dont le nœud du bord éloigné règle la profondeur (Alt : l'angle) ; l'image collée se déplace sur son
// plan ; Suppr efface le plan choisi. Tampon : Alt-clic sur un plan pour la source, puis on peint. Ctrl+Z et
// Ctrl+Maj+Z annulent et rétablissent. Calcul : core/vanishing.h.
#pragma once

#include "filterdialogs.h"

#include "core/vanishing.h"

#include <QDialog>
#include <QImage>

#include <optional>
#include <vector>

class QButtonGroup;
class QCheckBox;
class QDoubleSpinBox;
class QLabel;
class QStackedWidget;
class VanishingView;

// Réglages gardés d'une fois sur l'autre (PhotoCraft VanishingPointSettings)
struct VanishingSettings {
    double gridSize = 100; // 2 à 2000 px
    bool paste = false, newLayer = false;
    double diameter = 40, hardness = 50, opacity = 100; // 1 à 2000 px, 0 à 100 %, 0 à 100 %
    bool aligned = true;
    void save() const;
    static VanishingSettings load();
};

// Ce que l'on annule : plans, source, tracés, image collée
struct VanishingState {
    std::vector<img::VpPlaneSpec> planes;
    std::optional<std::array<double, 2>> source;
    std::vector<img::VpClone> strokes;
    int pastePlane = 0;
    std::array<double, 2> pasteAt{0.25, 0.25};
    double pasteWidth = 0.5;
    bool operator==(const VanishingState&) const = default;
};

class VanishingDialog : public QDialog {
    Q_OBJECT
public:
    enum class Tool { EditPlane, CreatePlane, Stamp, Hand, Zoom };
    static constexpr int kMaxPlanes = 64, kMaxStrokes = 4096, kMaxDabs = 200000;

    VanishingDialog(QWidget* parent, Session* session);
    ~VanishingDialog() override;

    const VanishingState& state() const { return state_; }
    VanishingSettings settings() const;
    std::optional<img::VpScene> scene() const;
    int selectedPlane() const { return selected_; }
    void selectPlane(int i);
    bool addPlane(const img::Quad& corners); // tracé, dans n'importe quel ordre ; refusé s'il est invalide
    std::optional<int> tearOff(int from, img::VpEdge edge, double angle = 90, double depth = 1);
    void deletePlane(int i); // et les plans détachés de lui
    bool setSource(std::array<double, 2> p); // sur un plan
    bool stamp(const std::vector<std::array<double, 2>>& points); // un tracé, les réglages du Tampon
    void setPasteImage(const QImage& image); // à la place du presse-papiers
    void setPasteAt(std::array<double, 2> at);
    void setTool(Tool t);
    Tool tool() const { return tool_; }
    void setGridSize(double px);
    void setPaste(bool on);
    void setNewLayer(bool on);
    bool undo();
    bool redo();
    QString status() const;
    // Le filtre que OK applique (aussi pour Dernier filtre)
    FilterFn filter() const;

    // Pour la vue
    const QImage& image() const { return shown_; }
    QSize docSize() const { return {bounds_.w, bounds_.h}; }
    // Le coin haut gauche des quatre coins de l'image collée sur son plan, dans l'image ; vide sans collage
    std::optional<img::Quad> pasteQuad() const;

private:
    friend class VanishingView;
    void commit(const VanishingState& s); // un état d'historique
    void refresh();
    void updateTitle();
    void updateBar();
    void setStatus(const QString& text);
    std::optional<std::array<double, 2>> strokeSource(std::array<double, 2> start) const;

    Session* session_;
    img::Rect bounds_;
    std::vector<float> layer_, visible_; // calque cible (droit) et image visible (prémultipliée), 0 à 1
    QImage shown_;
    VanishingState state_;
    std::vector<VanishingState> history_;
    size_t historyAt_ = 0;
    int selected_ = -1;
    Tool tool_ = Tool::CreatePlane;
    QImage pasteImage_;
    std::shared_ptr<const img::Layer> pasteLayer_;
    QString status_;
    bool loading_ = false;
    VanishingView* view_ = nullptr;
    QButtonGroup* tools_ = nullptr;
    QStackedWidget* bar_ = nullptr;
    QDoubleSpinBox *grid_ = nullptr, *diameter_ = nullptr, *hardness_ = nullptr, *opacity_ = nullptr, *width_ = nullptr;
    QCheckBox *aligned_ = nullptr, *paste_ = nullptr, *newLayer_ = nullptr;
    QLabel* statusLabel_ = nullptr;
};

// Le filtre de Photoshop sur le calque actif (ou un nouveau calque « Point de fuite ») ; vide si annulé
std::optional<LastFilter> runVanishingPoint(QWidget* parent, Session* session);
// Pour les tests : la boîte ouverte
VanishingDialog* currentVanishingDialog();
