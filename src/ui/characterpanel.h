// Panneau Caractère de Photoshop : police, style, corps, interlignage, crénage, approche, échelles verticale et
// horizontale, décalage de la ligne de base, couleur, boutons de style (Faux gras… Barré), OpenType, langue et
// lissage. Il montre et change les réglages de l'outil Texte (ToolState::text) ; la fenêtre les applique au texte
// en cours de saisie ou au calque de texte actif.
#pragma once

#include <QString>
#include <QWidget>

#include <string>
#include <utility>
#include <vector>

struct ToolState;
class QComboBox;
class QDoubleSpinBox;
class QFontComboBox;
class QGridLayout;
class QMenu;
class QToolButton;

namespace img {
struct TextContent;
}

class CharacterPanel : public QWidget {
    Q_OBJECT
public:
    explicit CharacterPanel(ToolState* tools, QWidget* parent = nullptr, bool properties = false);
    QComboBox* antialiasBox() const { return antialias_; }
    void refresh(); // les réglages de l'outil Texte dans les champs
    // Calque de texte ou saisie en cours : le menu du panneau en dépend
    void setTarget(bool text, bool editing, bool vertical = false);
    void setDocument(bool open) { document_ = open; }
    void bindJapaneseFeatures(QAction* metrics, QAction* kana, QAction* italics);
    void fillMenu(QMenu& menu); // menu du panneau (clic droit), dans l'ordre de PhotoCraft

    // Pour les tests
    QComboBox* sizeBox() const { return size_; }
    QComboBox* leadingBox() const { return leading_; }
    QComboBox* trackingBox() const { return tracking_; }
    QComboBox* kerningBox() const { return kerning_; }
    QComboBox* languageBox() const { return language_; }
    QComboBox* digitsBox() const { return digits_; }
    // Les langues du texte : étiquette BCP 47 et nom, dans l'ordre de PhotoCraft
    static std::vector<std::pair<const char*, QString>> textLanguages();
    QDoubleSpinBox* verticalScale() const { return vscale_; }
    QDoubleSpinBox* horizontalScale() const { return hscale_; }
    QDoubleSpinBox* baselineShift() const { return shift_; }
    QDoubleSpinBox* tsumeBox() const { return tsume_; }
    QToolButton* openTypeButton(int k) const { return openType_[k]; } // Ligatures standard… Italiques romains
    QToolButton* styleButton(int k) const { return styles_[k]; } // Faux gras, Faux italique, Capitales, Petites capitales, Exposant, Indice, Souligné, Barré

signals:
    void familyHovered(const QString& family);
    void textColorTried(const QColor& color); // sélecteur de couleurs du texte ouvert ; invalide : l'essai finit
    void changed();
    void orientationRequested();

protected:
    void contextMenuEvent(QContextMenuEvent* e) override;

private:
    void read(); // les champs dans les réglages de l'outil Texte
    QString sizeText() const; // tels que les champs les montrent
    QString leadingText() const;
    QString kerningText() const;
    QString trackingText() const;
    void fillStyles();
    void refreshAxes(); // curseurs des axes de la police choisie, si elle est variable

    ToolState* tools_;
    QFontComboBox* family_ = nullptr;
    QComboBox *style_ = nullptr, *size_ = nullptr, *leading_ = nullptr, *kerning_ = nullptr, *tracking_ = nullptr, *antialias_ = nullptr,
              *language_ = nullptr, *digits_ = nullptr;
    QDoubleSpinBox *vscale_ = nullptr, *hscale_ = nullptr, *shift_ = nullptr, *tsume_ = nullptr;
    QWidget* tsumeRow_ = nullptr; // absent de Propriétés
    // Axes de police variable : un curseur et un champ par axe, refaits quand les axes changent
    struct Axis {
        std::string tag;
        double min = 0, max = 0;
        class QSlider* slider = nullptr;
        QDoubleSpinBox* value = nullptr;
    };
    QWidget* axesBox_ = nullptr;
    QGridLayout* axesGrid_ = nullptr;
    std::vector<Axis> axes_;
    QString axesKey_;
    QToolButton* color_ = nullptr;
    QToolButton* styles_[8] = {};
    QToolButton* openType_[11] = {};
    bool syncing_ = false, text_ = false, editing_ = false, vertical_ = false, document_ = false;
};
