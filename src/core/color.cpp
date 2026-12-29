#include "color.h"

#include "iccdata.h"
#include "parallel.h"

#include <lcms2.h>

#include <cmath>
#include <cstring>
#include <string_view>
#include <map>
#include <mutex>
#include <tuple>

namespace img {

namespace {
constexpr int kGrid3 = 33, kGrid4 = 17; // points par axe des tables à 3 et 4 entrées (PhotoCraft)
constexpr int kCurveIn = 4096;          // intervalles des courbes d'entrée
constexpr int kCurveOut = 4096;         // valeurs des courbes de sortie
constexpr double kD50[3] = {0.9642, 1.0, 0.8249};
constexpr double kPerceptualBlack = 0.0034731; // noir de référence des profils ICC v4 (rendu perceptif)

float unit(float v) { return v < 0.f || std::isnan(v) ? 0.f : v > 1.f ? 1.f : v; }

uint64_t hashBytes(const std::vector<uint8_t>& b)
{
    uint64_t h = 1469598103934665603ull;
    for (const uint8_t v : b) h = (h ^ v) * 1099511628211ull;
    return h;
}

cmsUInt32Number formatOf(IccSpace s)
{
    switch (s) {
    case IccSpace::Rgb: return TYPE_RGB_FLT;
    case IccSpace::Cmyk: return TYPE_CMYK_FLT;
    case IccSpace::Gray: return TYPE_GRAY_FLT;
    default: return TYPE_Lab_FLT;
    }
}

// Des valeurs normalisées à celles de LittleCMS (encres en %, Lab en unités) et retour
void toLcms(IccSpace s, const float* in, float* out)
{
    if (s == IccSpace::Cmyk)
        for (int i = 0; i < 4; ++i) out[i] = in[i] * 100.f;
    else if (s == IccSpace::Lab) {
        out[0] = in[0] * 100.f;
        out[1] = in[1] * 255.f - 128.f;
        out[2] = in[2] * 255.f - 128.f;
    } else
        for (int i = 0; i < (s == IccSpace::Gray ? 1 : 3); ++i) out[i] = in[i];
}
void fromLcms(IccSpace s, const float* in, float* out)
{
    if (s == IccSpace::Cmyk)
        for (int i = 0; i < 4; ++i) out[i] = in[i] / 100.f;
    else if (s == IccSpace::Lab) {
        out[0] = in[0] / 100.f;
        out[1] = (in[1] + 128.f) / 255.f;
        out[2] = (in[2] + 128.f) / 255.f;
    } else
        for (int i = 0; i < (s == IccSpace::Gray ? 1 : 3); ++i) out[i] = in[i];
}

cmsUInt32Number lcmsIntent(RenderingIntent i)
{
    // Colorimétrie absolue : les tables colorimétriques, l'échelle des blancs est appliquée par ColorTransform
    if (i == RenderingIntent::Perceptual) return INTENT_PERCEPTUAL;
    if (i == RenderingIntent::Saturation) return INTENT_SATURATION;
    return INTENT_RELATIVE_COLORIMETRIC;
}

constexpr cmsUInt32Number kFlags = cmsFLAGS_NOCACHE | cmsFLAGS_NOOPTIMIZE;

cmsHPROFILE xyzProfile()
{
    static const cmsHPROFILE p = [] {
        const cmsHPROFILE h = cmsCreateXYZProfile();
        cmsSetProfileVersion(h, 2.1); // sinon LittleCMS impose sa compensation du point noir au rendu perceptif
        return h;
    }();
    return p;
}

bool invert3(const std::array<double, 9>& m, std::array<double, 9>& o)
{
    const double d = m[0] * (m[4] * m[8] - m[5] * m[7]) - m[1] * (m[3] * m[8] - m[5] * m[6]) + m[2] * (m[3] * m[7] - m[4] * m[6]);
    if (!std::isfinite(d) || std::abs(d) < 1e-12) return false;
    o = {(m[4] * m[8] - m[5] * m[7]) / d, (m[2] * m[7] - m[1] * m[8]) / d, (m[1] * m[5] - m[2] * m[4]) / d,
         (m[5] * m[6] - m[3] * m[8]) / d, (m[0] * m[8] - m[2] * m[6]) / d, (m[2] * m[3] - m[0] * m[5]) / d,
         (m[3] * m[7] - m[4] * m[6]) / d, (m[1] * m[6] - m[0] * m[7]) / d, (m[0] * m[4] - m[1] * m[3]) / d};
    return true;
}

// Couleurs primaires (colonnes, en XYZ) et courbes d'un profil RVB à matrice
bool matrixProfile(cmsHPROFILE h, std::array<double, 9>& m, cmsToneCurve* curves[3])
{
    const cmsTagSignature col[3] = {cmsSigRedColorantTag, cmsSigGreenColorantTag, cmsSigBlueColorantTag};
    const cmsTagSignature trc[3] = {cmsSigRedTRCTag, cmsSigGreenTRCTag, cmsSigBlueTRCTag};
    for (int i = 0; i < 3; ++i) {
        const auto* c = static_cast<const cmsCIEXYZ*>(cmsReadTag(h, col[i]));
        curves[i] = static_cast<cmsToneCurve*>(cmsReadTag(h, trc[i]));
        if (!c || !curves[i]) return false;
        m[static_cast<size_t>(i)] = c->X;
        m[static_cast<size_t>(i) + 3] = c->Y;
        m[static_cast<size_t>(i) + 6] = c->Z;
    }
    return true;
}

// Antécédent de y par une courbe croissante
double inverseAt(const cmsToneCurve* c, double y)
{
    double lo = 0, hi = 1;
    if (cmsEvalToneCurveFloat(c, 0.f) >= y) return 0;
    if (cmsEvalToneCurveFloat(c, 1.f) <= y) return 1;
    for (int i = 0; i < 30; ++i) {
        const double mid = (lo + hi) / 2;
        (cmsEvalToneCurveFloat(c, static_cast<float>(mid)) < y ? lo : hi) = mid;
    }
    return (lo + hi) / 2;
}

float lookup(const float* t, int n, float x) // n intervalles ; hors de [0, 1], prolonge le segment du bout
{
    const float p = x * static_cast<float>(n);
    const int i = std::min(static_cast<int>(std::max(0.f, std::floor(p))), n - 1);
    return t[i] + (t[i + 1] - t[i]) * (p - static_cast<float>(i));
}

void mulAdd(const std::array<double, 9>& a, const double v[3], double o[3])
{
    for (int r = 0; r < 3; ++r) {
        const size_t k = static_cast<size_t>(r) * 3;
        o[r] = a[k] * v[0] + a[k + 1] * v[1] + a[k + 2] * v[2];
    }
}
} // namespace

// ---------------------------------------------------------------- échantillons

// ---------------------------------------------------------------- formules

float srgbToLinear(float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); }
float linearToSrgb(float v) { return v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1.f / 2.4f) - 0.055f; }

