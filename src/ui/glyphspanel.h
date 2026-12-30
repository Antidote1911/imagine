// Panneau Glyphes de Photoshop : police et style, liste Afficher (police entière ou une catégorie de caractères),
// glyphes récemment utilisés, grille des caractères de la police, chacun suivi de ses variantes OpenType, taille des cases. Un double-clic
// insère le glyphe dans le texte en cours de saisie, sinon à la fin du calque de texte actif (règle de PhotoCraft).
#pragma once

#include "opentype.h"

#include <QAbstractListModel>
#include <QFont>
#include <QWidget>

class QComboBox;
class QFontComboBox;
class QListView;
class QListWidget;
class QMenu;
class QSlider;

// D'où vient un glyphe choisi : la variante et la police du panneau, que le glyphe apporte quand le texte en a une autre
// (PhotoCraft #30288) ; family vide : celle du texte
struct GlyphSource {
    std::optional<img::GlyphAlternate> alternate;
    QString family, style;
    bool recent = false; // un récent garde sa police, que le système ait ou non celle du texte
    // Ce qui change au style du texte qui le reçoit
    img::CharPatch change(const img::CharStyle& at) const;
};

// Les cases de la grille. Une police peut en avoir plus de cent mille : seules celles à l'écran sont préparées
class GlyphsModel : public QAbstractListModel {
    Q_OBJECT
public:
    enum Role { AlternateRole = Qt::UserRole + 1, GlyphIdRole }; // Qt::UserRole : le caractère, absent si GlyphIdRole donne un identifiant
    using QAbstractListModel::QAbstractListModel;
    int rowCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : static_cast<int>(glyphs_.size()); }
    QVariant data(const QModelIndex& index, int role) const override;
    void setGlyphs(std::vector<FontGlyph> glyphs, const QFont& font);
    void setFont(const QFont& font);
    const std::vector<FontGlyph>& glyphs() const { return glyphs_; }

private:
    std::vector<FontGlyph> glyphs_;
    QFont font_;
};

class GlyphsPanel : public QWidget {
    Q_OBJECT
public:
    explicit GlyphsPanel(QWidget* parent = nullptr);
    void setFontFamily(const QString& family, const QString& style); // police du texte actif
    void setEditing(bool on);             // une police choisie pendant la saisie reste au panneau jusqu'à sa fin (PhotoCraft #30291)
    void setSelection(const QString& ch); // caractère dont « Variantes pour la sélection » montre les variantes ; vide : aucun
    QListView* grid() const { return grid_; }
    QListWidget* recent() const { return recent_; }
    QComboBox* category() const { return category_; }
    QFontComboBox* family() const { return family_; }
    QComboBox* style() const { return style_; }
    void addRecent(const QString& ch, const GlyphSource& source);
    void fillMenu(QMenu& menu); // tri de la grille, récents à effacer (PhotoCraft #30300)

signals:
    void glyphChosen(const QString& ch, const GlyphSource& source);
    void refused(const QString& message);
    void faceChosen(const QString& family, const QString& style); // un seul des deux ; hors saisie

protected:
    void showEvent(QShowEvent* e) override;

private:
    void fill();       // les récents et la grille, à la prochaine ouverture si le panneau est fermé
    void resizeCells();
    void scaleGlyphs(int step); // dans leurs cases, qui gardent leur taille (PhotoCraft #30332) ; 0 : l'état des boutons
    void fillRecent(); // les récents seuls (la grille garde ses cases pendant un double-clic)
    void fillStyles();
    void setUnicodeOrder(bool on);
    QFont cellFont(const QString& family, const QString& style, int cell = 0) const; // cell 0 : le curseur de taille
    QFont cellFont() const;

    QFontComboBox* family_ = nullptr;
    QComboBox *style_ = nullptr, *category_ = nullptr;
    QListView* grid_ = nullptr;
    GlyphsModel* model_ = nullptr;
    QListWidget* recent_ = nullptr;
    QString selected_;
    bool stale_ = true;
    bool unicodeOrder_ = false; // sinon par identifiant de glyphe
    bool editing_ = false, held_ = false;
    QSlider* zoom_ = nullptr;
    class QToolButton *shrink_ = nullptr, *grow_ = nullptr;
    int scale_ = 100; // en % de la taille ordinaire, 50 à 150
    QStringList recentList_;
};
