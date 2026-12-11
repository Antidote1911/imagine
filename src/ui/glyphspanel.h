// Panneau Glyphes de Photoshop : police et style, liste Afficher (police entière ou une catégorie de caractères),
// glyphes récemment utilisés, grille des caractères de la police, taille des cases. Un double-clic insère le
// caractère dans le texte en cours de saisie, sinon à la fin du calque de texte actif (règle de PhotoCraft).
#pragma once

#include <QWidget>

class QComboBox;
class QFontComboBox;
class QListWidget;
class QSlider;

class GlyphsPanel : public QWidget {
    Q_OBJECT
public:
    explicit GlyphsPanel(QWidget* parent = nullptr);
    void setFontFamily(const QString& family, const QString& style); // police du texte actif
    QListWidget* grid() const { return grid_; }
    QListWidget* recent() const { return recent_; }
    QComboBox* category() const { return category_; }
    QFontComboBox* family() const { return family_; }
    void addRecent(const QString& ch);

signals:
    void glyphChosen(const QString& ch);

private:
    void fill();       // les récents et la grille
    void fillRecent(); // les récents seuls (la grille garde ses cases pendant un double-clic)
    void fillStyles();
    QFont cellFont() const;

    QFontComboBox* family_ = nullptr;
    QComboBox *style_ = nullptr, *category_ = nullptr;
    QListWidget *grid_ = nullptr, *recent_ = nullptr;
    QSlider* zoom_ = nullptr;
    QStringList recentList_;
};
