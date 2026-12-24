// Filtre › Grand-angle adaptatif… (Alt+Maj+Ctrl+A) : l'espace de travail de PhotoCraft (craft-imaging
// ui/wide_angle), dans la disposition de Photoshop : titre « Grand-angle adaptatif (calque, 66 %) », outils Contrainte
// (A), Main (H) et Zoom (Z), l'image, et la colonne des réglages : Correction (Auto, Fisheye, Perspective, Sphérique
// complète), Échelle, Focale, Facteur de recadrage ; Contraintes (N), une ligne par contrainte (orientation, Supprimer)
// et Ajouter une contrainte… ; Aperçu ; OK et Annuler. Un tracé sur l'image ajoute une contrainte (Maj au relâchement :
// horizontale ou verticale), un clic droit sur une contrainte ouvre son menu, Ctrl+Z et Ctrl+Maj+Z annulent et
// rétablissent. Calcul : core/wideangle.h.
#pragma once

#include "filterdialogs.h"
#include "recordedstate.h"

#include "core/wideangle.h"

#include <QDialog>
#include <QImage>

#include <optional>
#include <vector>

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QGroupBox;
class QLabel;
class QVBoxLayout;
class WideAngleView;

class WideAngleDialog : public QDialog, public RecordedState {
    Q_OBJECT
public:
    enum class Tool { Constraint, Hand, Zoom };
    // focal, focal35 : la focale du fichier du document (EXIF), 0 si inconnue
    WideAngleDialog(QWidget* parent, Session* session, double focal = 0, double focal35 = 0);
    ~WideAngleDialog() override;

    std::string recordedState() const override;
    bool restoreState(const std::vector<std::string>& values) override;
    img::Rect frame() const { return bounds_; } // la place de l'image corrigée ; les contraintes partent de son coin

    img::WideAngle settings() const; // ce que OK applique (pixels du document)
    void setSettings(const img::WideAngle& p, bool record = true);
    void addConstraint(const img::WideConstraint& c);
    void setOrientation(int index, img::WideOrientation o);
    void removeConstraint(int index);
    bool undo();
    bool redo();
    void setTool(Tool t);
    Tool tool() const { return tool_; }
    bool preview() const;
    void setPreview(bool on);

    // Pour la vue
    const QImage& image() const { return shown_; }
    QSize docSize() const { return {bounds_.w, bounds_.h}; }
    double proxyScale() const { return proxyScale_; }
    // Les courbes des contraintes, en pixels du document, telles qu'on les voit (corrigées si l'aperçu est montré)
    std::vector<std::vector<QPointF>> curves(bool corrected) const;
    bool showingCorrected() const;
    void dragging(bool on);
    int constraintAt(QPointF doc, double tolerance) const;
    void constraintMenu(int index, const QPoint& global);

private:
    friend class WideAngleView;
    void refresh();      // l'aperçu et le panneau
    void rebuildList();  // les lignes des contraintes
    void updateTitle();
    void record();       // un état d'historique
    void readFields();

    Session* session_;
    img::Rect bounds_;
    double focal_ = 0, focal35_ = 0;
    std::vector<float> proxy_;     // calque cible réduit, RVBA droit
    int pw_ = 1, ph_ = 1;
    double proxyScale_ = 1;
    QImage source_, shown_;
    img::WideAngle state_;
    std::optional<img::WideMesh> mesh_; // maillage de l'aperçu (pixels du proxy)
    std::vector<img::WideAngle> history_;
    size_t historyAt_ = 0;
    Tool tool_ = Tool::Constraint;
    bool dragging_ = false, loading_ = false;
    WideAngleView* view_ = nullptr;
    QButtonGroup* tools_ = nullptr;
    QComboBox* model_ = nullptr;
    QDoubleSpinBox *scale_ = nullptr, *focal_Field = nullptr, *crop_ = nullptr;
    QGroupBox* constraintsBox_ = nullptr;
    QVBoxLayout* rows_ = nullptr;
    QCheckBox* preview_ = nullptr;
};

// Le filtre de Photoshop sur le calque actif ; vide si annulé
std::optional<LastFilter> runAdaptiveWideAngle(QWidget* parent, Session* session);
// Pour les tests : la boîte ouverte
WideAngleDialog* currentWideAngleDialog();
// Le calcul appliqué par OK (et Dernier filtre)
FilterFn wideAngleFilter(const img::WideAngle& p);
// Le calcul d'un filtre dynamique d'après ses réglages gardés ; vide s'ils sont illisibles
Session::Filter recordedWideAngle(const std::vector<std::string>& values);
