// Panneau « Couleur » (celui de Photoshop : cubes de teinte et de luminosité, roue, curseurs par modèle, rampe, alertes
// hors impression et hors Web). Le Nuancier est dans swatchespanel.h.
#pragma once

#include "core/readout.h"
#include "swatchespanel.h"
#include "toolstate.h"

#include <QImage>
#include <QPointer>
#include <QWidget>

#include <map>
#include <optional>

class ColorWell;
class QGridLayout;
class QLineEdit;
class QMenu;
class QSpinBox;
class QToolButton;
class ColorRampView;

class ColorPanel : public QWidget {
    Q_OBJECT
public:
    explicit ColorPanel(ToolState* tools, QWidget* parent = nullptr);
    void refresh(); // une des deux couleurs a changé ailleurs

    // Vues du menu du panneau, dans l'ordre de PhotoCraft ; gardées dans les réglages
    enum Mode { HueCube, BrightnessCube, Wheel, GrayscaleSlider, RgbSliders, HsbSliders, CmykSliders, LabSliders, WebSliders, ModeCount };
    enum Ramp { RgbSpectrum, CmykSpectrum, GrayscaleRamp, CurrentColors, RampCount };
    static QString modeName(int mode);
    static QString rampName(int ramp);
    void setMode(int mode);
    void setRamp(int ramp);
    void setWebSafeRamp(bool on);
    // Ce qui est montré : une couche alpha ciblée force le curseur N sur la rampe de gris, sans toucher aux réglages
    Mode mode() const { return alphaTarget_ ? GrayscaleSlider : mode_; }
    Ramp ramp() const { return alphaTarget_ ? GrayscaleRamp : ramp_; }
    bool webSafeRamp() const { return webRamp_; }
    // Préférences › Interface › « Curseurs de couleur dynamiques » : les pistes montrent la couleur de chaque place (PhotoCraft #2531)
    static inline bool dynamicSliders = true;
    // Profil CMJN du document (nullptr : celui de travail) et couche alpha ciblée
    void setDocument(std::shared_ptr<const img::CmykSpace> space, bool alphaTarget);

    // Couleur modifiée : premier plan, ou arrière-plan après un clic sur son carré
    bool editsBackground() const { return background_; }
    void editBackground(bool on);
    QColor color() const { return background_ ? tools_->background : tools_->foreground; }
    void setColor(const QColor& c, bool other = false); // other : la couleur qui n'est pas modifiée (Alt sur la rampe)

    // Valeurs du modèle de la vue (N ; R V B ; T S L ; C M J N ; L a b), telles que saisies tant qu'elles donnent la couleur
    std::array<float, 4> values() const;
    // together : Maj, les autres couches suivent en proportion depuis les valeurs anchor
    void setChannel(int channel, double value, const std::array<float, 4>* anchor = nullptr);
    QColor colorWith(int channel, double value) const; // piste d'un curseur
    QColor rampColor(double x, double y) const;
    void pickRamp(double x, double y, bool other);
    // Alertes : la couleur proposée, vide sans alerte
    std::optional<QColor> printable() const;
    std::optional<QColor> webColor() const; // curseurs Web seulement

    void fillPanelMenu(QMenu& menu) { fillMenu(menu, false); } // lignes du menu du panneau

    // Un glisser, une saisie ou un clic : les couleurs d'un même geste ne font qu'une étape d'historique
    void beginDrag() { ++gesture_, held_ = true; }
    void endDrag() { held_ = false; }

signals:
    void changed();
    void foregroundPicked(int gesture); // après changed() : une couleur de premier plan choisie ici

protected:
    void contextMenuEvent(QContextMenuEvent*) override;

private:
    enum Model { Gray, Rgb, Hsb, Cmyk, Lab };
    static Model modelOf(Mode m);
    std::array<float, 4> valuesOf(Model m, const QColor& c) const;
    QColor colorOf(Model m, const std::array<float, 4>& v) const;
    void setValues(Model m, const std::array<float, 4>& v);
    void rebuild(); // les vues du mode
    void fillMenu(QMenu& menu, bool rampOnly);
    friend class ColorCubeView;
    friend class ColorWheelView;
    friend class ColorRampView;

    ToolState* tools_;
    ColorWell* well_;
    Mode mode_ = HueCube;
    Ramp ramp_ = RgbSpectrum;
    bool webRamp_ = false, background_ = false, alphaTarget_ = false, syncing_ = false;
    bool held_ = false;
    int gesture_ = 0;
    void picked(bool background);
    std::shared_ptr<const img::CmykSpace> space_;
    std::map<int, std::array<float, 4>> kept_[2]; // dernières valeurs par modèle, pour chaque couleur
    QWidget* body_ = nullptr;                     // vue du mode
    std::vector<QSpinBox*> spins_;
    QLineEdit* hex_ = nullptr;
    QToolButton *gamut_, *web_;
    ColorRampView* rampView_;
};
