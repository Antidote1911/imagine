#include "glview.h"

#include "canvaswidget.h"
#include "preferences.h"

#include <QGuiApplication>
#include <QMatrix4x4>
#include <QOffscreenSurface>
#include <QSettings>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QPainter>
#include <QVector3D>

#include <algorithm>
#include <cstring>
#include <vector>

namespace {

// Nuanceurs écrits pour OpenGL ES 2 et OpenGL 2 (Qt définit les précisions à vide hors d'OpenGL ES).
const char* kVertex = R"(
attribute highp vec2 position;
attribute highp vec2 texcoord;
uniform highp mat4 matrix;
varying highp vec2 uv;
varying highp vec2 at; // le point de la vue
void main()
{
    uv = texcoord;
    at = position;
    gl_Position = matrix * vec4(position, 0.0, 1.0);
}
)";

// Entre deux niveaux de la pyramide, un pixel de l'écran montre la moyenne des 1 à 2 texels de côté qu'il couvre dans le
// plus fin des deux ; l'interpolation bilinéaire en laisserait de côté (PhotoCraft #24460).
const char* kTileFragment = R"(
uniform sampler2D tile;
uniform highp float side;      // texels de la texture : ses tuiles, chacune avec son bord d'un texel pris aux voisines
uniform highp float footprint; // texels couverts par un pixel de l'écran ; 1 au plus : lecture simple
uniform highp float sharp;     // pixels de l'écran par texel d'une vue tournée et agrandie ; 0 ailleurs
uniform highp vec2 origin;     // le damier, comme dans kCheckerFragment
uniform highp float cell;
uniform highp vec3 light;
uniform highp vec3 dark;
varying highp vec2 uv;
varying highp vec2 at;
highp vec3 decoded(highp vec3 v)
{
    return mix(v / 12.92, pow((v + 0.055) / 1.055, vec3(2.4)), step(vec3(0.04045), v));
}
highp vec3 encoded(highp vec3 v)
{
    return mix(v * 12.92, 1.055 * pow(max(v, vec3(0.0031308)), vec3(1.0 / 2.4)) - 0.055, step(vec3(0.0031308), v));
}
// Un pixel semi-transparent se mêle au damier en lumière linéaire (PhotoCraft #25999)
highp vec4 overChecker(highp vec4 c)
{
    if (c.a >= 1.0) return c;
    highp vec2 k = floor((at - origin) / cell);
    highp vec3 under = mix(light, dark, mod(k.x + k.y, 2.0));
    if (c.a <= 0.0) return vec4(under, 1.0);
    highp vec3 over = decoded(clamp(c.rgb / c.a, 0.0, 1.0));
    return vec4(encoded(mix(decoded(under), over, c.a)), 1.0);
}
void main()
{
    if (sharp > 0.0) { // plein dans chaque texel, mêlé sur le seul pixel de l'écran qui en couvre deux
        highp vec2 p = uv * side - 0.5, low = floor(p);
        gl_FragColor = overChecker(texture2D(tile, (low + 0.5 + clamp((p - low - 0.5) * sharp + 0.5, 0.0, 1.0)) / side));
        return;
    }
    if (footprint <= 1.0) {
        gl_FragColor = overChecker(texture2D(tile, uv)); // alpha prémultiplié
        return;
    }
    highp vec2 lo = uv * side - vec2(footprint * 0.5);
    highp vec2 hi = lo + vec2(footprint);
    highp vec2 first = floor(lo);
    highp vec4 sum = vec4(0.0);
    for (int y = 0; y < 3; ++y) {
        for (int x = 0; x < 3; ++x) {
            highp vec2 texel = first + vec2(float(x), float(y));
            highp vec2 part = max(min(hi, texel + 1.0) - max(lo, texel), 0.0);
            sum += texture2D(tile, (texel + 0.5) / side) * (part.x * part.y);
        }
    }
    gl_FragColor = overChecker(sum / (footprint * footprint));
}
)";

