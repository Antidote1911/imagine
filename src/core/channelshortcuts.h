// Numérotation des raccourcis du panneau Couches (PhotoCraft #14325 et #18436).
#pragma once

#include "document.h"

#include <algorithm>

namespace img {

enum class ChannelKeys { Standard, LegacyColor, LegacyGray };

inline ChannelKeys channelKeys(const PixelFormat& format, bool maskTarget, bool legacy)
{
    if (!legacy) return ChannelKeys::Standard;
    if (format.mode == ColorMode::Rgb) return ChannelKeys::LegacyColor;
    if (format.sample != SampleType::U8 || maskTarget) return ChannelKeys::Standard;
    if (format.mode == ColorMode::Grayscale) return ChannelKeys::LegacyGray;
    if (format.mode == ColorMode::Cmyk || format.mode == ColorMode::Lab) return ChannelKeys::LegacyColor;
    return ChannelKeys::Standard;
}

// Le chiffre 0 représente l'accent grave. Les numéros de commande restent ceux des touches modernes.
inline int channelSlot(ChannelKeys keys, int digit)
{
    if (digit < 0 || digit > 9) return -1;
    if (keys == ChannelKeys::Standard) return digit >= 2 ? digit : -1;
    if (digit == 0) return 2;
    return digit + (keys == ChannelKeys::LegacyGray ? 1 : 2);
}

// La ligne du masque de fusion ne décale jamais la numérotation des couches alpha.
inline std::optional<int> channelAtSlot(const Document& doc, int slot)
{
    if (slot == 2 && hasComposite(doc)) return -1;
    if (slot == 2 && loneChannel(doc) >= 0) return alphaBase(doc) + loneChannel(doc); // elle tient lieu de composite (PhotoCraft #28411)
    if (slot == 2 && std::ranges::count_if(doc.channels, &AlphaChannel::spot) > 1) return -1; // toutes les encres d'un document Multicouche (PhotoCraft #19850)
    if (slot < 3 || slot > 11) return std::nullopt;
    const int colors = panelColors(doc);
    if (slot - 3 < colors) return slot - 3;
    const int alpha = slot - 3 - colors;
    if (alpha >= static_cast<int>(doc.channels.size())) return std::nullopt;
    return alphaBase(doc) + alpha;
}

} // namespace img