float toPsdComponent(float coded) { return coded >= 0 && coded <= 1 ? coded : srgbToLinear(coded); }
float fromPsdComponent(float v) { return v >= 0 && v <= 1 ? v : linearToSrgb(v); }

std::array<float, 3> srgbToLab(const std::array<float, 3>& rgb)
{
    const float r = srgbToLinear(rgb[0]), g = srgbToLinear(rgb[1]), b = srgbToLinear(rgb[2]);
    const float x = 0.436074f * r + 0.385064f * g + 0.143080f * b;
    const float y = 0.222504f * r + 0.716878f * g + 0.060618f * b;
    const float z = 0.013932f * r + 0.097104f * g + 0.714173f * b;
    const auto f = [](float t) {
        constexpr float d = 6.f / 29.f;
        return t > d * d * d ? std::cbrt(t) : t / (3.f * d * d) + 4.f / 29.f;
    };
    const float fx = f(x / 0.96422f), fy = f(y), fz = f(z / 0.82521f);
    return {116.f * fy - 16.f, 500.f * (fx - fy), 200.f * (fy - fz)};
}

std::array<float, 3> labToSrgb(const std::array<float, 3>& lab)
{
    const float fy = (lab[0] + 16.f) / 116.f, fx = fy + lab[1] / 500.f, fz = fy - lab[2] / 200.f;
    const auto inv = [](float t) {
        constexpr float d = 6.f / 29.f;
        return t > d ? t * t * t : 3.f * d * d * (t - 4.f / 29.f);
    };
    const float x = inv(fx) * 0.96422f, y = inv(fy), z = inv(fz) * 0.82521f;
    return {linearToSrgb(unit(3.133856f * x - 1.616867f * y - 0.490615f * z)), linearToSrgb(unit(-0.978768f * x + 1.916142f * y + 0.033454f * z)),
            linearToSrgb(unit(0.071945f * x - 0.228991f * y + 1.405243f * z))};
}

// ---------------------------------------------------------------- profils

IccProfile::~IccProfile()
{
    if (handle_) cmsCloseProfile(handle_);
}

