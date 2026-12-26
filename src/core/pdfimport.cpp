#include "pdfimport.h"

#include "postscript.h"
#include "translate.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <mutex>

#ifdef IMAGINE_PDFIUM
#include <fpdf_annot.h>
#include <fpdf_edit.h>
#include <fpdf_formfill.h>
#include <fpdf_progressive.h>
#include <fpdfview.h>

#include <filesystem>
#include <iterator>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <dlfcn.h>
#endif
#endif

namespace img {

namespace {

constexpr int kMaxPages = 16, kGap = 80, kMaxSide = 8192;
constexpr uint64_t kMaxPagePixels = 64'000'000, kMaxPixels = 200'000'000, kMaxBytes = 2ull << 30;

uint64_t pagePixels(double points, double dpi) { return static_cast<uint64_t>(std::max(1.0, std::round(points * dpi / 72))); }

std::string fill(std::string text, std::initializer_list<std::string> values)
{
    int n = 0;
    for (const std::string& v : values) {
        const std::string key = "%" + std::to_string(++n);
        if (const size_t at = text.find(key); at != std::string::npos) text.replace(at, key.size(), v);
    }
    return text;
}

} // namespace

PdfPageRange pdfPageRange(int total, int first, int last)
{
    first = std::max(1, first);
    last = last <= 0 ? total : std::min(total, std::max(first, last));
    const int wanted = first <= last ? last - first + 1 : 0;
    return {first, std::min(wanted, kMaxPages), wanted};
}

bool isPdf(const uint8_t* data, size_t size) { return size >= 5 && std::memcmp(data, "%PDF-", 5) == 0; }

double pdfEffectiveDpi(double requested, const std::vector<std::pair<double, double>>& sizes)
{
    double dpi = std::clamp(requested, 1.0, 2400.0);
    while (dpi > 1) {
        uint64_t all = 0;
        bool fits = true;
        for (const auto& [w, h] : sizes) {
            const uint64_t x = pagePixels(w, dpi), y = pagePixels(h, dpi);
            fits = fits && x <= kMaxSide && y <= kMaxSide && x * y <= kMaxPagePixels;
            all += x * y;
        }
        if (fits && all <= kMaxPixels) break;
        dpi = std::max(1.0, dpi * 0.9);
    }
    return dpi;
}

PdfImportResult importEps(const uint8_t* data, size_t size, const PdfImportOptions& options, const std::function<bool(float)>& progress)
{
    // La moitié de l'avancement pour le programme, l'autre pour le rendu
    PsConverted page = epsToPdf(data, size, {}, [&](float t) { return !progress || progress(t / 2); }, options.fonts);
    PdfImportResult r;
    if (page.cancelled) {
        r.cancelled = true;
        r.error = translate("core", "Lecture annulée.");
        return r;
    }
    if (!page.error.empty()) {
        r.error = arg(translate("core", "L'EPS n'a pas pu être lu : %1"), page.error);
        return r;
    }
    PdfImportOptions one = options;
    one.firstPage = one.lastPage = 0;
    // PDFium n'a pas de limite à lui : un programme qui repeint la page sans fin s'arrête ici
    const auto start = std::chrono::steady_clock::now();
    bool late = false;
    r = importPdf(page.pdf.data(), page.pdf.size(), one, [&](float t) {
        late = std::chrono::steady_clock::now() - start > std::chrono::minutes(2);
        return !late && (!progress || progress(0.5f + t / 2));
    });
    if (late && r.cancelled) {
        r.cancelled = false;
        r.error = arg(translate("core", "L'EPS n'a pas pu être lu : %1"), translate("core", "Le dessin demande trop de temps."));
        return r;
    }
    for (const std::string& w : page.warnings) r.warnings.push_back("EPS : " + w);
    return r;
}

#ifndef IMAGINE_PDFIUM

bool pdfImportAvailable() { return false; }
int pdfPageCount(const uint8_t*, size_t) { return 0; }
bool readPdfNotes(const uint8_t*, size_t, std::vector<Note>&, double&) { return false; }

PdfImportResult importPdf(const uint8_t*, size_t, const PdfImportOptions&, const std::function<bool(float)>&)
{
    PdfImportResult r;
    r.error = translate("core", "Cette version d'Imagine ne contient pas le lecteur de PDF.");
    return r;
}

#else

namespace {

// PDFium est chargé à la première lecture, sans être lié : la bibliothèque toute faite exporte son propre FreeType, qui
// prendrait la place de celui du système dans tout le programme (Qt ne dessinait plus les emoji en couleurs)
#define PDFIUM_FUNCTIONS(X) \
    X(FORM_OnAfterLoadPage) \
    X(FORM_OnBeforeClosePage) \
    X(FPDFBitmap_CreateEx) \
    X(FPDFBitmap_Destroy) \
    X(FPDFDOC_ExitFormFillEnvironment) \
    X(FPDFDOC_InitFormFillEnvironment) \
    X(FPDFAnnot_GetColor) \
    X(FPDFAnnot_GetFlags) \
    X(FPDFAnnot_GetRect) \
    X(FPDFAnnot_GetStringValue) \
    X(FPDFAnnot_GetSubtype) \
    X(FPDFAnnot_HasKey) \
    X(FPDFAnnot_SetAP) \
    X(FPDFAnnot_SetFlags) \
    X(FPDFPage_CloseAnnot) \
    X(FPDFPage_GetAnnot) \
    X(FPDFPage_GetAnnotCount) \
    X(FPDFPage_GetRotation) \
    X(FPDF_GetPageBoundingBox) \
    X(FPDF_CloseDocument) \
    X(FPDF_ClosePage) \
    X(FPDF_FFLDraw) \
    X(FPDF_GetLastError) \
    X(FPDF_GetPageCount) \
    X(FPDF_GetPageSizeByIndexF) \
    X(FPDF_InitLibraryWithConfig) \
    X(FPDF_LoadMemDocument64) \
    X(FPDF_LoadPage) \
    X(FPDF_RenderPageBitmap_Start) \
    X(FPDF_RenderPage_Close) \
    X(FPDF_RenderPage_Continue)

struct Pdfium {
#define X(name) decltype(&::name) name = nullptr;
    PDFIUM_FUNCTIONS(X)
#undef X
};
Pdfium fn;

#ifdef _WIN32

bool loadPdfium()
{
    wchar_t path[32768];
    const DWORD n = GetModuleFileNameW(nullptr, path, static_cast<DWORD>(std::size(path)));
    if (n == 0 || n >= std::size(path)) return false;
    const std::filesystem::path dll = std::filesystem::path(path).parent_path() / L"pdfium.dll"; // à côté du programme
    const HMODULE lib = LoadLibraryW(dll.c_str());
    if (!lib) return false;
#define X(name) fn.name = reinterpret_cast<decltype(fn.name)>(reinterpret_cast<void*>(GetProcAddress(lib, #name)));
    PDFIUM_FUNCTIONS(X)
#undef X
    return true;
}

#else

bool loadPdfium()
{
    int flags = RTLD_NOW | RTLD_LOCAL;
#if defined(RTLD_DEEPBIND) && !defined(__SANITIZE_ADDRESS__) // AddressSanitizer refuse ce drapeau
    flags |= RTLD_DEEPBIND; // PDFium garde son FreeType, le programme celui du système
#endif
    // À côté du programme (compilation), puis dans le dossier de bibliothèques de l'installation
    std::error_code error;
    const std::filesystem::path dir = std::filesystem::read_symlink("/proc/self/exe", error).parent_path();
    void* lib = nullptr;
    for (const std::filesystem::path& p : {dir / "libpdfium.so", dir / IMAGINE_PDFIUM_DIR / "libpdfium.so"})
        if (!lib) lib = dlopen(p.c_str(), flags);
    if (!lib) return false;
#define X(name) fn.name = reinterpret_cast<decltype(fn.name)>(dlsym(lib, #name));
    PDFIUM_FUNCTIONS(X)
#undef X
    return true;
}

#endif

bool pdfium()
{
    static const bool ready = [] {
        if (!loadPdfium()) return false;
#define X(name) if (!fn.name) return false;
        PDFIUM_FUNCTIONS(X)
#undef X
        FPDF_LIBRARY_CONFIG config{};
        config.version = 2;
        fn.FPDF_InitLibraryWithConfig(&config);
        return true;
    }();
    return ready;
}

struct Closer {
    void operator()(FPDF_DOCUMENT d) const { fn.FPDF_CloseDocument(d); }
    void operator()(FPDF_PAGE p) const { fn.FPDF_ClosePage(p); }
    void operator()(FPDF_BITMAP b) const { fn.FPDFBitmap_Destroy(b); }
    void operator()(FPDF_ANNOTATION a) const { fn.FPDFPage_CloseAnnot(a); }
};
template <class T> using Owned = std::unique_ptr<std::remove_pointer_t<T>, Closer>;

// PDFium rend la main toutes les 50 ms environ, pour l'avancement et l'annulation
struct Pause : IFSDK_PAUSE {
    std::chrono::steady_clock::time_point until;
    Pause()
    {
        version = 1;
        user = nullptr;
        NeedToPauseNow = [](IFSDK_PAUSE* self) -> FPDF_BOOL { return std::chrono::steady_clock::now() >= static_cast<Pause*>(self)->until; };
        restart();
    }
    void restart() { until = std::chrono::steady_clock::now() + std::chrono::milliseconds(50); }
};

} // namespace

static std::mutex pdfMutex; // PDFium ne sert qu'un fil à la fois

bool pdfImportAvailable() { return pdfium(); }

int pdfPageCount(const uint8_t* data, size_t size)
{
    const std::lock_guard lock(pdfMutex);
    if (!pdfium() || size > static_cast<size_t>(std::numeric_limits<int>::max())) return 0;
    const Owned<FPDF_DOCUMENT> pdf(fn.FPDF_LoadMemDocument64(data, size, nullptr));
    return pdf ? std::max(0, fn.FPDF_GetPageCount(pdf.get())) : 0;
}

bool readPdfNotes(const uint8_t* data, size_t size, std::vector<Note>& notes, double& pageHeight)
{
    const std::lock_guard lock(pdfMutex);
    if (!pdfium() || size > static_cast<size_t>(std::numeric_limits<int>::max())) return false;
    const Owned<FPDF_DOCUMENT> pdf(fn.FPDF_LoadMemDocument64(data, size, nullptr));
    if (!pdf) return false;
    const Owned<FPDF_PAGE> page(fn.FPDF_LoadPage(pdf.get(), 0));
    FS_RECTF box{};
    if (!page || !fn.FPDF_GetPageBoundingBox(page.get(), &box)) return false;
    const double w = double(box.right) - box.left, h = double(box.top) - box.bottom;
    const int turn = fn.FPDFPage_GetRotation(page.get());
    pageHeight = turn & 1 ? w : h;
    const auto shown = [&](double px, double py) { // tourné dans le sens horaire par /Rotate
        const double a = px - box.left, b = box.top - py;
        switch (turn) {
        case 1: return std::pair{h - b, a};
        case 2: return std::pair{w - a, h - b};
        case 3: return std::pair{b, w - a};
        default: return std::pair{a, b};
        }
    };
    const int count = std::min(fn.FPDFPage_GetAnnotCount(page.get()), 100000);
    for (int i = 0; i < count; ++i) {
        const Owned<FPDF_ANNOTATION> annot(fn.FPDFPage_GetAnnot(page.get(), i));
        if (!annot || fn.FPDFAnnot_GetSubtype(annot.get()) != FPDF_ANNOT_TEXT) continue;
        if (fn.FPDFAnnot_GetFlags(annot.get()) & (FPDF_ANNOT_FLAG_HIDDEN | FPDF_ANNOT_FLAG_NOVIEW) || fn.FPDFAnnot_HasKey(annot.get(), "State")) continue;
        FS_RECTF r{};
        if (!fn.FPDFAnnot_GetRect(annot.get(), &r)) continue;
        const auto [ax, ay] = shown(r.left, r.top);
        const auto [bx, by] = shown(r.right, r.bottom);
        const auto text = [&](const char* key) {
            const unsigned long bytes = fn.FPDFAnnot_GetStringValue(annot.get(), key, nullptr, 0);
            std::u16string s(bytes / 2, u'\0'); // zéro final compris
            if (s.size() < 2 || bytes > (64ul << 20)) return std::string();
            fn.FPDFAnnot_GetStringValue(annot.get(), key, reinterpret_cast<FPDF_WCHAR*>(s.data()), bytes);
            s.pop_back();
            std::string out;
            for (size_t k = 0; k < s.size(); ++k) {
                char32_t c = s[k];
                if (c >= 0xD800 && c < 0xDC00 && k + 1 < s.size() && s[k + 1] >= 0xDC00 && s[k + 1] < 0xE000) c = 0x10000 + ((c - 0xD800) << 10) + (s[++k] - 0xDC00);
                else if (c >= 0xD800 && c < 0xE000) c = 0xFFFD;
                if (c == U'\r') { // une fin de ligne par retour chariot
                    if (k + 1 < s.size() && s[k + 1] == u'\n') continue;
                    c = U'\n';
                }
                if (c < 0x80) out += static_cast<char>(c);
                else if (c < 0x800) out += {static_cast<char>(0xC0 | c >> 6), static_cast<char>(0x80 | (c & 63))};
                else if (c < 0x10000) out += {static_cast<char>(0xE0 | c >> 12), static_cast<char>(0x80 | (c >> 6 & 63)), static_cast<char>(0x80 | (c & 63))};
                else out += {static_cast<char>(0xF0 | c >> 18), static_cast<char>(0x80 | (c >> 12 & 63)), static_cast<char>(0x80 | (c >> 6 & 63)), static_cast<char>(0x80 | (c & 63))};
            }
            return out;
        };
        Note note{.author = text("T"), .text = text("Contents")};
        note.position = {static_cast<float>(std::min(ax, bx)), static_cast<float>(std::min(ay, by))};
        unsigned int cr = 0, cg = 0, cb = 0, ca = 0;
        // PDFium ne donne pas la couleur d'une annotation qui a son propre dessin : il est ôté de cette copie en mémoire
        if (fn.FPDFAnnot_HasKey(annot.get(), "C")) {
            fn.FPDFAnnot_SetAP(annot.get(), FPDF_ANNOT_APPEARANCEMODE_NORMAL, nullptr);
            if (fn.FPDFAnnot_GetColor(annot.get(), FPDFANNOT_COLORTYPE_Color, &cr, &cg, &cb, &ca))
                note.color = {static_cast<uint8_t>(cr), static_cast<uint8_t>(cg), static_cast<uint8_t>(cb), 255};
        }
        notes.push_back(std::move(note));
    }
    return true;
}

PdfImportResult importPdf(const uint8_t* data, size_t size, const PdfImportOptions& options, const std::function<bool(float)>& progress)
{
    const std::lock_guard lock(pdfMutex);

    PdfImportResult r;
    if (!pdfium()) {
        r.error = translate("core", "La bibliothèque PDFium, qui lit les PDF, est introuvable ; réinstallez Imagine.");
        return r;
    }
    const auto fail = [&r](std::string why) {
        r.error = std::move(why);
        return std::move(r);
    };
    const auto cancelled = [&] {
        r.cancelled = true;
        return fail(translate("core", "Lecture annulée."));
    };
    if (size > static_cast<size_t>(std::numeric_limits<int>::max())) return fail(translate("core", "Ce PDF est trop gros."));
    const Owned<FPDF_DOCUMENT> pdf(fn.FPDF_LoadMemDocument64(data, size, nullptr));
    if (!pdf) {
        switch (fn.FPDF_GetLastError()) {
        case FPDF_ERR_PASSWORD: return fail(translate("core", "Ce PDF est protégé par un mot de passe."));
        case FPDF_ERR_SECURITY: return fail(translate("core", "Ce PDF est protégé par un procédé qu'Imagine ne sait pas lire."));
        default: return fail(translate("core", "Le PDF n'a pas pu être lu ; il est peut-être endommagé."));
        }
    }
    const int total = fn.FPDF_GetPageCount(pdf.get());
    if (total <= 0) return fail(translate("core", "Ce PDF n'a pas de page."));
    const auto [first, count, wanted] = pdfPageRange(total, options.firstPage, options.lastPage);
    if (!count)
        return fail(fill(translate("core", "La lecture commence à la page %1, mais le PDF a %2 page(s)."), {std::to_string(first), std::to_string(total)}));

    std::vector<std::pair<double, double>> sizes;
    for (int k = 0; k < count; ++k) {
        FS_SIZEF s{};
        if (!fn.FPDF_GetPageSizeByIndexF(pdf.get(), first - 1 + k, &s) || !(s.width > 0) || !(s.height > 0) || !std::isfinite(s.width) || !std::isfinite(s.height))
            return fail(fill(translate("core", "La page %1 du PDF n'a pas de surface."), {std::to_string(first + k)}));
        sizes.emplace_back(s.width, s.height);
    }
    const double requested = std::isfinite(options.dpi) && options.dpi > 0 ? options.dpi : 300;
    const double dpi = pdfEffectiveDpi(requested, sizes);
    uint64_t width = 0, height = 0, tiles = 0, largest = 0;
    for (int k = 0; k < count; ++k) {
        const uint64_t w = pagePixels(sizes[static_cast<size_t>(k)].first, dpi), h = pagePixels(sizes[static_cast<size_t>(k)].second, dpi);
        if (w > kMaxSide || h > kMaxSide || w * h > kMaxPagePixels)
            return fail(fill(translate("core", "La page %1 du PDF est trop grande ; baissez la résolution."), {std::to_string(first + k)}));
        width += w + (k + 1 < count ? kGap : 0);
        height = std::max(height, h);
        tiles += ((w + 255) / 256) * ((h + 255) / 256) * 256 * 256 * 4;
        largest = std::max(largest, w * h);
    }
    if (tiles + largest * 4 > kMaxBytes) return fail(translate("core", "Ce PDF demande trop de mémoire ; baissez la résolution."));
    if (count < wanted || (count < total && !options.singlePage)) {
        std::string w = fill(translate("core", "Le PDF a %1 pages ; pages lues : %2 à %3."),
                             {std::to_string(total), std::to_string(first), std::to_string(first + count - 1)});
        if (count < wanted) w += " " + translate("core", "Imagine lit au plus 16 pages.");
        r.warnings.push_back(std::move(w));
    }
    if (dpi + 0.5 < requested)
        r.warnings.push_back(fill(translate("core", "Le PDF a été lu à %1 ppp pour tenir dans les limites."), {std::to_string(std::lround(dpi))}));

    FPDF_FORMFILLINFO info{};
    info.version = 2;
    const std::unique_ptr<std::remove_pointer_t<FPDF_FORMHANDLE>, decltype(fn.FPDFDOC_ExitFormFillEnvironment)> form(
        fn.FPDFDOC_InitFormFillEnvironment(pdf.get(), &info), fn.FPDFDOC_ExitFormFillEnvironment);

    std::vector<Layer> layers;
    int x = 0;
    for (int k = 0; k < count; ++k) {
        const int number = first + k;
        const auto step = [&](float inPage) { return !progress || progress((static_cast<float>(k) + inPage) / static_cast<float>(count)); };
        if (!step(0)) return cancelled();
        const int w = static_cast<int>(pagePixels(sizes[static_cast<size_t>(k)].first, dpi)),
                  h = static_cast<int>(pagePixels(sizes[static_cast<size_t>(k)].second, dpi));
        const Owned<FPDF_PAGE> page(fn.FPDF_LoadPage(pdf.get(), number - 1));
        std::vector<uint8_t> px(static_cast<size_t>(w) * static_cast<size_t>(h) * 4);
        // Une note sans dessin à elle n'est pas de l'image : PDFium en inventerait l'icône ; elle s'importe à part (readPdfNotes)
        for (int i = 0, n = page ? std::min(fn.FPDFPage_GetAnnotCount(page.get()), 100000) : 0; i < n; ++i) {
            const Owned<FPDF_ANNOTATION> annot(fn.FPDFPage_GetAnnot(page.get(), i));
            const FPDF_ANNOTATION_SUBTYPE type = annot ? fn.FPDFAnnot_GetSubtype(annot.get()) : FPDF_ANNOT_UNKNOWN;
            if ((type == FPDF_ANNOT_TEXT || type == FPDF_ANNOT_POPUP) && !fn.FPDFAnnot_HasKey(annot.get(), "AP")) fn.FPDFAnnot_SetFlags(annot.get(), FPDF_ANNOT_FLAG_HIDDEN);
        }
        // Fond transparent : ce que la page ne peint pas reste vide
        const Owned<FPDF_BITMAP> bitmap(page ? fn.FPDFBitmap_CreateEx(w, h, FPDFBitmap_BGRA, px.data(), w * 4) : nullptr);
        if (!bitmap) return fail(fill(translate("core", "La page %1 du PDF n'a pas pu être lue."), {std::to_string(number)}));
        Pause pause;
        constexpr int flags = FPDF_ANNOT | FPDF_REVERSE_BYTE_ORDER; // avec les annotations ; octets RVBA
        int state = fn.FPDF_RenderPageBitmap_Start(bitmap.get(), page.get(), 0, 0, w, h, 0, flags, &pause);
        while (state == FPDF_RENDER_TOBECONTINUED) {
            if (!step(0.5f)) {
                fn.FPDF_RenderPage_Close(page.get());
                return cancelled();
            }
            pause.restart();
            state = fn.FPDF_RenderPage_Continue(page.get(), &pause);
        }
        fn.FPDF_RenderPage_Close(page.get());
        if (state != FPDF_RENDER_DONE) return fail(fill(translate("core", "La page %1 du PDF n'a pas pu être lue."), {std::to_string(number)}));
        if (form) { // champs de formulaire remplis
            fn.FORM_OnAfterLoadPage(page.get(), form.get());
            fn.FPDF_FFLDraw(form.get(), bitmap.get(), page.get(), 0, 0, w, h, 0, flags);
            fn.FORM_OnBeforeClosePage(page.get(), form.get());
        }
        for (size_t i = 0; i < px.size(); i += 4) { // PDFium rend des couleurs non prémultipliées
            const unsigned a = px[i + 3];
            if (a == 255) continue;
            for (size_t c = 0; c < 3; ++c) px[i + c] = static_cast<uint8_t>((px[i + c] * a + 127) / 255);
        }
        const std::string name = fill(options.pageName, {std::to_string(number)});
        Layer l;
        l.name = name;
        l.depth = 1;
        l.x = x;
        l.pixels.writeRect({0, 0, w, h}, px.data(), static_cast<std::ptrdiff_t>(w) * 4);
        Layer board;
        board.name = name;
        board.group = true;
        board.blend = BlendMode::PassThrough;
        board.artboard = Artboard{{x, 0, w, h}, Artboard::Background::Transparent};
        layers.push_back(std::move(l));
        layers.push_back(std::move(board));
        x += w + kGap;
    }
    r.doc = Document(static_cast<int>(width), static_cast<int>(height));
    r.doc.resolution = dpi;
    const int top = static_cast<int>(layers.size()) - 1;
    r.doc.restore(std::move(layers), top, r.doc.selection());
    if (progress) progress(1);
    return r;
}

#endif

} // namespace img