// Damier de transparence : cases en pixels de l'écran, alignées sur le coin du document.
const char* kCheckerFragment = R"(
uniform highp vec2 origin;
uniform highp float cell;
uniform highp vec3 light;
uniform highp vec3 dark;
varying highp vec2 uv;
void main()
{
    highp vec2 c = floor((uv - origin) / cell);
    highp float odd = mod(c.x + c.y, 2.0);
    gl_FragColor = vec4(mix(light, dark, odd), 1.0);
}
)";

// Ombre portée sous l'image : rectangle flou (produit de deux fonctions d'erreur), en noir prémultiplié.
const char* kShadowFragment = R"(
uniform highp vec4 box;    // x0, y0, x1, y1 du rectangle de l'ombre, en pixels de la vue
uniform highp float sigma;
uniform highp float strength;
varying highp vec2 uv;
highp vec2 erf2(highp vec2 x)
{
    highp vec2 s = sign(x), a = abs(x);
    x = 1.0 + (0.278393 + (0.230389 + 0.078108 * (a * a)) * a) * a;
    x *= x;
    return s - s / (x * x);
}
void main()
{
    highp float k = 0.70710678 / sigma;
    highp vec2 g = 0.5 * (erf2((uv - box.xy) * k) - erf2((uv - box.zw) * k));
    gl_FragColor = vec4(0.0, 0.0, 0.0, strength * g.x * g.y);
}
)";

struct Vertex {
    float x, y, u, v;
};

void pushQuad(std::vector<Vertex>& out, const QRectF& dst, const QRectF& uv)
{
    const float x0 = static_cast<float>(dst.left()), y0 = static_cast<float>(dst.top());
    const float x1 = static_cast<float>(dst.right()), y1 = static_cast<float>(dst.bottom());
    const float u0 = static_cast<float>(uv.left()), v0 = static_cast<float>(uv.top());
    const float u1 = static_cast<float>(uv.right()), v1 = static_cast<float>(uv.bottom());
    out.insert(out.end(), {{x0, y0, u0, v0}, {x1, y0, u1, v0}, {x0, y1, u0, v1}, {x1, y0, u1, v0}, {x1, y1, u1, v1}, {x0, y1, u0, v1}});
}

} // namespace

namespace {
QString& probedDescription()
{
    static QString text;
    return text;
}
} // namespace

QString GlView::description() { return available() ? probedDescription() : QString(); }

bool GlView::available()
{
    static const bool ok = [] {
        if (qEnvironmentVariableIntValue("IMAGINE_SOFTWARE") != 0) return false;
        // Préférences › Performances › « Utiliser le processeur graphique »
        if (!QSettings().value(QStringLiteral("prefs/useGpu"), true).toBool()) return false;
        // Le mode hors écran de Qt (tests, captures) ne rend pas les widgets OpenGL de façon fiable
        if (QGuiApplication::platformName() == QLatin1String("offscreen")) return false;
        QOpenGLContext context;
        if (!context.create()) return false;
        QOffscreenSurface surface;
        surface.setFormat(context.format());
        surface.create();
        if (!surface.isValid() || !context.makeCurrent(&surface)) return false;
        // Version et carte, lues dans le contexte d'essai
        const QSurfaceFormat f = context.format();
        QString text = QStringLiteral("%1 %2.%3").arg(context.isOpenGLES() ? QStringLiteral("OpenGL ES") : QStringLiteral("OpenGL"))
                           .arg(f.majorVersion())
                           .arg(f.minorVersion());
        if (QOpenGLFunctions* gl = context.functions())
            if (const auto* renderer = reinterpret_cast<const char*>(gl->glGetString(GL_RENDERER)); renderer && *renderer)
                text += QStringLiteral(", ") + QString::fromUtf8(renderer);
        probedDescription() = text;
        context.doneCurrent();
        return true;
    }();
    return ok;
}

GlView::GlView(CanvasWidget* canvas) : QOpenGLWidget(canvas), canvas_(canvas), vbo_(QOpenGLBuffer::VertexBuffer)
{
    setAttribute(Qt::WA_TransparentForMouseEvents); // la souris et la tablette vont à CanvasWidget
    setFocusPolicy(Qt::NoFocus);
}