IccProfilePtr IccProfile::parse(const std::vector<uint8_t>& bytes)
{
    if (bytes.size() < 128 || bytes.size() > (64u << 20)) return nullptr;
    static std::mutex lock;
    static std::map<uint64_t, std::weak_ptr<const IccProfile>> cache;
    const uint64_t hash = hashBytes(bytes);
    const std::lock_guard guard(lock);
    if (const auto it = cache.find(hash); it != cache.end())
        if (IccProfilePtr p = it->second.lock(); p && p->bytes_ == bytes) return p;
    static const bool quiet = [] {
        cmsSetLogErrorHandler([](cmsContext, cmsUInt32Number, const char*) {});
        return true;
    }();
    (void)quiet;
    std::shared_ptr<IccProfile> p(new IccProfile);
    p->bytes_ = bytes;
    p->hash_ = hash;
    p->handle_ = cmsOpenProfileFromMem(p->bytes_.data(), static_cast<cmsUInt32Number>(p->bytes_.size()));
    if (!p->handle_) return nullptr;
    switch (cmsGetColorSpace(p->handle_)) {
    case cmsSigRgbData: p->space_ = IccSpace::Rgb; break;
    case cmsSigCmykData: p->space_ = IccSpace::Cmyk; break;
    case cmsSigGrayData: p->space_ = IccSpace::Gray; break;
    case cmsSigLabData: p->space_ = IccSpace::Lab; break;
    default: break;
    }
    p->channels_ = p->space_ == IccSpace::Gray ? 1 : p->space_ == IccSpace::Cmyk ? 4 : 3;
    p->versionMajor_ = static_cast<int>(cmsGetProfileVersion(p->handle_));
    p->lut_ = cmsIsTag(p->handle_, cmsSigAToB0Tag) || cmsIsTag(p->handle_, cmsSigAToB1Tag) || cmsIsTag(p->handle_, cmsSigAToB2Tag);
    cmsSetProfileVersion(p->handle_, 2.4); // voir xyzProfile()
    p->output_ = cmsIsMatrixShaper(p->handle_) || p->space_ == IccSpace::Gray || cmsIsTag(p->handle_, cmsSigBToA0Tag) ||
                 cmsIsTag(p->handle_, cmsSigBToA1Tag);
    char text[512] = {};
    cmsGetProfileInfoUTF8(p->handle_, cmsInfoDescription, "en", "US", text, sizeof text - 1);
    p->description_ = text;
    for (const cmsTagSignature tag : {cmsSigRedTRCTag, cmsSigGreenTRCTag, cmsSigBlueTRCTag}) {
        auto* c = static_cast<cmsToneCurve*>(cmsReadTag(p->handle_, p->space_ == IccSpace::Gray ? cmsSigGrayTRCTag : tag));
        if (!c) break;
        p->curve_[static_cast<size_t>(p->curves_++)] = c;
        if (p->space_ == IccSpace::Gray) break;
    }
    p->linear_ = p->sameCurves_ = p->curves_ > 0;
    if (p->space_ == IccSpace::Gray && p->curves_ == 1 && !p->lut_ && !cmsIsTag(p->handle_, cmsSigBToA0Tag) && !cmsIsTag(p->handle_, cmsSigBToA1Tag) &&
        !cmsIsTag(p->handle_, cmsSigBToA2Tag) && cmsGetToneCurveParametricType(static_cast<const cmsToneCurve*>(p->curve_[0])) == 1)
        p->grayGamma_ = -std::log2(p->decode(0, 0.5f));
    for (int k = 0; k < p->curves_; ++k)
        for (int i = 0; i <= 64; ++i) {
            const float x = static_cast<float>(i) / 64.f, y = p->decode(k, x);
            p->linear_ = p->linear_ && std::abs(y - x) < 1e-4f;
            p->sameCurves_ = p->sameCurves_ && y == p->decode(0, x);
        }
    cache[hash] = p;
    return p;
}

float IccProfile::decode(int c, float v) const
{
    return cmsEvalToneCurveFloat(static_cast<const cmsToneCurve*>(curve_[static_cast<size_t>(std::min(c, std::max(0, curves_ - 1)))]), v);
}

bool sameColors(const IccProfilePtr& a, const IccProfilePtr& b)
{
    if (a == b || (a && b && a->bytes() == b->bytes())) return true;
    if (!a || !b || a->space() != b->space() || a->space() == IccSpace::Other) return false;
    static std::mutex lock;
    static std::map<std::pair<uint64_t, uint64_t>, bool> known; // demandé à chaque mise à jour des onglets
    const std::pair<uint64_t, uint64_t> key = std::minmax({a->hash(), b->hash()});
    {
        const std::lock_guard guard(lock);
        if (const auto it = known.find(key); it != known.end()) return it->second;
    }
    const IccProfilePtr lab = IccProfile::builtin("lab-d50");
    const auto ta = ColorTransform::make(a, lab, RenderingIntent::RelativeColorimetric, false),
               tb = ColorTransform::make(b, lab, RenderingIntent::RelativeColorimetric, false);
    bool same = ta && tb;
    const int n = a->channels(), steps = n <= 3 ? 17 : 9;
    int count = 1;
    for (int i = 0; i < n; ++i) count *= steps;
    for (int i = 0; i < count && same; ++i) {
        float in[4] = {}, la[3], lb[3];
        for (int k = 0, rest = i; k < n; ++k, rest /= steps) in[k] = static_cast<float>(rest % steps) / static_cast<float>(steps - 1);
        ta->exact(in, la);
        tb->exact(in, lb);
        const double l = (la[0] - lb[0]) * 100.0, x = (la[1] - lb[1]) * 255.0, y = (la[2] - lb[2]) * 255.0;
        same = l * l + x * x + y * y <= 0.25;
    }
    const std::lock_guard guard(lock);
    return known[key] = same;
}

