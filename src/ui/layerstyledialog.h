// Boîte « Style de calque » de Photoshop : la liste des effets à gauche (cases à cocher, « + » pour les effets
// qui peuvent être plusieurs), les réglages de l'effet choisi au centre, OK, Annuler, Nouveau style… et Aperçu à
// droite. Chaque changement est montré tout de suite sur le calque.
#pragma once
#include <QWidget>
#include <QPainter>
#include <QMouseEvent>
#include <QLinearGradient>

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
class QStackedWidget;
class QTreeWidget;
class QTreeWidgetItem;

// Calque › Style de calque › Éclairage global… : angle et altitude ; preview à chaque changement
std::optional<img::GlobalLight> askGlobalLight(QWidget* parent, img::GlobalLight start, const std::function<void(img::GlobalLight)>& preview);
// Calque › Style de calque › Mise à l'échelle des effets… : le facteur (1 = 100 %)
std::optional<double> askScaleEffects(QWidget* parent, const std::function<void(double)>& preview);

// Curseur double de Fusion si : une barre du noir à la couleur de la couche, un triangle pour le point noir et un
// pour le point blanc ; Alt + glisser sépare un triangle en deux moitiés (comme dans Photoshop). Les valeurs sont
// écrites au-dessus (« 0 », « 20/60 »…).
class BlendIfSlider : public QWidget {
public:
    BlendIfSlider(std::function<void(const img::BlendRange&)> changed) : changed_(std::move(changed))
    {
        setMinimumSize(220, 40);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }
    void setRange(const img::BlendRange& r)
    {
        range_ = r;
        update();
    }
    const img::BlendRange& range() const { return range_; }
    void setColor(const QColor& c)
    {
        color_ = c;
        update();
    }
    // Pour les tests : glisse une moitié (0, 1 : point noir ; 2, 3 : point blanc) à une valeur
    void dragHalf(int half, int value, bool split)
    {
        grab_ = half;
        split_ = split;
        moveTo(value);
        grab_ = -1;
    }

protected:
    QRect bar() const { return QRect(6, 16, width() - 12, 10); }
    int xOf(int v) const { return bar().left() + v * (bar().width() - 1) / 255; }
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRect b = bar();
        QLinearGradient g(b.topLeft(), b.topRight());
        g.setColorAt(0, Qt::black);
        g.setColorAt(1, color_);
        p.fillRect(b, g);
        p.setPen(palette().color(QPalette::Mid));
        p.drawRect(b.adjusted(0, 0, -1, -1));
        const auto text = [](uint8_t a, uint8_t c) { return a == c ? QString::number(a) : QStringLiteral("%1/%2").arg(a).arg(c); };
        p.setPen(palette().color(isEnabled() ? QPalette::WindowText : QPalette::PlaceholderText));
        p.drawText(QRect(0, 0, width() / 2, 14), Qt::AlignLeft | Qt::AlignVCenter, text(range_.black[0], range_.black[1]));
        p.drawText(QRect(width() / 2, 0, width() / 2, 14), Qt::AlignRight | Qt::AlignVCenter, text(range_.white[0], range_.white[1]));
        const auto tri = [&](int v, bool dark, int half) {
            const int x = xOf(v), y = b.bottom() + 2;
            QPolygon t;
            if (half < 0) t << QPoint(x, y) << QPoint(x - 5, y + 8) << QPoint(x + 5, y + 8);
            else if (half == 0) t << QPoint(x, y) << QPoint(x - 5, y + 8) << QPoint(x, y + 8);
            else t << QPoint(x, y) << QPoint(x, y + 8) << QPoint(x + 5, y + 8);
            p.setPen(QColor(150, 150, 150));
            p.setBrush(dark ? Qt::black : Qt::white);
            p.drawPolygon(t);
        };
        if (range_.black[0] == range_.black[1]) tri(range_.black[0], true, -1);
        else {
            tri(range_.black[0], true, 0);
            tri(range_.black[1], true, 1);
        }
        if (range_.white[0] == range_.white[1]) tri(range_.white[0], false, -1);
        else {
            tri(range_.white[0], false, 0);
            tri(range_.white[1], false, 1);
        }
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        const int x = static_cast<int>(e->position().x());
        const int v[4] = {range_.black[0], range_.black[1], range_.white[0], range_.white[1]};
        int best = 0;
        for (int k = 1; k < 4; ++k)
            if (std::abs(xOf(v[k]) - x) < std::abs(xOf(v[best]) - x) ||
                (std::abs(xOf(v[k]) - x) == std::abs(xOf(v[best]) - x) && (k >= 2) == (x > xOf(v[best])))) best = k;
        // Un triangle entier : la moitié du côté où l'on tire (les deux bougent ensemble sans Alt)
        if (v[best] == v[best ^ 1] && (best ^ 1) != best) best = (best & 2) | (x > xOf(v[best]) ? 1 : 0);
        grab_ = best;
        split_ = e->modifiers() & Qt::AltModifier;
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (grab_ < 0) return;
        const int v = ((static_cast<int>(e->position().x()) - bar().left()) * 255 + (bar().width() - 1) / 2) / std::max(1, bar().width() - 1);
        moveTo(v);
    }
    void mouseReleaseEvent(QMouseEvent*) override { grab_ = -1; }