int GlView::pageTiles()
{
    static const int side = QSettings().value(QStringLiteral("prefs/cacheTileSize"), 1028).toInt() < 1024 ? 1 : 2;
    return side;
}

// La texture qui range la tuile key (niveau, ligne et colonne : appendTiles), et la place de la tuile dedans
static QPoint pageSlot(uint64_t key) { return {static_cast<int>((key & 0xffffff) % GlView::pageTiles()), static_cast<int>(((key >> 24) & 0xffffff) % GlView::pageTiles())}; }
static uint64_t pageKey(uint64_t key)
{
    const QPoint slot = pageSlot(key);
    return key - (static_cast<uint64_t>(slot.y()) << 24) - static_cast<uint64_t>(slot.x());
}

// La partie utile de la tuile entourée d'un texel : celui de la voisine, ou le bord répété s'il n'y en a pas
std::vector<uint8_t> GlView::borderedTile(const CanvasWidget::TileQuad& q)
{
    std::vector<uint8_t> out(static_cast<size_t>(kTextureSide) * kTextureSide * 4);
    const int w = static_cast<int>(q.source.width()), h = static_cast<int>(q.source.height());
    const auto texel = [](const img::Tile& t, int x, int y) { return t.px.data() + (static_cast<size_t>(y) * img::kTile + static_cast<size_t>(x)) * 4; };
    const auto at = [&](int x, int y) { return out.data() + (static_cast<size_t>(y + 1) * kTextureSide + static_cast<size_t>(x + 1)) * 4; };
    for (int y = 0; y < h; ++y) std::memcpy(at(0, y), texel(*q.tile, 0, y), static_cast<size_t>(w) * 4);
    const auto edge = [&](int x, int y) {
        const int dx = x < 0 ? 0 : x >= w ? 2 : 1, dy = y < 0 ? 0 : y >= h ? 2 : 1;
        const auto n = static_cast<size_t>(dy * 3 + dx);
        if (!q.known[n]) std::memcpy(at(x, y), texel(*q.tile, std::clamp(x, 0, w - 1), std::clamp(y, 0, h - 1)), 4);
        else if (q.around[n]) std::memcpy(at(x, y), texel(*q.around[n], (x + img::kTile) % img::kTile, (y + img::kTile) % img::kTile), 4);
    };
    for (int x = -1; x <= w; ++x) edge(x, -1), edge(x, h);
    for (int y = 0; y < h; ++y) edge(-1, y), edge(w, y);
    return out;
}

GlView::~GlView()
{
    releaseResources();
    // Le contexte est détruit après nos membres : il ne doit plus nous rappeler
    if (context()) disconnect(context(), nullptr, this, nullptr);
}

void GlView::releaseResources()
{
    if (!context() || !isValid()) return;
    makeCurrent();
    for (const auto& [key, t] : textures_) glDeleteTextures(1, &t.id);
    textures_.clear();
    tiles_.reset();
    checker_.reset();
    shadow_.reset();
    vbo_.destroy();
    vao_.destroy();
    doneCurrent();
}

void GlView::initializeGL()
{
    initializeOpenGLFunctions();
    // Le contexte est détruit puis recréé quand la vue change de fenêtre (panneau détaché) : les textures
    // sont alors perdues et seront refaites à la prochaine image.
    connect(context(), &QOpenGLContext::aboutToBeDestroyed, this, &GlView::releaseResources, Qt::UniqueConnection);
    textures_.clear();

    for (auto* made : {&tiles_, &checker_, &shadow_}) {
        // Un programme dont le contexte a disparu ne se relie plus jamais : il en faut un neuf
        *made = std::make_unique<QOpenGLShaderProgram>();
        QOpenGLShaderProgram* const program = made->get();
        program->addShaderFromSourceCode(QOpenGLShader::Vertex, kVertex);
        program->addShaderFromSourceCode(QOpenGLShader::Fragment, made == &tiles_     ? kTileFragment
                                                                  : made == &checker_ ? kCheckerFragment
                                                                                      : kShadowFragment);
        program->bindAttributeLocation("position", 0);
        program->bindAttributeLocation("texcoord", 1);
        program->link();
    }
    if (!vao_.isCreated()) vao_.create(); // sans effet là où les VAO n'existent pas
    if (!vbo_.isCreated()) vbo_.create();
    vbo_.setUsagePattern(QOpenGLBuffer::DynamicDraw);
}