IccProfilePtr withCurve(const IccProfilePtr& p, bool linear, const std::string& description)
{
    if (!p || !p->curves_ || (p->space_ == IccSpace::Rgb && !cmsIsTag(p->handle_, cmsSigRedColorantTag))) return nullptr;
    const cmsHPROFILE h = cmsOpenProfileFromMem(p->bytes_.data(), static_cast<cmsUInt32Number>(p->bytes_.size()));
    if (!h) return nullptr;
    const cmsFloat64Number srgb[5] = {2.4, 1 / 1.055, 0.055 / 1.055, 1 / 12.92, 0.04045};
    cmsToneCurve* c = linear ? cmsBuildGamma(nullptr, 1.0) : cmsBuildParametricToneCurve(nullptr, 4, srgb);
    if (!linear) cmsSetProfileVersion(h, 4.3); // une courbe paramétrique
    if (p->space_ == IccSpace::Gray) cmsWriteTag(h, cmsSigGrayTRCTag, c);
    else
        for (const cmsTagSignature t : {cmsSigRedTRCTag, cmsSigGreenTRCTag, cmsSigBlueTRCTag}) cmsWriteTag(h, t, c);
    for (const cmsTagSignature t : {cmsSigAToB0Tag, cmsSigAToB1Tag, cmsSigAToB2Tag, cmsSigBToA0Tag, cmsSigBToA1Tag, cmsSigBToA2Tag})
        if (cmsIsTag(h, t)) cmsWriteTag(h, t, nullptr);
    cmsMLU* text = cmsMLUalloc(nullptr, 1);
    cmsMLUsetUTF8(text, "en", "US", description.c_str());
    cmsWriteTag(h, cmsSigProfileDescriptionTag, text);
    cmsMLUfree(text);
    cmsFreeToneCurve(c);
    cmsUInt32Number size = 0;
    std::vector<uint8_t> bytes;
    if (cmsSaveProfileToMem(h, nullptr, &size)) {
        bytes.resize(size);
        if (!cmsSaveProfileToMem(h, bytes.data(), &size)) bytes.clear();
    }
    cmsCloseProfile(h);
    return IccProfile::parse(bytes);
}

IccProfilePtr linearGray()
{
    static const IccProfilePtr p = withCurve(IccProfile::builtin("sgray"), true, "Linear Gray (PhotoCraft)");
    return p;
}

IccProfilePtr linearRgb(const std::array<float, 8>& xy)
{
    const auto near = [&](const std::array<float, 8>& known) {
        for (size_t i = 0; i < 8; ++i)
            if (!(std::fabs(xy[i] - known[i]) < 0.002f)) return false;
        return true;
    };
    if (near({0.64f, 0.33f, 0.3f, 0.6f, 0.15f, 0.06f, 0.3127f, 0.329f})) return IccProfile::builtin("linear-srgb");
    if (near({0.713f, 0.293f, 0.165f, 0.83f, 0.128f, 0.044f, 0.32168f, 0.33767f})) return IccProfile::builtin("aces-cg");
    for (size_t i = 0; i < 8; ++i)
        if (!std::isfinite(xy[i]) || std::fabs(xy[i]) > 2 || (i % 2 && std::fabs(xy[i]) < 1e-3f)) return nullptr;
    // Un triangle plat, ou un blanc en dehors, ne décrit aucun espace
    const auto side = [&](size_t a, size_t b, size_t c) {
        return (double(xy[b]) - xy[a]) * (double(xy[c + 1]) - xy[a + 1]) - (double(xy[b + 1]) - xy[a + 1]) * (double(xy[c]) - xy[a]);
    };
    const double area = side(0, 2, 4);
    if (std::fabs(area) < 1e-4) return nullptr;
    for (const auto& [a, b] : {std::pair<size_t, size_t>{0, 2}, {2, 4}, {4, 0}})
        if (side(a, b, 6) / area < 1e-3) return nullptr;
    const cmsCIExyY white{xy[6], xy[7], 1};
    const cmsCIExyYTRIPLE primaries{{xy[0], xy[1], 1}, {xy[2], xy[3], 1}, {xy[4], xy[5], 1}};
    cmsToneCurve* line = cmsBuildGamma(nullptr, 1.0);
    cmsToneCurve* curves[3] = {line, line, line};
    const cmsHPROFILE h = cmsCreateRGBProfile(&white, &primaries, curves);
    cmsFreeToneCurve(line);
    if (!h) return nullptr;
    const char* name = "OpenEXR Primaries (Linear RGB Profile)";
    if (near({0.708f, 0.292f, 0.17f, 0.797f, 0.131f, 0.046f, 0.3127f, 0.329f})) name = "Rec. 2020 (Linear RGB Profile)";
    else if (near({0.68f, 0.32f, 0.265f, 0.69f, 0.15f, 0.06f, 0.3127f, 0.329f})) name = "Display P3 (Linear RGB Profile)";
    else if (near({0.7347f, 0.2653f, 0.f, 1.f, 0.0001f, -0.077f, 0.32168f, 0.33767f})) name = "ACES2065-1 (Linear RGB Profile)";
    cmsMLU* text = cmsMLUalloc(nullptr, 1);
    cmsMLUsetASCII(text, "en", "US", name);
    cmsWriteTag(h, cmsSigProfileDescriptionTag, text);
    cmsMLUfree(text);
    cmsUInt32Number size = 0;
    std::vector<uint8_t> bytes;
    if (cmsSaveProfileToMem(h, nullptr, &size)) {
        bytes.resize(size);
        if (!cmsSaveProfileToMem(h, bytes.data(), &size)) bytes.clear();
    }
    cmsCloseProfile(h);
    // Une date fixe : les mêmes primaires donnent toujours les mêmes octets, donc le même profil
    static constexpr uint8_t date[12] = {0x07, 0xEA, 0, 1, 0, 1, 0, 0, 0, 0, 0, 0};
    if (bytes.size() >= 128) std::copy(std::begin(date), std::end(date), bytes.begin() + 24);
    return IccProfile::parse(bytes);
}

