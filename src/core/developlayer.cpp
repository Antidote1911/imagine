#include "developlayer.h"

#include "camerasettings.h"
#include "color.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace img {

bool developNeedsFrame(const CameraRaw& p)
{
    return p.highlights != 0 || p.shadows != 0 || p.whites != 0 || p.blacks != 0 || p.texture != 0 || p.clarity != 0 || p.dehaze != 0 ||
           p.sharpenAmount != 0 || p.noiseLuminance != 0 || p.noiseColor != 0 || p.vignetteAmount != 0;
}

CameraRaw boundedDevelop(CameraRaw p)
{
    p.encodingGamma = 0;
    for (const CrField& f : crFields(p)) *f.value = std::clamp(*f.value, f.min, f.max);
    return p;
}

void developLayer(std::array<float, 4>* px, const CameraRaw& p, const DevelopPart& part)
{
    if (part.w <= 0 || part.h <= 0 || p.isIdentity()) return;
    const size_t n = static_cast<size_t>(part.w) * static_cast<size_t>(part.h);
    std::vector<float> rgba(n * 4);
    for (size_t i = 0; i < n; ++i) std::copy_n(px[i].data(), 4, &rgba[i * 4]);
    CrInputs in;
    in.seed = part.seed;
    in.pixelScale = std::ldexp(1.f, -part.reduced);
    in.encodingGamma = part.gamma;
    in.originX = part.x;
    in.originY = part.y;
    in.shown = part.shown;
    cameraRawDevelop(rgba, part.w, part.h, p, in, part.hdr);
    for (size_t i = 0; i < n; ++i) {
        if (!(px[i][3] > 0)) continue;
        const float* q = &rgba[i * 4];
        if (part.gray) std::fill_n(px[i].begin(), 3, rgbToGray({q[0], q[1], q[2]}));
        else std::copy_n(q, 3, px[i].begin());
    }
}

} // namespace img
