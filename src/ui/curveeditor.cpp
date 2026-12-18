#include "curveeditor.h"

void paintHistogram(QPainter& p, const QRect& r, const std::array<int, 256>& hist, const QColor& color)
{
    int top = 0;
    for (int v : hist) top = std::max(top, v);
    if (top == 0) return;
    p.setPen(color);
    for (int i = 0; i < 256; ++i) {
        const int x = r.left() + i * r.width() / 256;
        const int h = static_cast<int>(std::lround(static_cast<double>(r.height()) * hist[i] / top));
        if (h) p.drawLine(x, r.bottom(), x, r.bottom() - h + 1);
    }
}