IccProfilePtr IccProfile::builtin(const std::string& id)
{
    static std::mutex lock;
    static std::map<std::string, IccProfilePtr> loaded;
    const std::lock_guard guard(lock);
    if (const auto it = loaded.find(id); it != loaded.end()) return it->second;
    for (int i = 0; i < kIccDataCount; ++i)
        if (id == kIccData[i].id) return loaded[id] = parse({kIccData[i].data, kIccData[i].data + kIccData[i].size});
    return nullptr;
}

std::vector<std::string> IccProfile::builtinIds()
{
    std::vector<std::string> ids;
    for (int i = 0; i < kIccDataCount; ++i)
        if (std::string_view(kIccData[i].id) != "linear-gray") ids.emplace_back(kIccData[i].id); // profil de travail du 32 bits gris, hors des listes comme dans PhotoCraft
    return ids;
}

// ---------------------------------------------------------------- conversions

ColorTransform::~ColorTransform()
{
    if (toXyz_) cmsDeleteTransform(toXyz_);
    if (fromXyz_) cmsDeleteTransform(fromXyz_);
}

double ColorTransform::blackPoint(const IccProfile& p, RenderingIntent intent)
{
    if (p.space_ == IccSpace::Lab || p.space_ == IccSpace::Other) return 0;
    if (p.lut_ && p.versionMajor_ >= 4 && (intent == RenderingIntent::Perceptual || intent == RenderingIntent::Saturation)) return kPerceptualBlack;
    const cmsHPROFILE xyz = xyzProfile();
    float dev[4] = {0, 0, 0, 0};
    if (p.space_ == IccSpace::Cmyk) { // la couleur la plus sombre que le profil atteint : le Lab noir passé par lui
        for (float& v : dev) v = 100.f;
        const cmsUInt32Number way = intent == RenderingIntent::Saturation ? INTENT_SATURATION : INTENT_RELATIVE_COLORIMETRIC;
        if (p.output_)
            if (const cmsHTRANSFORM t = cmsCreateTransform(xyz, TYPE_XYZ_DBL, p.handle_, TYPE_CMYK_FLT, way, kFlags)) {
                const double black[3] = {0, 0, 0};
                cmsDoTransform(t, black, dev, 1);
                cmsDeleteTransform(t);
            }
    }
    const cmsHTRANSFORM t = cmsCreateTransform(p.handle_, formatOf(p.space_), xyz, TYPE_XYZ_DBL, lcmsIntent(intent), kFlags);
    if (!t) return 0;
    double out[3] = {0, 0, 0};
    cmsDoTransform(t, dev, out, 1);
    cmsDeleteTransform(t);
    return std::clamp(out[1], 0.0, 0.5);
}