private:
    void moveTo(int v)
    {
        uint8_t* pt = grab_ < 2 ? range_.black : range_.white;
        const int half = grab_ & 1;
        const bool joined = pt[0] == pt[1];
        // Bornes : point noir ≤ point blanc
        const int lo = grab_ < 2 ? 0 : range_.black[1];
        const int hi = grab_ < 2 ? range_.white[0] : 255;
        v = std::clamp(v, lo, hi);
        if (joined && !split_) pt[0] = pt[1] = static_cast<uint8_t>(v);
        else {
            pt[half] = static_cast<uint8_t>(v);
            if (pt[0] > pt[1]) pt[half ^ 1] = pt[half];
        }
        update();
        if (changed_) changed_(range_);
    }
    img::BlendRange range_;
    QColor color_ = Qt::white;
    std::function<void(const img::BlendRange&)> changed_;
    int grab_ = -1;
    bool split_ = false;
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
        img::ColorMode mode = img::ColorMode::Rgb; // du document : ses couches (Couches, Fusion si)
    };
    // page : un type d'effet (le premier de ce type), ou std::nullopt pour « Options de fusion »
    LayerStyleDialog(QWidget* parent, State start, std::optional<img::FxKind> page, std::function<void(const State&)> preview, bool group = false);
    const State& state() const { return state_; }

    // Pour les tests et les commandes du menu : montre la page d'un effet (l'ajoute s'il est absent et check)
    void showEffect(img::FxKind kind, bool check);
    void showBlendingOptions();
    img::Effect* current(); // l'effet de la page montrée (nullptr : Options de fusion)

private:
    struct Row {
        int kind = -1;       // -1 : Options de fusion ; -2 : Styles ; -3 / -4 : Contour / Texture du biseau
        int index = -1;      // rang dans state_.style.items, -1 si l'effet est absent
    };
    void rebuildList();
    void select(int kind, int index);
    void changed();          // un réglage a changé : aperçu
    void loadPage();         // remplit les commandes de la page avec l'effet choisi
    img::Effect& ensure();   // l'effet choisi, ajouté (coché) s'il était absent
    void keepLastEffects();
    void markLoaded();       // les effets en place : « Lier au calque » ne déplace pas leur motif
    void setLink(img::Effect& e, bool on);
    void buildPages();
    void updateSwatch();

    State state_, start_;
    std::function<void(const State&)> preview_;
    std::array<img::Effect, static_cast<size_t>(img::FxKind::Count)> stash_{}; // effets absents : leurs réglages
    Row shown_;
    bool loading_ = false;
    bool skipClick_ = false; // une case vient d'être cochée : le clic qui suit ne change pas l'effet montré
    bool group_ = false;
    QTreeWidget* list_ = nullptr;
    QStackedWidget* pages_ = nullptr;
    QCheckBox* previewBox_ = nullptr;
    QLabel* swatch_ = nullptr;
    std::vector<std::function<void()>> loaders_; // relisent l'effet dans les commandes
    std::array<QWidget*, static_cast<size_t>(img::FxKind::Count) + 4> pageOf_{};
};
