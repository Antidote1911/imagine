// Fichier › Ouvrir sous › Photoshop Raw : un fichier lu comme de simples octets de pixels, rangés comme le dit la boîte Options
// Photoshop Raw (PhotoCraft #14051).
#pragma once

#include "core/document.h"

#include <QString>

#include <optional>

class QWidget;

namespace rawbytes {

// Le début du format demandé à l'ouverture ; les réglages le suivent, et une action les garde
inline constexpr const char* kFormat = "psraw";

struct Layout {
    int width = 0, height = 0;
    int channels = 1; // 1 : niveaux de gris, 3 : RVB
    int depth = 8;    // 8 ou 16 bits
    bool ibm = false; // 16 bits : octet de poids faible d'abord
    bool interleaved = true;
    qint64 header = 0;

    qint64 bytes() const { return header + qint64(width) * height * channels * (depth / 8); }
    QString text() const;
};

// Un seul plan de 8 bits, carré si la taille du fichier le permet
Layout guess(qint64 size);
std::optional<Layout> layout(const QString& format);
bool read(const QString& path, const Layout& layout, img::Document& doc, QString& error);
std::optional<Layout> ask(QWidget* parent, const QString& path);

} // namespace rawbytes