ColorTransformPtr ColorTransform::make(const IccProfilePtr& src, const IccProfilePtr& dst, RenderingIntent intent, bool blackPointComp)
{
    if (!src || !dst || src->space_ == IccSpace::Other || dst->space_ == IccSpace::Other || !dst->output_) return nullptr;
    using Key = std::tuple<uint64_t, uint64_t, int, bool>;
    static std::mutex lock;
    static std::map<Key, std::weak_ptr<const ColorTransform>> cache;
    const Key key{src->hash_, dst->hash_, static_cast<int>(intent), blackPointComp};
    const std::lock_guard guard(lock); // LittleCMS lit les étiquettes d'un profil à la demande : une création à la fois
    if (const auto it = cache.find(key); it != cache.end())
        if (ColorTransformPtr t = it->second.lock(); t && t->src_->bytes_ == src->bytes_ && t->dst_->bytes_ == dst->bytes_) return t;

    std::shared_ptr<ColorTransform> t(new ColorTransform);
    t->src_ = src;
    t->dst_ = dst;
    t->inputs_ = src->channels_;
    t->outputs_ = dst->channels_;
    const cmsHPROFILE xyz = xyzProfile();
    const bool absolute = intent == RenderingIntent::AbsoluteColorimetric;
    t->toXyz_ = cmsCreateTransform(src->handle_, formatOf(src->space_), xyz, TYPE_XYZ_DBL, lcmsIntent(intent), kFlags);
    t->fromXyz_ = cmsCreateTransform(xyz, TYPE_XYZ_DBL, dst->handle_, formatOf(dst->space_), lcmsIntent(intent), kFlags);
    if (!t->toXyz_ || !t->fromXyz_) return nullptr;
    if (absolute) {
        const auto white = [](const IccProfile& p, double w[3]) {
            const auto* v = static_cast<const cmsCIEXYZ*>(cmsReadTag(p.handle_, cmsSigMediaWhitePointTag));
            w[0] = v ? v->X : kD50[0];
            w[1] = v ? v->Y : kD50[1];
            w[2] = v ? v->Z : kD50[2];
            return w[0] > 0 && w[1] > 0 && w[2] > 0;
        };
        double ws[3], wd[3];
        if (!white(*src, ws) || !white(*dst, wd)) return nullptr;
        for (size_t i = 0; i < 3; ++i) t->scale_[i] = ws[i] / wd[i];
    } else if (blackPointComp) {
        const double bs = blackPoint(*src, intent), bd = blackPoint(*dst, intent);
        if (std::abs(bs - bd) >= 1e-6)
            for (size_t i = 0; i < 3; ++i) { // en XYZ, le noir de la source arrive sur celui de la destination, le blanc reste
                const double a = (1.0 - bd) / (1.0 - bs);
                t->scale_[i] = a;
                t->offset_[i] = kD50[i] * (1.0 - a);
            }
    }

    // Destination RVB à matrice : la table garde du RVB linéaire, les courbes inverses sont à part (précis près du noir)
    std::array<double, 9> dstMatrix{};
    cmsToneCurve* curves[3] = {};
    const bool matrixOut = dst->space_ == IccSpace::Rgb && !dst->lut_ && matrixProfile(dst->handle_, dstMatrix, curves) && invert3(dstMatrix, t->toLinear_);
    if (matrixOut) {
        t->curvesOut_.resize(3 * kCurveOut);
        for (int c = 0; c < 3; ++c) {
            if (c > 0 && curves[c] == curves[c - 1]) {
                std::copy_n(&t->curvesOut_[static_cast<size_t>(c - 1) * kCurveOut], kCurveOut, &t->curvesOut_[static_cast<size_t>(c) * kCurveOut]);
                continue;
            }
            for (int i = 0; i < kCurveOut; ++i) {
                const double u = static_cast<double>(i) / (kCurveOut - 1);
                t->curvesOut_[static_cast<size_t>(c * kCurveOut + i)] = static_cast<float>(inverseAt(curves[c], u * u * u * u));
            }
        }
    }
    std::array<double, 9> srcMatrix{};
    if (src->space_ == IccSpace::Rgb && !src->lut_ && matrixOut && matrixProfile(src->handle_, srcMatrix, curves)) {
        t->curvesIn_.resize(3 * (kCurveIn + 1));
        for (int c = 0; c < 3; ++c)
            for (int i = 0; i <= kCurveIn; ++i)
                t->curvesIn_[static_cast<size_t>(c * (kCurveIn + 1) + i)] = cmsEvalToneCurveFloat(curves[c], static_cast<float>(i) / kCurveIn);
        for (size_t c = 0; c < 3; ++c) {
            const double v[3] = {srcMatrix[c] * t->scale_[0], srcMatrix[c + 3] * t->scale_[1], srcMatrix[c + 6] * t->scale_[2]};
            double o[3];
            mulAdd(t->toLinear_, v, o);
            for (size_t r = 0; r < 3; ++r) t->matrix_[r * 3 + c] = static_cast<float>(o[r]);
        }
        double o[3];
        mulAdd(t->toLinear_, t->offset_.data(), o);
        for (size_t r = 0; r < 3; ++r) t->shift_[r] = static_cast<float>(o[r]);
        // Un profil Lab ne fait que des calculs : rien à mettre en table
    } else if (src->space_ == IccSpace::Cmyk || (t->inputs_ == 3 && ((src->lut_ && src->space_ != IccSpace::Lab) || (dst->lut_ && dst->space_ != IccSpace::Lab)))) {
        const int n = t->inputs_ == 4 ? kGrid4 : kGrid3, out = t->outputs_;
        t->gridSize_ = n;
        size_t nodes = 1;
        for (int i = 0; i < t->inputs_; ++i) nodes *= static_cast<size_t>(n);
        t->grid_.resize(nodes * static_cast<size_t>(out));
        const size_t rows = nodes / static_cast<size_t>(n);
        ColorTransform& self = *t;
        parallelFor(rows, [&self, n, out, matrixOut](size_t row) {
            for (int k = 0; k < n; ++k) {
                float in[4];
                const size_t node = row * static_cast<size_t>(n) + static_cast<size_t>(k);
                size_t rem = node;
                for (int d = self.inputs_ - 1; d >= 0; --d) {
                    in[d] = static_cast<float>(rem % static_cast<size_t>(n)) / static_cast<float>(n - 1);
                    rem /= static_cast<size_t>(n);
                }
                float* o = &self.grid_[node * static_cast<size_t>(out)];
                if (matrixOut) {
                    double pcs[3], lin[3];
                    self.pcs(in, pcs);
                    mulAdd(self.toLinear_, pcs, lin);
                    for (int c = 0; c < 3; ++c) o[c] = static_cast<float>(lin[c]);
                } else self.exact(in, o);
            }
        });
    } else t->curvesOut_.clear(); // calcul exact partout

    if (!absolute) { // le blanc reste exactement blanc
        const auto white = [](IccSpace s) -> std::array<float, 4> {
            if (s == IccSpace::Cmyk) return {0, 0, 0, 0};
            if (s == IccSpace::Lab) return {1.f, 128.f / 255.f, 128.f / 255.f, 0};
            return {1, 1, 1, 0};
        };
        t->whiteIn_ = white(src->space_);
        t->whiteOut_ = white(dst->space_);
        t->white_ = true;
        if (!t->grid_.empty() && !matrixOut && src->space_ != IccSpace::Lab) { // le nœud du blanc
            const size_t node = src->space_ == IccSpace::Cmyk ? 0 : t->grid_.size() / static_cast<size_t>(t->outputs_) - 1;
            std::copy_n(t->whiteOut_.data(), t->outputs_, &t->grid_[node * static_cast<size_t>(t->outputs_)]);
        }
    }
    if (cache.size() > 64) std::erase_if(cache, [](const auto& e) { return e.second.expired(); });
    cache[key] = t;
    return t;
}