void GlView::paintGL()
{
    ++frame_;
    const CanvasWidget::Painted painted(*canvas_);
    const QColor bg = canvas_->pasteboard();
    glClearColor(bg.redF(), bg.greenF(), bg.blueF(), 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    const CanvasWidget::Frame frame = canvas_->frame(canvas_->rect());
    if (!frame.document.isEmpty() && tiles_ && tiles_->isLinked() && checker_->isLinked()) {
        // Sommets : le damier d'abord, puis un rectangle par tuile. Coordonnées en pixels de la vue.
        const int pageSide = pageTiles() * kTextureSide;
        std::vector<Vertex> vertices;
        vertices.reserve(6 * (frame.tiles.size() + 2));
        pushQuad(vertices, frame.document, frame.document);
        // L'ombre, dessinée en dernier dans le tampon mais la première à l'écran
        const QRectF shade = frame.document.translated(0, CanvasWidget::kShadowOffset);
        const QRectF shadeQuad = shade.adjusted(-CanvasWidget::kShadowReach, -CanvasWidget::kShadowReach, CanvasWidget::kShadowReach, CanvasWidget::kShadowReach);
        for (const CanvasWidget::TileQuad& q : frame.tiles)
            pushQuad(vertices, q.target, QRectF((q.source.topLeft() + QPointF(1, 1) + pageSlot(q.key) * kTextureSide) / pageSide, q.source.size() / pageSide));
        pushQuad(vertices, shadeQuad, shadeQuad);

        QMatrix4x4 matrix;
        // À une densité fractionnaire, la surface compte un nombre entier de pixels, pas la vue. Qt en retranche un à la zone de
        // dessin, pas à celle de QPainter : l'image et ce qui se peint dessus prennent toutes deux la surface entière
        const double ratio = devicePixelRatioF();
        const QSize surface = (QSizeF(size()) * ratio).toSize();
        glViewport(0, 0, surface.width(), surface.height());
        matrix.ortho(0, static_cast<float>(surface.width() / ratio), static_cast<float>(surface.height() / ratio), 0, -1, 1);
        matrix.translate(static_cast<float>(-x()), static_cast<float>(-y())); // la vue peut déborder du canevas
        matrix *= QMatrix4x4(canvas_->viewRotation()); // rotation de l'affichage
        QOpenGLVertexArrayObject::Binder bind(&vao_);
        vbo_.bind();
        vbo_.allocate(vertices.data(), static_cast<int>(vertices.size() * sizeof(Vertex)));
        glEnableVertexAttribArray(0);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), nullptr);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<const void*>(2 * sizeof(float)));

        glDisable(GL_DEPTH_TEST);
        if (shadow_->isLinked() && canvas_->showsShadow()) {
            glEnable(GL_BLEND);
            glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
            shadow_->bind();
            shadow_->setUniformValue("matrix", matrix);
            shadow_->setUniformValue("box", QVector4D(static_cast<float>(shade.left()), static_cast<float>(shade.top()),
                                                     static_cast<float>(shade.right()), static_cast<float>(shade.bottom())));
            shadow_->setUniformValue("sigma", static_cast<float>(CanvasWidget::kShadowSigma));
            shadow_->setUniformValue("strength", static_cast<float>(CanvasWidget::kShadowStrength));
            glDrawArrays(GL_TRIANGLES, static_cast<GLint>(vertices.size() - 6), 6);
        }
        glDisable(GL_BLEND);
        const auto setChecker = [&](QOpenGLShaderProgram& program) {
            program.setUniformValue("origin", QVector2D(static_cast<float>(frame.document.x()), static_cast<float>(frame.document.y())));
            const Checkerboard& c = Checkerboard::current;
            const auto rgb = [](const QColor& k) { return QVector3D(k.redF(), k.greenF(), k.blueF()); };
            program.setUniformValue("cell", static_cast<float>(c.cell ? c.cell : 8));
            program.setUniformValue("light", rgb(c.cell ? c.light : QColor(Qt::white)));
            program.setUniformValue("dark", rgb(c.cell ? c.dark : QColor(Qt::white)));
        };
        checker_->bind();
        checker_->setUniformValue("matrix", matrix);
        setChecker(*checker_);
        glDrawArrays(GL_TRIANGLES, 0, 6);

        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA); // alpha prémultiplié
        tiles_->bind();
        tiles_->setUniformValue("matrix", matrix);
        setChecker(*tiles_);
        tiles_->setUniformValue("tile", 0);
        glActiveTexture(GL_TEXTURE0);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        tiles_->setUniformValue("side", static_cast<float>(pageSide));
        double footprint = 0;
        if (frame.smooth && !frame.tiles.empty()) {
            const CanvasWidget::TileQuad& q = frame.tiles.front();
            footprint = std::min(2.0, q.source.width() / (q.target.width() * devicePixelRatioF()));
            if (footprint < 1.0001) footprint = 0;
        }
        tiles_->setUniformValue("footprint", static_cast<float>(footprint));
        const CanvasWidget::TileQuad* any = frame.sharp && !frame.tiles.empty() ? &frame.tiles.front() : nullptr;
        tiles_->setUniformValue("sharp", any ? static_cast<float>(any->target.width() * ratio / any->source.width()) : 0.f);
        const GLint filter = frame.smooth || frame.sharp ? GL_LINEAR : GL_NEAREST;
        int first = 6;
        for (const CanvasWidget::TileQuad& q : frame.tiles) {
            Texture& t = textures_[pageKey(q.key)];
            if (!t.id) {
                glGenTextures(1, &t.id);
                glBindTexture(GL_TEXTURE_2D, t.id);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, pageSide, pageSide, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            } else {
                glBindTexture(GL_TEXTURE_2D, t.id);
            }
            const QPoint slot = pageSlot(q.key);
            Texture::Slot& kept = t.tiles[static_cast<size_t>(slot.y() * pageTiles() + slot.x())];
            if (!kept.filled || kept.version != q.version || kept.edges != q.edges) { // la tuile ou l'une de ses voisines a été recalculée
                glTexSubImage2D(GL_TEXTURE_2D, 0, slot.x() * kTextureSide, slot.y() * kTextureSide, kTextureSide, kTextureSide, GL_RGBA, GL_UNSIGNED_BYTE,
                                borderedTile(q).data());
                kept = {q.version, q.edges, true};
            }
            t.frame = frame_;
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
            glDrawArrays(GL_TRIANGLES, first, 6);
            first += 6;
        }
        glBindTexture(GL_TEXTURE_2D, 0);
        glDisableVertexAttribArray(0);
        glDisableVertexAttribArray(1);
        vbo_.release();
        tiles_->release();
        glDisable(GL_BLEND);

        // Les textures qui ne servent plus sont rendues quand il y en a trop
        const size_t budget = std::max<size_t>(256, frame.tiles.size() * 4) / static_cast<size_t>(pageTiles() * pageTiles());
        if (textures_.size() > budget) {
            for (auto it = textures_.begin(); it != textures_.end();) {
                if (it->second.frame != frame_) {
                    glDeleteTextures(1, &it->second.id);
                    it = textures_.erase(it);
                } else {
                    ++it;
                }
            }
        }
    }

    // Contour de la sélection, tracés en cours, forme du pinceau : les mêmes que dans l'affichage logiciel
    QPainter p(this);
    if (!pos().isNull()) { // du canevas à cette vue, qui en déborde ; resetTransform garde ce passage
        p.setWindow(canvas_->rect());
        p.setViewport(QRect(-pos(), canvas_->size()));
    }
    canvas_->paintOverlay(p, canvas_->rect(), frame);
}
