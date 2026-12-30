// Le sélecteur de couleurs de Photoshop : grand carré de couleur et bande verticale de la composante choisie (T, S,
// L, R, V, B ou Lab), aperçu « nouveau » sur « actuel », champs TSL, Lab, RVB, CMJN et hexadécimal, « Couleurs Web
// uniquement ». Remplace QColorDialog partout dans Imagine.
#pragma once

#include "core/readout.h"

#include <QDialog>
#include <QPointF>

#include <array>
#include <functional>
#include <memory>
#include <optional>

class FloatField;
class QCheckBox;
class QGridLayout;
class QLineEdit;
class QRadioButton;
class QSpinBox;
class QToolButton;

class ColorPickerDialog : public QDialog {
    Q_OBJECT
public:
    // Composante portée par la bande ; le carré montre les deux autres (Photoshop)
    enum class Channel { Hue, Saturation, Brightness, L, A, B, Red, Green, Blue };
    ColorPickerDialog(const QColor& initial, QWidget* parent, const QString& title);
    QColor color() const; // la couleur donnée, à sa précision, tant qu'aucune autre n'est choisie
    void setColor(const QColor& c);
    Channel channel() const { return channel_; }
    void setChannel(Channel c);
    // Encres CMJN (0 à 1) dont vient la couleur : saisies, prises d'une bibliothèque ou données ; rien pour une autre couleur
    std::optional<std::array<float, 4>> pickedInks() const;
    void setPickedInks(const std::array<float, 4>& inks); // avec sa couleur, déjà donnée
    // De même pour L (0 à 100), a et b (−128 à 127)
    std::optional<std::array<float, 3>> pickedLab() const;
    void setPickedLab(const std::array<float, 3>& lab);
    void chooseLab(const std::array<float, 3>& lab); // la couleur de ces valeurs, qu'il garde
    // Position dans le carré (0..1, 0..1, haut à gauche) et dans la bande (0 en haut, 1 en bas)
    QColor colorAtField(double x, double y) const;
    QColor colorAtStrip(double y) const;
    QColor banded(const QColor& c) const; // telle que le carré et la bande la montrent
    void pickField(double x, double y);
    void pickStrip(double y);
    QPointF fieldPosition() const;
    double stripPosition() const;
    // Encres du document ouvert, pour tous les sélecteurs ; nullptr : l'espace de travail
    static void setCmyk(std::shared_ptr<const img::CmykSpace> space);
    // Document 32 bits ouvert : les sélecteurs qui l'acceptent montrent R, V et B en virgule flottante, sans borne,
    // aux valeurs mêmes des pixels (PhotoCraft, PickerDomain::Float32)
    static void setLight(bool on);
    // Document Lab de 8 ou 16 bits ouvert : le sélecteur s'ouvre sur L au lieu du code hexadécimal (PhotoCraft #19716, #25355)
    static void setLab(bool on);
    // bounded : de 0 à 1, par pas de 0,01 (arrêts d'un dégradé, PickerDomain::BoundedFloat32)
    enum class Light { No, Free, Bounded };
    void useLight(bool bounded = false);
    // Alertes : la couleur proposée, vide sans alerte (hors Web : pas avec « Couleurs Web uniquement »)
    std::optional<QColor> printable() const;
    std::optional<QColor> webColor() const;
    // Comme QColorDialog::getColor : une couleur invalide si la boîte est annulée
    static QColor getColor(const QColor& initial, QWidget* parent, const QString& title, Light light = Light::No);
    // live reçoit chaque couleur montrée tant que la boîte est ouverte, puis initial à la fermeture, OK compris : l'appelant
    // pose alors la couleur rendue comme si elle arrivait d'un coup (PhotoCraft #9886)
    using Live = std::function<void(const QColor&)>;
    static QColor getColor(const QColor& initial, QWidget* parent, const QString& title, const Live& live, Light light = Light::No);
    static QColor getColor(const QColor& initial, QWidget* parent, const QString& title, bool light) { return getColor(initial, parent, title, light ? Light::Free : Light::No); }

    // Le premier plan et l'arrière-plan ont une même place : la boîte s'ouvre où la dernière des deux s'est fermée, ramenée
    // dans l'écran (PhotoCraft #19689)
    void shareToolPlace();

signals:
    void currentColorChanged(const QColor& color);

protected:
    void showEvent(QShowEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;
    bool eventFilter(QObject* object, QEvent* e) override;

private:
    QColor shown() const; // la couleur des champs, à 8 bits
    void fromHsb();      // h_, s_, v_ → rgb_
    void fromRgb();      // rgb_ → h_, s_, v_ (la teinte reste pour un gris)
    void lightFromRgb(); // rgb_ → light_
    void refresh();      // champs, carré, bande, aperçu
    double value(Channel c) const; // valeur de la composante, ramenée à 0..1
    QColor withValue(Channel c, double v) const;

    Channel channel_ = Channel::Hue;
    double h_ = 0, s_ = 0, v_ = 0; // 0..360, 0..1, 0..1
    bool hsbPicked_ = false;       // elles ont été choisies, et non calculées de la couleur
    std::array<int, 3> rgb_{0, 0, 0};
    QColor initial_, exact_;
    std::optional<QColor> opened_; // la couleur Web montrée à l'ouverture, à la place d'initial_
    bool floating_ = false;
    std::array<float, 3> light_{}; // valeurs du document 32 bits
    std::array<FloatField*, 3> floats_{};
    QGridLayout* grid_ = nullptr;
    bool syncing_ = false;
    bool shownOnce_ = false;
    bool held_ = false;       // le bouton est tenu dans le carré ou la bande
    bool holdsEnter_ = false; // cette Entrée vient de ramener un nombre dans sa plage
    QPointF shownPosition() const; // la place de la couleur dans le carré
    struct WebMark {
        Channel channel;
        QPointF shown, at;
    };
    std::optional<WebMark> webMark_;
    QWidget* typing_ = nullptr; // le champ en cours de saisie, que refresh() laisse tel quel
    QWidget *field_ = nullptr, *strip_ = nullptr, *newSwatch_ = nullptr, *oldSwatch_ = nullptr;
    std::array<QSpinBox*, 13> spins_{}; // T S L, L a b, R V B, C M J N
    std::array<QRadioButton*, 9> radios_{};
    std::array<double, 4> inks_{}; // encres saisies, gardées tant qu'elles donnent la couleur
    bool inked_ = false;           // elles ont été choisies, et non calculées de la couleur
    std::array<float, 3> lab_{};   // de même, L, a et b
    bool labPicked_ = false;
    void pickLab(const std::array<float, 3>& lab); // → rgb_
    QToolButton *gamutChip_ = nullptr, *webChip_ = nullptr;
    QLineEdit* hex_ = nullptr;
    QCheckBox* web_ = nullptr;
    friend class PickerField;
    friend class PickerStrip;
};