void ColorTransform::pcs(const float* in, double xyz[3]) const
{
    float v[4];
    toLcms(src_->space_, in, v);
    cmsDoTransform(toXyz_, v, xyz, 1);
    for (size_t i = 0; i < 3; ++i) xyz[i] = xyz[i] * scale_[i] + offset_[i];
}

const float* ColorTransform::whiteFor(const float* in) const
{
    if (!white_) return nullptr;
    for (int i = 0; i < inputs_; ++i)
        if (in[i] != whiteIn_[static_cast<size_t>(i)]) return nullptr;
    return whiteOut_.data();
}

void ColorTransform::exact(const float* in, float* out) const
{
    if (const float* w = whiteFor(in)) {
        std::copy_n(w, outputs_, out);
        return;
    }
    double xyz[3];
    float v[4];
    pcs(in, xyz);
    cmsDoTransform(fromXyz_, xyz, v, 1);
    fromLcms(dst_->space_, v, out);
}

// Interpolation tétraédrique ; avec quatre entrées, deux tétraèdres mélangés selon la première (règle de PhotoCraft)
void ColorTransform::interpolate(const float* in, float* out) const
{
    const int n = gridSize_, o = outputs_;
    size_t pos[4], step[4];
    float f[4];
    size_t stride = static_cast<size_t>(o);
    for (int d = inputs_ - 1; d >= 0; --d) {
        const float p = unit(in[d]) * static_cast<float>(n - 1);
        const int i = std::min(static_cast<int>(p), n - 2);
        pos[d] = static_cast<size_t>(i) * stride;
        step[d] = stride;
        f[d] = p - static_cast<float>(i);
        stride *= static_cast<size_t>(n);
    }
    const auto tetra = [&](size_t base, const size_t* s, const float* r, float* to) {
        const size_t sx = s[0], sy = s[1], sz = s[2];
        size_t p1, p2;
        float w1, w2, w3;
        if (r[0] >= r[1]) {
            if (r[1] >= r[2]) p1 = sx, p2 = sx + sy, w1 = r[0], w2 = r[1], w3 = r[2];
            else if (r[0] >= r[2]) p1 = sx, p2 = sx + sz, w1 = r[0], w2 = r[2], w3 = r[1];
            else p1 = sz, p2 = sx + sz, w1 = r[2], w2 = r[0], w3 = r[1];
        } else if (r[0] >= r[2]) p1 = sy, p2 = sx + sy, w1 = r[1], w2 = r[0], w3 = r[2];
        else if (r[1] >= r[2]) p1 = sy, p2 = sy + sz, w1 = r[1], w2 = r[2], w3 = r[0];
        else p1 = sz, p2 = sy + sz, w1 = r[2], w2 = r[1], w3 = r[0];
        const float* v = &grid_[base];
        const size_t p3 = sx + sy + sz;
        for (size_t k = 0; k < static_cast<size_t>(o); ++k)
            to[k] = v[k] + (v[p1 + k] - v[k]) * w1 + (v[p2 + k] - v[p1 + k]) * w2 + (v[p3 + k] - v[p2 + k]) * w3;
    };
    if (inputs_ == 3) {
        tetra(pos[0] + pos[1] + pos[2], step, f, out);
        return;
    }
    const size_t base = pos[0] + pos[1] + pos[2] + pos[3];
    tetra(base, step + 1, f + 1, out);
    if (f[0] > 0) {
        float hi[4];
        tetra(base + step[0], step + 1, f + 1, hi);
        for (int k = 0; k < o; ++k) out[k] += (hi[k] - out[k]) * f[0];
    }
}

