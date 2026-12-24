// Variantes d'un caractère dans sa police (fonctions OpenType aalt, salt et ss01 à ss20), et le volet qui les montre
// sous un caractère sélectionné à la souris (Préférences › Texte, éteint au départ) ou à la demande (Afficher les variantes pour la
// sélection). Comme dans PhotoCraft, le premier ne fait que montrer ; un clic dans le second pose la variante.
#pragma once

#include "core/textlayer.h"

#include <QFrame>
#include <QGlyphRun>

#include <vector>

struct GlyphForm {
    QGlyphRun glyph;
    img::GlyphAlternate alternate; // ce qui la donne
};
// Les formes que la police donne à la place de ch, un seul caractère, sans doublon ; vide : aucune
std::vector<GlyphForm> glyphAlternates(const img::CharStyle& style, const QString& ch);

class GlyphAlternatesFlyout : public QFrame {
    Q_OBJECT
public:
    static constexpr int kColumns = 4, kCell = 48;
    GlyphAlternatesFlyout(std::vector<GlyphForm> glyphs, bool picks, QWidget* parent); // picks : un clic choisit
    int count() const { return static_cast<int>(glyphs_.size()); }
    QRect cell(int i) const { return {4 + i % kColumns * kCell, 4 + i / kColumns * kCell, kCell, kCell}; }

signals:
    void picked(const img::GlyphAlternate& alternate);

protected:
    void mousePressEvent(QMouseEvent* e) override;
    void paintEvent(QPaintEvent* e) override;

private:
    std::vector<GlyphForm> glyphs_;
    bool picks_;
};
