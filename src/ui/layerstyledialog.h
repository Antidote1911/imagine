// Boîte « Style de calque » de Photoshop : la liste des effets à gauche (cases à cocher, « + » pour les effets
// qui peuvent être plusieurs), les réglages de l'effet choisi au centre, OK, Annuler, Nouveau style… et Aperçu à
// droite. Chaque changement est montré tout de suite sur le calque.
#pragma once
#include <QWidget>
#include <QColor>

#include "core/color.h"
#include "core/blend.h"
#include "core/effects.h"
#include "core/pattern.h"

#include <QDialog>

#include <array>
#include <functional>
#include <optional>

class QCheckBox;
class QLabel;
class QLineEdit;
class QVBoxLayout;
class QSlider;
class QStackedWidget;
class QTreeWidget;
class QTreeWidgetItem;

// Calque › Style de calque › Éclairage global… : angle et altitude ; preview à chaque changement
std::optional<img::GlobalLight> askGlobalLight(QWidget* parent, img::GlobalLight start, const std::function<void(img::GlobalLight)>& preview);
// Calque › Style de calque › Mise à l'échelle des effets… : l'échelle en pourcentage
std::optional<double> askScaleEffects(QWidget* parent, const std::function<void(double)>& preview);

// Curseur double de Fusion si : une barre du noir à la couleur de la couche, un triangle pour le point noir et un
// pour le point blanc ; Alt + glisser sépare un triangle en deux moitiés (comme dans Photoshop). Les valeurs sont
// écrites au-dessus (« 0 », « 20/60 »…).
class BlendIfSlider : public QWidget {
    Q_OBJECT
public:
    BlendIfSlider(const QString& label, std::function<void(const img::BlendRange&)> changed);
    void setRange(const img::BlendRange& range);
    const img::BlendRange& range() const { return range_; }
    void setColor(const QColor& color) { color_ = color; update(); }
    void dragHalf(int half, int value, bool split);

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void resizeEvent(QResizeEvent*) override { syncHandles(); }
    void wheelEvent(QWheelEvent* e) override;
    bool eventFilter(QObject* object, QEvent* e) override;

private:
    QRect bar() const { return QRect(6, 16, width() - 12, 10); }
    int xOf(int v) const { return bar().left() + (v * (bar().width() - 1) + 127) / 255; }
    int value(int half) const { return half < 2 ? range_.black[half] : range_.white[half - 2]; }
    void syncHandles();
    int nearest(int x) const;
    img::BlendRange range_, before_;
    QColor color_ = Qt::white;
    std::function<void(const img::BlendRange&)> changed_;
    std::array<QSlider*, 4> handles_{};
    int grab_ = -1;
    int turning_ = -1, turned_ = 0; // molette : la poignée réglée, et le morceau de cran en attente
};

class LayerStyleDialog : public QDialog {
    Q_OBJECT
public:
    struct State {
        img::LayerStyle style;
        img::BlendMode blend = img::BlendMode::Normal;
        int opacity = 100, fill = 100; // pourcentages
        img::GlobalLight light;
        img::AdvancedBlending advanced; // Fusion avancée et Fusion conditionnelle
        float frameX = 0, frameY = 0;   // coin du calque, d'où part un motif lié
        float frameW = 0, frameH = 0;   // sa taille, unité du décalage d'un dégradé ; 0 : calque vide
        img::ColorMode mode = img::ColorMode::Rgb; // du document : ses couches (Couches, Fusion si)
    };
    // page : un type d'effet (le premier de ce type), ou std::nullopt pour « Options de fusion »
    LayerStyleDialog(QWidget* parent, State start, std::optional<img::FxKind> page, std::function<void(const State&)> preview, bool group = false);
    const State& state() const { return state_; }

    // Pour les tests et les commandes du menu : montre la page d'un effet (l'ajoute s'il est absent et check)
    void showEffect(img::FxKind kind, bool check);
    void showBlendingOptions();
    void editName(const QString& name); // le champ Nom, au-dessus de la liste (PhotoCraft #14852)
    QString layerName() const;          // vide : inchangé
    static void forgetLastEffects(); // comme au démarrage (essais)
    img::Effect* current(); // l'effet de la page montrée (nullptr : Options de fusion)
    // Un glisser sur l'image règle l'effet de la page montrée : décalage d'une ombre (PhotoCraft #5701), angle et distance du
    // satin (#14985), place du dégradé (#10763) ; phase du motif, avec l'outil Main seulement (#14966). shown reçoit la page
    // montrée à chaque changement (FxKind::Count : aucun effet)
    void attachImageDrag(std::function<bool()> hand, std::function<void(img::FxKind page)> shown);
    bool showsPattern() const { return shown_.kind == static_cast<int>(img::FxKind::PatternOverlay); }

private:
    struct Row {
        int kind = -1;       // -1 : Options de fusion ; -2 : Styles ; -3 / -4 : Contour / Texture du biseau
        int index = -1;      // rang dans state_.style.items, -1 si l'effet est absent
    };
    void rebuildList();
    void select(int kind, int index);
    void changed();          // un réglage a changé : aperçu
    void loadPage();         // remplit les commandes de la page avec l'effet choisi
    img::FxKind draggedKind() const; // l'effet de la page montrée qu'un glisser peut régler, sinon Count
    img::Effect& ensure();   // l'effet choisi, ajouté (coché) s'il était absent
    void keepLastEffects();
    void markLoaded();       // les effets en place : « Lier au calque » ne déplace pas leur motif
    void setLink(img::Effect& e, bool on);
    void buildPages();
    void blendCurves(class QGridLayout* g, const QStringList& modeChannels);
    void updateSwatch();

    State state_, start_;
    std::function<void(const State&)> preview_;
    std::function<void(img::FxKind)> pageShown_;
    std::array<img::Effect, static_cast<size_t>(img::FxKind::Count)> stash_{}; // effets absents : leurs réglages
    Row shown_;
    bool loading_ = false;
    bool skipClick_ = false; // une case vient d'être cochée : le clic qui suit ne change pas l'effet montré
    bool group_ = false;
    QVBoxLayout* left_ = nullptr;
    QLineEdit* name_ = nullptr;
    QString openedName_;
    QTreeWidget* list_ = nullptr;
    QStackedWidget* pages_ = nullptr;
    QCheckBox* previewBox_ = nullptr;
    QLabel* swatch_ = nullptr;
    std::vector<std::function<void()>> loaders_; // relisent l'effet dans les commandes
    std::array<QWidget*, static_cast<size_t>(img::FxKind::Count) + 4> pageOf_{};
};