void ColorTransform::fast(const float* in, float* out) const
{
    float mid[4];
    if (!grid_.empty()) {
        if (const float* w = whiteFor(in)) {
            std::copy_n(w, outputs_, out);
            return;
        }
        interpolate(in, mid);
    } else if (!curvesIn_.empty()) {
        float v[3];
        for (int c = 0; c < 3; ++c) v[c] = lookup(&curvesIn_[static_cast<size_t>(c) * (kCurveIn + 1)], kCurveIn, in[c]);
        for (size_t r = 0; r < 3; ++r) mid[r] = shift_[r] + matrix_[r * 3] * v[0] + matrix_[r * 3 + 1] * v[1] + matrix_[r * 3 + 2] * v[2];
    } else {
        exact(in, out);
        return;
    }
    if (curvesOut_.empty()) std::copy_n(mid, outputs_, out);
    else
        for (int c = 0; c < 3; ++c) out[c] = lookup(&curvesOut_[static_cast<size_t>(c) * kCurveOut], kCurveOut - 1, std::sqrt(std::sqrt(unit(mid[c]))));
}

// ---------------------------------------------------------------- CMJN du document

namespace {
const CmykSpace& coatedCmyk()
{
    static const CmykSpace s = [] {
        const IccProfilePtr cmyk = IccProfile::builtin("coated-cmyk"), srgb = IccProfile::builtin("srgb");
        return CmykSpace{ColorTransform::make(cmyk, srgb), ColorTransform::make(srgb, cmyk), 0};
    }();
    return s;
}
} // namespace

std::shared_ptr<const CmykSpace> cmykSpaceFor(const IccProfilePtr& p)
{
    if (!p || p->space() != IccSpace::Cmyk || p == IccProfile::builtin("coated-cmyk")) return nullptr;
    static std::mutex lock;
    static std::map<const IccProfile*, std::weak_ptr<const CmykSpace>> cache; // le document garde la sienne
    const std::lock_guard guard(lock);
    std::erase_if(cache, [](const auto& e) { return e.second.expired(); });
    if (const auto it = cache.find(p.get()); it != cache.end())
        if (auto s = it->second.lock()) return s;
    const IccProfilePtr srgb = IccProfile::builtin("srgb");
    const auto s = std::make_shared<const CmykSpace>(CmykSpace{ColorTransform::make(p, srgb), ColorTransform::make(srgb, p), p->hash()});
    if (!s->toSrgb || !s->fromSrgb) return nullptr;
    cache[p.get()] = s;
    return s;
}

std::array<float, 3> cmykToRgb(const std::array<float, 4>& c, const CmykSpace* space)
{
    std::array<float, 3> o;
    (space ? *space : coatedCmyk()).toSrgb->fast(c.data(), o.data());
    return o;
}

std::array<float, 4> rgbToCmyk(const std::array<float, 3>& c, const CmykSpace* space)
{
    const float v[3] = {unit(c[0]), unit(c[1]), unit(c[2])};
    std::array<float, 4> o;
    (space ? *space : coatedCmyk()).fromSrgb->fast(v, o.data());
    return o;
}

std::array<float, 4> pixelToRgba(PixelFormat f, const float* px, const CmykSpace* space)
{
    switch (f.mode) {
    case ColorMode::Bitmap:
    case ColorMode::Grayscale:
    case ColorMode::Duotone: return {px[0], px[0], px[0], px[1]};
    case ColorMode::Cmyk: {
        const auto c = cmykToRgb({px[0], px[1], px[2], px[3]}, space);
        return {c[0], c[1], c[2], px[4]};
    }
    case ColorMode::Lab: {
        const auto c = labToSrgb({px[0] * 100.f, px[1] * 255.f - 128.f, px[2] * 255.f - 128.f});
        return {c[0], c[1], c[2], px[3]};
    }
    default: return {px[0], px[1], px[2], px[3]};
    }
}

void pixelFromRgba(PixelFormat f, const std::array<float, 4>& c, float* px, const CmykSpace* space)
{
    switch (f.mode) {
    case ColorMode::Bitmap:
    case ColorMode::Grayscale:
    case ColorMode::Duotone:
        px[0] = rgbToGray({c[0], c[1], c[2]});
        px[1] = c[3];
        return;
    case ColorMode::Cmyk: {
        const auto k = rgbToCmyk({c[0], c[1], c[2]}, space);
        std::copy_n(k.data(), 4, px);
        px[4] = c[3];
        return;
    }
    case ColorMode::Lab: {
        const auto l = srgbToLab({c[0], c[1], c[2]});
        px[0] = l[0] / 100.f;
        px[1] = (l[1] + 128.f) / 255.f;
        px[2] = (l[2] + 128.f) / 255.f;
        px[3] = c[3];
        return;
    }
    default: std::copy_n(c.data(), 4, px);
    }
}

} // namespace img
