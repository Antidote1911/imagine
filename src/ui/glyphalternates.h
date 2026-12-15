// Variantes d'un caractère dans sa police (fonctions OpenType aalt, salt et ss01 à ss20), et le volet qui les montre
// sous un caractère sélectionné à la souris (Préférences › Texte, éteint au départ, comme dans PhotoCraft). Le volet ne
// fait que montrer : cliquer une variante ne change rien, dans PhotoCraft non plus.
#pragma once

#include "core/textlayer.h"

#include <QFrame>
#include <QGlyphRun>

#include <vector>

// Les formes que la police donne à la place de ch, sans doublon ; vide : aucune
std::vector<QGlyphRun> glyphAlternates(const img::CharStyle& style, const QString& ch);

class GlyphAlternatesFlyout : public QFrame {
    Q_OBJECT
public:
    static constexpr int kColumns = 4, kCell = 48;
    GlyphAlternatesFlyout(std::vector<QGlyphRun> glyphs, QWidget* parent);
    int count() const { return static_cast<int>(glyphs_.size()); }

protected:
    void paintEvent(QPaintEvent* e) override;

private:
    std::vector<QGlyphRun> glyphs_;
};
