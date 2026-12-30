#pragma once

#include <QByteArray>
#include <QByteArrayView>
#include <QImage>

#include <cstdint>
#include <memory>
#include <vector>

namespace img {
struct FlatBands;
}

namespace imageio {

// Identifiant privé pour garder le même décodage EXIF et animé si Qt fournit aussi son module webp.
inline constexpr char kWebpFormat[] = "imagine-webp";
// Texte de l'image à écrire : sa résolution, en pixels par pouce
inline constexpr char kDensityKey[] = "imagine-resolution";
// et le bloc EXIF de la photo, en base 64, qui porte alors aussi la résolution
inline constexpr char kExifKey[] = "imagine-exif";

inline bool isWebp(QByteArrayView bytes)
{
    return bytes.size() >= 12 && bytes.startsWith("RIFF") && bytes.sliced(8, 4) == "WEBP";
}

// Une image RVB 8 bits, alpha droit, demandée par bandes ; qualité 100 : sans perte. Son profil est celui de l'image. Vide : refusée
QByteArray encodeWebp(const img::FlatBands& image, int quality, const QByteArray& xmp, const std::vector<uint8_t>& exif);

// Un WebP animé, sans perte, qui recommence sans fin ; images de même taille, transparence gardée
class WebpAnimation {
public:
    static constexpr int kMaxSide = 16383;
    explicit WebpAnimation(QSize size);
    ~WebpAnimation();
    bool add(const QImage& image, int atMs);  // montrée à partir de atMs
    QByteArray finish(int endMs);             // le fichier ; vide si une image a été refusée

private:
    struct Encoder;
    std::unique_ptr<Encoder> encoder_;
};

} // namespace imageio
