#include "filtergallery.h"

#include "colorpicker.h"

#include "adjustdialogs.h"
#include "canvaswidget.h"
#include "fullwindow.h"
#include "icons.h"
#include "imageio.h"
#include "pluginpreview.h"
#include "preferences.h"
#include "psdfiles.h"
#include "session.h"
#include "undokeys.h"

#include "core/document.h"
#include "core/filtergallery.h"
#include "core/nativepixels.h"
#include "core/psd/psdmap.h"

#include <QApplication>
#include <QCheckBox>
#include <QCollator>
#include <QColor>
#include <QComboBox>
#include <QElapsedTimer>
#include <QCoreApplication>
#include <QFileDialog>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMessageBox>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QPainter>
#include <QProgressBar>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QSettings>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <limits>
#include <functional>
#include <memory>
#include <numeric>
#include <utility>
#include <vector>

namespace g = img::gallery;

namespace {

// Noms de la version française de Photoshop, dans l'ordre de img::gallery::filters()
const char* const kFilterNames[47] = {
    QT_TRANSLATE_NOOP("FilterGallery", "Crayon de couleur"), QT_TRANSLATE_NOOP("FilterGallery", "Découpage"),
    QT_TRANSLATE_NOOP("FilterGallery", "Pinceau à sec"), QT_TRANSLATE_NOOP("FilterGallery", "Grain photo"),
    QT_TRANSLATE_NOOP("FilterGallery", "Fresque"), QT_TRANSLATE_NOOP("FilterGallery", "Néon"),
    QT_TRANSLATE_NOOP("FilterGallery", "Barbouillage"), QT_TRANSLATE_NOOP("FilterGallery", "Couteau à palette"),
    QT_TRANSLATE_NOOP("FilterGallery", "Emballage plastique"), QT_TRANSLATE_NOOP("FilterGallery", "Contour postérisé"),
    QT_TRANSLATE_NOOP("FilterGallery", "Pastels"), QT_TRANSLATE_NOOP("FilterGallery", "Etalement"),
    QT_TRANSLATE_NOOP("FilterGallery", "Eponge"), QT_TRANSLATE_NOOP("FilterGallery", "Sous-couche"),
    QT_TRANSLATE_NOOP("FilterGallery", "Aquarelle"), QT_TRANSLATE_NOOP("FilterGallery", "Contour accentué"),
    QT_TRANSLATE_NOOP("FilterGallery", "Diagonales"), QT_TRANSLATE_NOOP("FilterGallery", "Croisillons"),
    QT_TRANSLATE_NOOP("FilterGallery", "Noir/Blanc"), QT_TRANSLATE_NOOP("FilterGallery", "Contour encré"),
    QT_TRANSLATE_NOOP("FilterGallery", "Effet pointilliste"), QT_TRANSLATE_NOOP("FilterGallery", "Aérographe"),
    QT_TRANSLATE_NOOP("FilterGallery", "Sumi-e"), QT_TRANSLATE_NOOP("FilterGallery", "Lueur diffuse"),
    QT_TRANSLATE_NOOP("FilterGallery", "Verre"), QT_TRANSLATE_NOOP("FilterGallery", "Océan"),
    QT_TRANSLATE_NOOP("FilterGallery", "Bas-relief"), QT_TRANSLATE_NOOP("FilterGallery", "Craie/Fusain"),
    QT_TRANSLATE_NOOP("FilterGallery", "Fusain"), QT_TRANSLATE_NOOP("FilterGallery", "Chrome"),
    QT_TRANSLATE_NOOP("FilterGallery", "Crayon Conté"), QT_TRANSLATE_NOOP("FilterGallery", "Plume calligraphique"),
    QT_TRANSLATE_NOOP("FilterGallery", "Motif de demi-teintes"), QT_TRANSLATE_NOOP("FilterGallery", "Papier gaufré"),
    QT_TRANSLATE_NOOP("FilterGallery", "Photocopie"), QT_TRANSLATE_NOOP("FilterGallery", "Plâtre"),
    QT_TRANSLATE_NOOP("FilterGallery", "Réticulation"), QT_TRANSLATE_NOOP("FilterGallery", "Tampon"),
    QT_TRANSLATE_NOOP("FilterGallery", "Contour déchiré"), QT_TRANSLATE_NOOP("FilterGallery", "Papier humide"),
    QT_TRANSLATE_NOOP("FilterGallery", "Contour lumineux"), QT_TRANSLATE_NOOP("FilterGallery", "Craquelure"),
    QT_TRANSLATE_NOOP("FilterGallery", "Grain"), QT_TRANSLATE_NOOP("FilterGallery", "Effet mosaïque"),
    QT_TRANSLATE_NOOP("FilterGallery", "Patchwork"), QT_TRANSLATE_NOOP("FilterGallery", "Vitrail"),
    QT_TRANSLATE_NOOP("FilterGallery", "Placage de texture")};

const char* const kCategoryNames[6] = {QT_TRANSLATE_NOOP("FilterGallery", "Artistiques"), QT_TRANSLATE_NOOP("FilterGallery", "Contours"),
                                       QT_TRANSLATE_NOOP("FilterGallery", "Distorsion"),  QT_TRANSLATE_NOOP("FilterGallery", "Esquisse"),
                                       QT_TRANSLATE_NOOP("FilterGallery", "Esthétiques"), QT_TRANSLATE_NOOP("FilterGallery", "Textures")};

// Libellés des réglages (clé du réglage, ou « filtre.clé » quand un filtre le nomme autrement)
struct Label {
    const char* key;
    const char* text;
};
const Label kLabels[] = {
    {"pencilWidth", QT_TRANSLATE_NOOP("FilterGallery", "Épaisseur du crayon")},
    {"strokePressure", QT_TRANSLATE_NOOP("FilterGallery", "Pression du trait")},
    {"paperBrightness", QT_TRANSLATE_NOOP("FilterGallery", "Luminosité du papier")},
    {"numberOfLevels", QT_TRANSLATE_NOOP("FilterGallery", "Nombre de niveaux")},
    {"edgeSimplicity", QT_TRANSLATE_NOOP("FilterGallery", "Simplicité des contours")},
    {"edgeFidelity", QT_TRANSLATE_NOOP("FilterGallery", "Fidélité des contours")},
    {"brushSize", QT_TRANSLATE_NOOP("FilterGallery", "Taille du pinceau")},
    {"brushDetail", QT_TRANSLATE_NOOP("FilterGallery", "Détail")},
    {"texture", QT_TRANSLATE_NOOP("FilterGallery", "Texture")},
    {"grain", QT_TRANSLATE_NOOP("FilterGallery", "Grain")},
    {"highlightArea", QT_TRANSLATE_NOOP("FilterGallery", "Zone de lumière")},
    {"intensity", QT_TRANSLATE_NOOP("FilterGallery", "Intensité")},
    {"glowSize", QT_TRANSLATE_NOOP("FilterGallery", "Taille de la lueur")},
    {"glowBrightness", QT_TRANSLATE_NOOP("FilterGallery", "Luminosité de la lueur")},
    {"sharpness", QT_TRANSLATE_NOOP("FilterGallery", "Netteté")},
    {"brushType", QT_TRANSLATE_NOOP("FilterGallery", "Type de pinceau")},
    {"strokeSize", QT_TRANSLATE_NOOP("FilterGallery", "Taille du trait")},
    {"strokeDetail", QT_TRANSLATE_NOOP("FilterGallery", "Détail du trait")},
    {"softness", QT_TRANSLATE_NOOP("FilterGallery", "Adoucissement")},
    {"highlightStrength", QT_TRANSLATE_NOOP("FilterGallery", "Intensité des tons clairs")},
    {"detail", QT_TRANSLATE_NOOP("FilterGallery", "Détail")},
    {"smoothness", QT_TRANSLATE_NOOP("FilterGallery", "Lissage")},
    {"edgeThickness", QT_TRANSLATE_NOOP("FilterGallery", "Épaisseur des contours")},
    {"edgeIntensity", QT_TRANSLATE_NOOP("FilterGallery", "Intensité des contours")},
    {"posterization", QT_TRANSLATE_NOOP("FilterGallery", "Postérisation")},
    {"strokeLength", QT_TRANSLATE_NOOP("FilterGallery", "Longueur du trait")},
    {"scaling", QT_TRANSLATE_NOOP("FilterGallery", "Mise à l'échelle")},
    {"relief", QT_TRANSLATE_NOOP("FilterGallery", "Relief")},
    {"light", QT_TRANSLATE_NOOP("FilterGallery", "Lumière")},
    {"invert", QT_TRANSLATE_NOOP("FilterGallery", "Inverser")},
    {"definition", QT_TRANSLATE_NOOP("FilterGallery", "Définition")},
    {"textureCoverage", QT_TRANSLATE_NOOP("FilterGallery", "Couverture de la texture")},
    {"shadowIntensity", QT_TRANSLATE_NOOP("FilterGallery", "Intensité des ombres")},
    {"edgeWidth", QT_TRANSLATE_NOOP("FilterGallery", "Largeur des contours")},
    {"edgeBrightness", QT_TRANSLATE_NOOP("FilterGallery", "Luminosité des contours")},
    {"directionBalance", QT_TRANSLATE_NOOP("FilterGallery", "Équilibre de la direction")},
    {"strength", QT_TRANSLATE_NOOP("FilterGallery", "Intensité")},
    {"balance", QT_TRANSLATE_NOOP("FilterGallery", "Équilibre")},
    {"blackIntensity", QT_TRANSLATE_NOOP("FilterGallery", "Intensité du noir")},
    {"whiteIntensity", QT_TRANSLATE_NOOP("FilterGallery", "Intensité du blanc")},
    {"darkIntensity", QT_TRANSLATE_NOOP("FilterGallery", "Intensité des tons foncés")},
    {"lightIntensity", QT_TRANSLATE_NOOP("FilterGallery", "Intensité des tons clairs")},
    {"stainedGlass.lightIntensity", QT_TRANSLATE_NOOP("FilterGallery", "Intensité de la lumière")},
    {"sprayRadius", QT_TRANSLATE_NOOP("FilterGallery", "Rayon de pulvérisation")},
    {"strokeDirection", QT_TRANSLATE_NOOP("FilterGallery", "Direction du trait")},
    {"strokeWidth", QT_TRANSLATE_NOOP("FilterGallery", "Largeur du trait")},
    {"contrast", QT_TRANSLATE_NOOP("FilterGallery", "Contraste")},
    {"graininess", QT_TRANSLATE_NOOP("FilterGallery", "Granularité")},
    {"glowAmount", QT_TRANSLATE_NOOP("FilterGallery", "Intensité de la lueur")},
    {"clearAmount", QT_TRANSLATE_NOOP("FilterGallery", "Atténuation")},
    {"distortion", QT_TRANSLATE_NOOP("FilterGallery", "Distorsion")},
    {"rippleSize", QT_TRANSLATE_NOOP("FilterGallery", "Taille des ondulations")},
    {"rippleMagnitude", QT_TRANSLATE_NOOP("FilterGallery", "Amplitude des ondulations")},
    {"charcoalArea", QT_TRANSLATE_NOOP("FilterGallery", "Zone de fusain")},
    {"chalkArea", QT_TRANSLATE_NOOP("FilterGallery", "Zone de craie")},
    {"charcoalThickness", QT_TRANSLATE_NOOP("FilterGallery", "Épaisseur du fusain")},
    {"lightDarkBalance", QT_TRANSLATE_NOOP("FilterGallery", "Équilibre clair/foncé")},
    {"foregroundLevel", QT_TRANSLATE_NOOP("FilterGallery", "Niveau du premier plan")},
    {"backgroundLevel", QT_TRANSLATE_NOOP("FilterGallery", "Niveau de l'arrière-plan")},
    {"size", QT_TRANSLATE_NOOP("FilterGallery", "Taille")},
    {"patternType", QT_TRANSLATE_NOOP("FilterGallery", "Type de motif")},
    {"imageBalance", QT_TRANSLATE_NOOP("FilterGallery", "Équilibre de l'image")},
    {"darkness", QT_TRANSLATE_NOOP("FilterGallery", "Obscurité")},
    {"density", QT_TRANSLATE_NOOP("FilterGallery", "Densité")},
    {"fiberLength", QT_TRANSLATE_NOOP("FilterGallery", "Longueur des fibres")},
    {"brightness", QT_TRANSLATE_NOOP("FilterGallery", "Luminosité")},
    {"crackSpacing", QT_TRANSLATE_NOOP("FilterGallery", "Espacement des craquelures")},
    {"crackDepth", QT_TRANSLATE_NOOP("FilterGallery", "Profondeur des craquelures")},
    {"crackBrightness", QT_TRANSLATE_NOOP("FilterGallery", "Luminosité des craquelures")},
    {"grainType", QT_TRANSLATE_NOOP("FilterGallery", "Type de grain")},
    {"tileSize", QT_TRANSLATE_NOOP("FilterGallery", "Taille des carreaux")},
    {"groutWidth", QT_TRANSLATE_NOOP("FilterGallery", "Largeur des joints")},
    {"lightenGrout", QT_TRANSLATE_NOOP("FilterGallery", "Éclaircir les joints")},
    {"squareSize", QT_TRANSLATE_NOOP("FilterGallery", "Taille des carrés")},
    {"cellSize", QT_TRANSLATE_NOOP("FilterGallery", "Taille des cellules")},
    {"borderThickness", QT_TRANSLATE_NOOP("FilterGallery", "Épaisseur de la bordure")},
};

// Libellés des choix
const Label kChoices[] = {
    {"simple", QT_TRANSLATE_NOOP("FilterGallery", "Simple")},
    {"lightRough", QT_TRANSLATE_NOOP("FilterGallery", "Rugueux clair")},
    {"darkRough", QT_TRANSLATE_NOOP("FilterGallery", "Rugueux foncé")},
    {"wideSharp", QT_TRANSLATE_NOOP("FilterGallery", "Large net")},
    {"wideBlurry", QT_TRANSLATE_NOOP("FilterGallery", "Large flou")},
    {"sparkle", QT_TRANSLATE_NOOP("FilterGallery", "Scintillement")},
    {"canvas", QT_TRANSLATE_NOOP("FilterGallery", "Toile")},
    {"brick", QT_TRANSLATE_NOOP("FilterGallery", "Brique")},
    {"burlap", QT_TRANSLATE_NOOP("FilterGallery", "Toile de jute")},
    {"sandstone", QT_TRANSLATE_NOOP("FilterGallery", "Grès")},
    {"frosted", QT_TRANSLATE_NOOP("FilterGallery", "Givré")},
    {"blocks", QT_TRANSLATE_NOOP("FilterGallery", "Blocs")},
    {"tinyLens", QT_TRANSLATE_NOOP("FilterGallery", "Petite lentille")},
    {"bottom", QT_TRANSLATE_NOOP("FilterGallery", "Bas")},
    {"bottomLeft", QT_TRANSLATE_NOOP("FilterGallery", "Bas gauche")},
    {"left", QT_TRANSLATE_NOOP("FilterGallery", "Gauche")},
    {"topLeft", QT_TRANSLATE_NOOP("FilterGallery", "Haut gauche")},
    {"top", QT_TRANSLATE_NOOP("FilterGallery", "Haut")},
    {"topRight", QT_TRANSLATE_NOOP("FilterGallery", "Haut droite")},
    {"right", QT_TRANSLATE_NOOP("FilterGallery", "Droite")},
    {"bottomRight", QT_TRANSLATE_NOOP("FilterGallery", "Bas droite")},
    {"rightDiagonal", QT_TRANSLATE_NOOP("FilterGallery", "Diagonale droite")},
    {"horizontal", QT_TRANSLATE_NOOP("FilterGallery", "Horizontale")},
    {"leftDiagonal", QT_TRANSLATE_NOOP("FilterGallery", "Diagonale gauche")},
    {"vertical", QT_TRANSLATE_NOOP("FilterGallery", "Verticale")},
    {"dot", QT_TRANSLATE_NOOP("FilterGallery", "Point")},
    {"circle", QT_TRANSLATE_NOOP("FilterGallery", "Cercle")},
    {"line", QT_TRANSLATE_NOOP("FilterGallery", "Ligne")},
    {"regular", QT_TRANSLATE_NOOP("FilterGallery", "Normal")},
    {"soft", QT_TRANSLATE_NOOP("FilterGallery", "Doux")},
    {"sprinkles", QT_TRANSLATE_NOOP("FilterGallery", "Pluie")},
    {"clumped", QT_TRANSLATE_NOOP("FilterGallery", "Aggloméré")},
    {"contrasty", QT_TRANSLATE_NOOP("FilterGallery", "Contrasté")},
    {"enlarged", QT_TRANSLATE_NOOP("FilterGallery", "Agrandi")},
    {"stippled", QT_TRANSLATE_NOOP("FilterGallery", "Pointillé")},
    {"speckle", QT_TRANSLATE_NOOP("FilterGallery", "Moucheté")},
};

QString tr(const char* text) { return QCoreApplication::translate("FilterGallery", text); }

QString paramLabel(int filter, const std::string& key)
{
    const std::string scoped = g::filters()[static_cast<size_t>(filter)].key + '.' + key;
    for (const Label& l : kLabels)
        if (scoped == l.key) return tr(l.text);
    for (const Label& l : kLabels)
        if (key == l.key) return tr(l.text);
    return QString::fromStdString(key);
}

QString choiceLabel(const std::string& key)
{
    for (const Label& l : kChoices)
        if (key == l.key) return tr(l.text);
    return QString::fromStdString(key);
}

std::optional<g::Texture> loadTexture(QWidget* parent, const QString& title = tr(QT_TRANSLATE_NOOP("FilterGallery", "Charger une texture…")))
{
    QStringList patterns = psdfiles::patterns();
    for (const auto& ext : imageio::readableSuffixes()) patterns << QStringLiteral("*.") + ext;
    const auto filter = tr(QT_TRANSLATE_NOOP("FilterGallery", "Images (%1)")).arg(patterns.join(' '));
    const auto path = QFileDialog::getOpenFileName(parent, title, {}, filter);
    if (path.isEmpty()) return {};

    img::Document doc;
    QString error;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const bool ok = psdfiles::matches(path) ? psdfiles::read(path, doc, error) : imageio::read(path, {}, doc, error);
    const auto image = ok ? imageio::filePreview(doc, g::Texture::maxSide).convertToFormat(QImage::Format_RGBA8888_Premultiplied) : QImage();
    QApplication::restoreOverrideCursor();
    if (image.isNull()) {
        QMessageBox::warning(parent, title, error.isEmpty() ? tr(QT_TRANSLATE_NOOP("FilterGallery", "Impossible de lire la texture.")) : error);
        return {};
    }
    g::Texture result{image.width(), image.height(), {}};
    result.pixels.reserve(static_cast<size_t>(result.w * result.h));
    for (int y = 0; y < result.h; ++y) {
        const auto* row = image.constScanLine(y);
        for (int x = 0; x < result.w; ++x) {
            const auto* p = row + 4 * x;
            // Poser les transparences sur le gris moyen avant de calculer la hauteur.
            const int grey = (299 * p[0] + 587 * p[1] + 114 * p[2] + 500) / 1000;
            result.pixels.push_back(static_cast<uint8_t>(grey + (256 - p[3]) / 2));
        }
    }
    return result;
}

// L'ordre des listes de Photoshop, que ce soit celui des réglages enregistrés ou non (PhotoCraft #30059)
std::vector<int> choiceOrder(const std::string& key, const std::vector<std::string>& choices)
{
    static const std::vector<std::string> listed{"brick", "blocks", "burlap", "canvas", "frosted", "sandstone", "tinyLens", "circle", "dot", "line",
                                                 "bottom", "bottomLeft", "left", "topLeft", "top", "topRight", "right", "bottomRight"};
    std::vector<int> order(choices.size());
    std::iota(order.begin(), order.end(), 0);
    if (key == "texture" || key == "patternType" || key == "light")
        std::ranges::stable_sort(order, {}, [&](int c) { return std::ranges::find(listed, choices[static_cast<size_t>(c)]) - listed.begin(); });
    return order;
}

void showTexture(QComboBox* box, int row, const g::Texture& t)
{
    const QSignalBlocker block(box);
    if (box->count() == row) box->addItem(QString());
    const QImage image(t.pixels.data(), t.w, t.h, t.w, QImage::Format_Grayscale8);
    box->setItemIcon(row, QPixmap::fromImage(image.scaled(32, 32, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
    box->setItemText(row, tr(QT_TRANSLATE_NOOP("FilterGallery", "Personnalisée (%1 × %2)")).arg(t.w).arg(t.h));
    box->setItemData(row, QByteArray::fromStdString(t.encode()));
    box->setCurrentIndex(row);
}

std::array<float, 3> rgb(const QColor& c) { return {static_cast<float>(c.redF()), static_cast<float>(c.greenF()), static_cast<float>(c.blueF())}; }
QColor qcolor(const std::array<float, 3>& c) { return QColor::fromRgbF(c[0], c[1], c[2]); }

// L'état de la boîte : la pile (du premier effet appliqué au dernier) et le calque d'effet choisi
struct State {
    std::vector<g::Effect> stack;
    int current = 0;
};

QString encodeState(const State& s) { return QString::number(s.current) + QLatin1Char('#') + QString::fromStdString(g::encode(s.stack)); }

bool decodeState(const QString& text, State& s)
{
    const int hash = text.indexOf(QLatin1Char('#'));
    if (hash < 0) return false;
    State out;
    bool ok = false;
    out.current = text.left(hash).toInt(&ok);
    if (!ok || !g::decode(text.mid(hash + 1).toStdString(), out.stack) || out.stack.empty()) return false;
    out.current = std::clamp(out.current, 0, static_cast<int>(out.stack.size()) - 1);
    s = std::move(out);
    return true;
}

// Annuler et rétablir dans la boîte : l'état complet après chaque changement. Les valeurs qu'un même curseur traverse
// d'affilée font un seul pas
struct Steps {
    QStringList states;
    qsizetype at = -1;
    QString merge;
    QElapsedTimer clock;

    void push(const QString& state, const QString& key)
    {
        // Choisir un autre calque d'effet n'est pas un pas
        if (at >= 0 && QStringView(states[at]).sliced(states[at].indexOf(u'#')) == QStringView(state).sliced(state.indexOf(u'#'))) {
            states[at] = state;
            return;
        }
        // Un champ de texte a repris de lui-même la valeur d'avant : Rétablir rend celle qu'il a laissée
        if (!key.isEmpty() && at > 0 && at == states.size() - 1 && states[at - 1] == state) {
            --at;
            merge.clear();
            return;
        }
        const bool same = !key.isEmpty() && key == merge && at > 0 && at == states.size() - 1 && clock.elapsed() < 800;
        states.resize(at + 1);
        if (same) states[at] = state;
        else states << state;
        if (states.size() > 100) states.removeFirst();
        at = states.size() - 1;
        merge = key;
        clock.start();
    }
};

// Les vignettes montrent toutes le même petit paysage (80 × 56 : soleil, montagnes enneigées, lac), comme PhotoCraft :
// chaque filtre se reconnaît quel que soit le document
img::FloatImage thumbnailSample(int w, int h)
{
    img::FloatImage px(static_cast<size_t>(w) * static_cast<size_t>(h) * 4, 1.0f);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const int ridge = std::min(12 + std::abs(x - 22) / 2, 19 + std::abs(x - 58) / 3);
            std::array<float, 3> c;
            if (y >= 37) {
                const float water = static_cast<float>(56 - y) / (56 - 37);
                c = {.06f + .14f * water, .24f + .25f * water, .32f + .26f * water};
            } else if (y >= ridge) {
                c = y < ridge + 5 ? std::array{.84f, .89f, .94f} : std::array{.17f, .31f, .27f};
            } else if ((x - 58) * (x - 58) + (y - 11) * (y - 11) <= 36) {
                c = {.98f, .65f, .17f};
            } else {
                const float sky = static_cast<float>(y) / 37;
                c = {.12f + .48f * sky, .32f + .37f * sky, .66f + .19f * sky};
            }
            std::copy(c.begin(), c.end(), px.begin() + static_cast<std::ptrdiff_t>((y * w + x) * 4));
        }
    return px;
}

// Les touches de l'espace de travail : celles que le champ ou la liste en cours n'a pas prises arrivent à la boîte
class KeyFilter : public QObject {
public:
    explicit KeyFilter(QDialog* dialog) : QObject(dialog) { dialog->installEventFilter(this); }
    std::vector<std::pair<QKeyCombination, std::function<void()>>> actions;

protected:
    bool eventFilter(QObject*, QEvent* e) override
    {
        if (e->type() != QEvent::KeyPress && e->type() != QEvent::ShortcutOverride) return false;
        auto* k = static_cast<QKeyEvent*>(e);
        const QKeyCombination pressed(k->modifiers() & ~Qt::KeypadModifier, Qt::Key(k->key()));
        for (const auto& [key, run] : actions) {
            if (key != pressed) continue;
            if (e->type() == QEvent::ShortcutOverride) e->accept();
            else run();
            return true;
        }
        return false;
    }
};

// Vignette d'un filtre, à ses réglages par défaut (encre noire, papier blanc) ; gardée d'une ouverture à l'autre
const QImage& thumbnail(int filter)
{
    constexpr int w = 80, h = 56;
    static std::array<QImage, 47> done;
    QImage& out = done[static_cast<size_t>(filter)];
    if (!out.isNull()) return out;
    static const img::FloatImage sample = thumbnailSample(w, h);
    img::FloatImage px = sample;
    g::apply({g::makeEffect(filter)}, px, w, h, 0, 0, {0, 0, w, h});
    out = QImage(w, h, QImage::Format_RGBA8888);
    for (int y = 0; y < h; ++y) {
        uchar* o = out.scanLine(y);
        for (int x = 0; x < w * 4; ++x) o[x] = static_cast<uchar>(std::lround(std::clamp(px[static_cast<size_t>(y * w * 4 + x)], 0.0f, 1.0f) * 255));
    }
    return out;
}

// Liste des calques d'effet : un clic sur l'œil, ou Espace, masque ou montre l'effet
class EffectList : public QListWidget {
public:
    std::function<void(int row)> toggled;
    using QListWidget::QListWidget;

protected:
    void keyPressEvent(QKeyEvent* e) override
    {
        if (e->key() == Qt::Key_Space && e->modifiers() == Qt::NoModifier && currentRow() >= 0) {
            if (toggled && !e->isAutoRepeat()) toggled(currentRow());
            return;
        }
        QListWidget::keyPressEvent(e);
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        if (QListWidgetItem* item = itemAt(e->position().toPoint()); item && e->position().x() < visualItemRect(item).left() + iconSize().width() + 8) {
            if (toggled) toggled(row(item));
            e->accept();
            return;
        }
        QListWidget::mousePressEvent(e);
    }
};

FilterFn galleryRender(const std::vector<g::Effect>& stack, img::Rect docBounds)
{
    // Découpage, Chrome et la trame à points demandent le document entier.
    const auto reach = g::reach(stack) >= 1 << 20 ? img::FilterReach::Canvas : img::FilterReach::Layer;
    const auto render = [stack, docBounds](img::FloatImage& px, int w, int h, int x0, int y0) {
        g::apply(stack, px, w, h, x0, y0, docBounds);
    };
    const auto exact = [stack, docBounds](img::FloatImage& px, img::FloatImage&, const img::DocumentColor& c, int w, int h, int x0, int y0) {
        // Les couleurs choisies, dans la lumière du document (linéaire en 32 bits).
        auto effects = stack;
        for (auto& e : effects) {
            e.foreground = img::documentRgb(&c, e.foreground);
            e.background = img::documentRgb(&c, e.background);
            e.color = img::documentRgb(&c, e.color);
        }
        g::apply(effects, px, w, h, x0, y0, docBounds, c.format.sample);
    };
    return {render, reach, {img::FilterSamples::Rgb, exact, {}}};
}

} // namespace

QString galleryFilterName(int filter) { return filter >= 0 && filter < 47 ? tr(kFilterNames[filter]) : QString(); }
QString galleryCategoryName(int category) { return category >= 0 && category < 6 ? tr(kCategoryNames[category]) : QString(); }

bool chooseGalleryTextures(QWidget* parent, img::psd::PendingGallery& pending)
{
    auto stack = g::recorded(pending.fields);
    if (stack.empty() || pending.fields.size() < 2) return false;
    for (const auto& [index, name] : pending.textures) {
        if (index >= stack.size()) return false;
        auto& effect = stack[index];
        const auto title = tr(QT_TRANSLATE_NOOP("FilterGallery", "Incorporer « %1 » pour %2…"))
                               .arg(QString::fromStdString(name), galleryFilterName(effect.filter));
        auto t = loadTexture(parent, title);
        if (!t || !effect.setTexture(t->w, t->h, std::move(t->pixels))) return false;
    }
    pending.fields[1] = "l:" + std::to_string(stack.size() - 1) + "#" + g::encode(stack);
    return true;
}

std::optional<FilterFn> recordedFilterGallery(const std::vector<std::string>& values, img::Rect docBounds)
{
    const auto stack = g::recorded(values);
    if (stack.empty()) return {};
    return galleryRender(stack, docBounds);
}

std::optional<LastFilter> runFilterGallery(QWidget* parent, Session* session, const QColor& foreground, const QColor& background, int initialFilter)
{
    const QString name = tr(QT_TRANSLATE_NOOP("FilterGallery", "Galerie de filtres"));
    AdjustDialog dlg(parent, session, name);
    dlg.setObjectName(QStringLiteral("filterGallery"));
    auto state = std::make_shared<State>();
    // L'accès direct rappelle le dernier réglage de cet effet seul. Il ne
    // doit ni réappliquer ni écraser la pile de la commande Galerie de filtres.
    const bool direct = initialFilter >= 0 && static_cast<size_t>(initialFilter) < g::filters().size();
    const auto settingsKey = direct ? QStringLiteral("filter/galleryPreset/") + QString::fromStdString(g::filters()[static_cast<size_t>(initialFilter)].key)
                                    : QStringLiteral("filter/gallery");
    if (!decodeState(QSettings().value(settingsKey).toString(), *state) ||
        (direct && (state->stack.size() != 1 || state->stack.front().filter != initialFilter || !state->stack.front().visible))) {
        state->current = 0;
        state->stack = {g::makeEffect(direct ? initialFilter : 0)};
    }
    for (g::Effect& e : state->stack) {
        e.foreground = rgb(foreground);
        e.background = rgb(background);
    }
    const img::Rect docBounds = session->doc().bounds();

    // Tout l'état tient dans ce champ caché : les actions et les filtres dynamiques le relèvent et le rejouent
    auto* field = new QLineEdit(&dlg);
    field->setObjectName(QStringLiteral("galleryState"));
    // Une seule texture incorporée peut dépasser les 65 536 caractères.
    field->setMaxLength(std::numeric_limits<int>::max());
    field->hide();

    // ---- Aperçu
    PluginPreview::Process process;
    process.apply = [docBounds, sample = session->doc().color.format.sample](img::FloatImage& px, const img::Rect& context, const img::json::Value& params) {
        State s;
        if (decodeState(QString::fromStdString(params.toString()), s)) g::apply(s.stack, px, context.w, context.h, context.x, context.y, docBounds, sample);
    };
    process.overlap = [](const img::json::Value& params) {
        State s;
        return decodeState(QString::fromStdString(params.toString()), s) ? g::reach(s.stack) : 0;
    };
    process.smallest = [](const img::json::Value& params) {
        State s;
        return decodeState(QString::fromStdString(params.toString()), s) ? g::smallestScale(s.stack) : 1.0;
    };
    process.reduced = [sample = session->doc().color.format.sample](img::FloatImage& px, const img::Rect& context, const img::Rect& page, double scale,
                                                                    const img::json::Value& params) {
        State s;
        if (decodeState(QString::fromStdString(params.toString()), s)) g::apply(g::reduced(s.stack, scale), px, context.w, context.h, context.x, context.y, page, sample);
    };
    process.reducedOverlap = [](double scale, const img::json::Value& params) {
        State s;
        return decodeState(QString::fromStdString(params.toString()), s) ? g::reach(g::reduced(s.stack, scale)) : 0;
    };
    auto* left = new QWidget;
    auto* column = new QVBoxLayout(left);
    column->setContentsMargins(0, 0, 6, 0);
    auto* view = new PluginPreview(session, process);
    view->setObjectName(QStringLiteral("galleryPreview"));
    view->setCompared(false);
    view->setFitLimit(fullwindow::kMaxFit);
    view->setWheelZooms(Preferences::load().wheelZooms);
    view->setMinimumSize(200, 200);
    view->setFocusPolicy(Qt::ClickFocus);
    column->addWidget(view, 1);
    auto* zoomBar = new QHBoxLayout;
    const auto zoomButton = [&](const char* icon, const QString& tip) {
        auto* b = new QToolButton;
        b->setIcon(icons::get(QString::fromLatin1(icon)));
        b->setToolTip(tip);
        b->setAutoRaise(true);
        zoomBar->addWidget(b);
        return b;
    };
    QToolButton* zoomOut = zoomButton("zoom-out", tr(QT_TRANSLATE_NOOP("FilterGallery", "Zoom arrière")));
    QToolButton* zoomIn = zoomButton("zoom-in", tr(QT_TRANSLATE_NOOP("FilterGallery", "Zoom avant")));
    auto* zoomBox = new QComboBox;
    zoomBox->setObjectName(QStringLiteral("galleryZoom"));
    zoomBox->setProperty("actionSkip", true);
    zoomBox->addItem(tr(QT_TRANSLATE_NOOP("FilterGallery", "Adapter à la vue")), 0.0);
    for (const double z : {.125, .25, .5, 1.0, 2.0, 4.0}) zoomBox->addItem(fullwindow::percent(z), z);
    // Le champ montre le zoom de la vue ; la liste propose les valeurs habituelles
    zoomBox->setEditable(true);
    zoomBox->lineEdit()->setReadOnly(true);
    zoomBox->setMinimumContentsLength(14);
    QObject::connect(view, &PluginPreview::zoomChanged, zoomBox, [view, zoomBox] {
        zoomBox->setEditText(fullwindow::percent(view->zoom()));
    });
    zoomBar->addWidget(zoomBox);
    // Pendant un long calcul, son avancement ; ensuite le temps qu'il a pris
    auto* note = new QLabel;
    note->setObjectName(QStringLiteral("galleryNote"));
    note->setEnabled(false);
    // La hauteur de la barre ne dépend pas de ce qu'elle montre : sinon la vue changerait de taille à chaque calcul
    QSizePolicy steady = note->sizePolicy();
    steady.setRetainSizeWhenHidden(true);
    note->setSizePolicy(steady);
    auto* progress = new QProgressBar;
    progress->setObjectName(QStringLiteral("galleryProgress"));
    progress->setRange(0, 100);
    progress->setTextVisible(false);
    progress->setFixedSize(120, 6);
    progress->hide();
    QObject::connect(view, &PluginPreview::computing, progress, [=](int percent) {
        progress->setValue(percent);
        progress->setVisible(percent < 100);
        note->setVisible(percent >= 100);
    });
    QObject::connect(view, &PluginPreview::computed, note, [=](double ms) {
        progress->hide();
        note->setText(tr(QT_TRANSLATE_NOOP("FilterGallery", "Aperçu : %1 ms")).arg(QLocale().toString(qRound(ms))));
        note->show();
    });
    zoomBar->addSpacing(8);
    zoomBar->addWidget(progress);
    zoomBar->addWidget(note);
    zoomBar->addStretch(1);
    zoomBar->setContentsMargins(6, 0, 0, 0);
    column->addLayout(zoomBar);
    const auto step = [view](bool in) { view->zoomTo(CanvasWidget::nextZoomStop(view->zoom(), in)); };
    QObject::connect(zoomOut, &QToolButton::clicked, view, [=] { step(false); });
    QObject::connect(zoomIn, &QToolButton::clicked, view, [=] { step(true); });
    auto* keys = new KeyFilter(&dlg);
    const auto shortcut = [keys](QKeyCombination key, std::function<void()> run) { keys->actions.emplace_back(key, std::move(run)); };
    for (const auto key : {Qt::Key_Plus, Qt::Key_Equal}) shortcut(Qt::CTRL | key, [=] { step(true); });
    shortcut(Qt::CTRL | Qt::SHIFT | Qt::Key_Plus, [=] { step(true); });
    shortcut(Qt::CTRL | Qt::Key_Minus, [=] { step(false); });
    shortcut(Qt::CTRL | Qt::Key_0, [=] { view->fit(); });
    shortcut(Qt::CTRL | Qt::Key_1, [=] { view->zoomTo(1); });
    QObject::connect(zoomBox, &QComboBox::activated, view, [=](int i) {
        const double z = zoomBox->itemData(i).toDouble();
        if (z <= 0) view->fit();
        else view->zoomTo(z);
    });

    // ---- Dossiers de filtres
    auto* folders = new QWidget;
    folders->setObjectName(QStringLiteral("galleryFolders"));
    folders->setProperty("actionSkip", true);
    auto* folderColumn = new QVBoxLayout(folders);
    folderColumn->setContentsMargins(0, 0, 0, 0);
    folderColumn->setSpacing(2);
    const QSize thumbSize(80, 56);
    std::array<QListWidget*, 6> lists{};
    std::array<QToolButton*, 6> headers{};
    for (int c = 0; c < 6; ++c) {
        auto* header = new QToolButton;
        header->setObjectName(QStringLiteral("galleryFolder%1").arg(c));
        header->setText(galleryCategoryName(c));
        header->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        header->setAutoRaise(true);
        header->setCheckable(true);
        header->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        auto* list = new QListWidget;
        list->setObjectName(QStringLiteral("galleryList%1").arg(c));
        list->setViewMode(QListView::IconMode);
        list->setIconSize(thumbSize);
        list->setGridSize(thumbSize + QSize(16, 44));
        list->setResizeMode(QListView::Adjust);
        list->setMovement(QListView::Static);
        list->setWordWrap(true);
        list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        list->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        list->setFrameShape(QFrame::NoFrame);
        for (int f = 0; f < static_cast<int>(g::filters().size()); ++f) {
            if (g::filters()[static_cast<size_t>(f)].category != c) continue;
            auto* item = new QListWidgetItem(QIcon(QPixmap::fromImage(thumbnail(f))), galleryFilterName(f));
            item->setData(Qt::UserRole, f);
            item->setToolTip(galleryFilterName(f));
            list->addItem(item);
        }
        const int rows = (list->count() + 2) / 3;
        list->setFixedHeight(rows * list->gridSize().height() + 4);
        list->setMinimumWidth(3 * list->gridSize().width() + 8);
        list->setVisible(false);
        QObject::connect(header, &QToolButton::toggled, list, [header, list](bool on) {
            header->setIcon(icons::get(on ? QStringLiteral("chevron-down") : QStringLiteral("chevron-right")));
            list->setVisible(on);
        });
        header->setIcon(icons::get(QStringLiteral("chevron-right")));
        folderColumn->addWidget(header);
        folderColumn->addWidget(list);
        lists[static_cast<size_t>(c)] = list;
        headers[static_cast<size_t>(c)] = header;
    }
    // Les dossiers ouverts la dernière fois ; celui du filtre en cours s'ouvre de toute façon
    const auto foldersKey = QStringLiteral("filter/galleryFolders");
    const int opened = QSettings().value(foldersKey, 0).toInt();
    for (int c = 0; c < 6; ++c) headers[static_cast<size_t>(c)]->setChecked(opened >> c & 1);
    folderColumn->addStretch(1);
    auto* folderScroll = new QScrollArea;
    folderScroll->setObjectName(QStringLiteral("galleryFolderArea"));
    folderScroll->setWidget(folders);
    folderScroll->setWidgetResizable(true);
    folderScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    folderScroll->setMinimumWidth(lists[0]->minimumWidth() + 24);

    // ---- Colonne de droite : OK et Annuler, le filtre, ses réglages, les calques d'effet
    auto* right = new QWidget;
    right->setProperty("actionSkip", true);
    right->setMinimumWidth(260);
    auto* rightColumn = new QVBoxLayout(right);
    rightColumn->setContentsMargins(0, 0, 0, 0);
    // Les boutons de la boîte passent en haut de cette colonne, comme dans Photoshop ; pas de case Aperçu
    auto* topRow = new QHBoxLayout;
    auto* okCancel = new QVBoxLayout;
    while (dlg.buttons()->count() > 0) {
        QLayoutItem* item = dlg.buttons()->takeAt(0);
        if (QWidget* w = item->widget()) {
            if (qobject_cast<QCheckBox*>(w)) w->hide();
            else okCancel->addWidget(w);
        }
        delete item;
    }
    // Masquer ou montrer les dossiers de filtres
    auto* foldersToggle = new QToolButton;
    foldersToggle->setObjectName(QStringLiteral("galleryFoldersToggle"));
    foldersToggle->setIcon(icons::get(QStringLiteral("chevron-left")));
    foldersToggle->setToolTip(tr(QT_TRANSLATE_NOOP("FilterGallery", "Afficher/masquer les vignettes des filtres")));
    foldersToggle->setAutoRaise(true);
    QObject::connect(foldersToggle, &QToolButton::clicked, folderScroll, [folderScroll, foldersToggle] {
        folderScroll->setVisible(!folderScroll->isVisible());
        foldersToggle->setIcon(icons::get(folderScroll->isVisible() ? QStringLiteral("chevron-left") : QStringLiteral("chevron-right")));
    });
    topRow->addWidget(foldersToggle, 0, Qt::AlignTop);
    topRow->addStretch(1);
    topRow->addLayout(okCancel);
    rightColumn->addLayout(topRow);
    // Tous les filtres, par ordre alphabétique
    auto* filterBox = new QComboBox;
    filterBox->setObjectName(QStringLiteral("galleryFilter"));
    {
        std::vector<int> order(g::filters().size());
        std::iota(order.begin(), order.end(), 0);
        QCollator collator;
        std::sort(order.begin(), order.end(), [&](int a, int b) { return collator.compare(galleryFilterName(a), galleryFilterName(b)) < 0; });
        for (int f : order) filterBox->addItem(galleryFilterName(f), f);
    }
    rightColumn->addWidget(filterBox);
    auto* settings = new QWidget;
    settings->setObjectName(QStringLiteral("gallerySettings"));
    auto* grid = new QGridLayout(settings);
    grid->setContentsMargins(0, 6, 0, 6);
    grid->setColumnStretch(0, 1);
    rightColumn->addWidget(settings);
    rightColumn->addStretch(45);
    auto* effects = new EffectList;
    effects->setObjectName(QStringLiteral("galleryEffects"));
    effects->setIconSize(QSize(16, 16));
    effects->setDragDropMode(QAbstractItemView::InternalMove);
    effects->setDefaultDropAction(Qt::MoveAction);
    effects->setMinimumHeight(190);
    rightColumn->addWidget(effects, 55); // un peu plus de la moitié de la place restante (PhotoCraft #10335)
    auto* effectButtons = new QHBoxLayout;
    const auto moveButton = [&](const char* object, const char* icon, const QString& tip) {
        auto* b = new QToolButton;
        b->setObjectName(QLatin1String(object));
        b->setIcon(icons::get(QLatin1String(icon)));
        b->setToolTip(tip);
        b->setAutoRaise(true);
        effectButtons->addWidget(b);
        return b;
    };
    auto* moveUp = moveButton("galleryMoveUp", "chevron-up", tr(QT_TRANSLATE_NOOP("FilterGallery", "Monter le calque d'effet")));
    auto* moveDown = moveButton("galleryMoveDown", "chevron-down", tr(QT_TRANSLATE_NOOP("FilterGallery", "Descendre le calque d'effet")));
    effectButtons->addStretch(1);
    auto* addEffect = new QToolButton;
    addEffect->setObjectName(QStringLiteral("galleryNewEffect"));
    addEffect->setIcon(icons::get(QStringLiteral("square-plus")));
    addEffect->setToolTip(tr(QT_TRANSLATE_NOOP("FilterGallery", "Nouveau calque d'effet")));
    addEffect->setAutoRaise(true);
    auto* deleteEffect = new QToolButton;
    deleteEffect->setObjectName(QStringLiteral("galleryDeleteEffect"));
    deleteEffect->setIcon(icons::get(QStringLiteral("trash-2")));
    deleteEffect->setToolTip(tr(QT_TRANSLATE_NOOP("FilterGallery", "Supprimer le calque d'effet")));
    deleteEffect->setAutoRaise(true);
    effectButtons->addWidget(addEffect);
    effectButtons->addWidget(deleteEffect);
    rightColumn->addLayout(effectButtons);

    auto* body = new QWidget;
    auto* bodyRow = new QHBoxLayout(body);
    bodyRow->setContentsMargins(0, 0, 0, 0);
    bodyRow->addWidget(folderScroll);
    bodyRow->addWidget(right);
    dlg.addRow(body);

    // ---- Synchronisation
    auto rebuilding = std::make_shared<bool>(false);
    std::function<void()> refreshAll;
    const img::Layer* layer = session->doc().activeLayer();
    const QString subject = layer ? QString::fromStdString(layer->name) : QString();
    const auto title = [&dlg, view, state, subject] {
        dlg.setWindowTitle(fullwindow::title(galleryFilterName(state->stack[static_cast<size_t>(state->current)].filter), subject, view->zoom()));
    };
    auto steps = std::make_shared<Steps>();
    // Après chaque changement : le champ caché, l'aperçu, le titre et un pas d'historique (key : le réglage qui glisse)
    const auto changed = [=](const QString& key = {}) {
        const QString text = encodeState(*state);
        steps->push(text, key);
        {
            const QSignalBlocker block(field);
            field->setText(text);
        }
        view->setParams(img::json::Value(text.toStdString()));
        title();
    };
    QObject::connect(view, &PluginPreview::zoomChanged, &dlg, title);
    // Réglages du filtre du calque d'effet choisi
    const auto buildSettings = [=]() {
        while (QLayoutItem* item = grid->takeAt(0)) {
            if (item->widget()) item->widget()->deleteLater();
            delete item;
        }
        g::Effect& e = state->stack[static_cast<size_t>(state->current)];
        const g::Filter& f = g::filters()[static_cast<size_t>(e.filter)];
        int row = 0;
        for (const g::Param& p : f.params) {
            const std::string key = p.key;
            if (p.kind == g::ParamKind::Range) {
                auto* spin = new QSpinBox;
                spin->setObjectName(QStringLiteral("gallery_") + QString::fromStdString(key));
                spin->setRange(static_cast<int>(p.min), static_cast<int>(p.max));
                spin->setValue(static_cast<int>(std::lround(e.get(key))));
                if (key == "scaling") spin->setSuffix(QStringLiteral(" %")); // PhotoCraft #30060
                auto* slider = new QSlider(Qt::Horizontal);
                slider->setRange(spin->minimum(), spin->maximum());
                slider->setValue(spin->value());
                QObject::connect(slider, &QSlider::valueChanged, spin, &QSpinBox::setValue);
                QObject::connect(spin, &QSpinBox::valueChanged, slider, [=](int v) {
                    {
                        const QSignalBlocker b(slider);
                        slider->setValue(v);
                    }
                    state->stack[static_cast<size_t>(state->current)].set(key, static_cast<float>(v));
                    changed(QString::fromStdString(key));
                });
                grid->addWidget(new QLabel(paramLabel(e.filter, key)), row, 0);
                grid->addWidget(spin, row++, 1);
                grid->addWidget(slider, row++, 0, 1, 2);
            } else if (p.kind == g::ParamKind::Choice) {
                auto* box = new QComboBox;
                box->setObjectName(QStringLiteral("gallery_") + QString::fromStdString(key));
                const std::vector<int> order = choiceOrder(key, p.choices); // les réglages gardent la place du choix dans p.choices
                for (const int c : order) box->addItem(choiceLabel(p.choices[static_cast<size_t>(c)]));
                const auto rowOf = [order](float value) { return static_cast<int>(std::ranges::find(order, static_cast<int>(value)) - order.begin()); };
                box->setCurrentIndex(rowOf(e.get(key)));
                const int presets = box->count();
                QObject::connect(box, &QComboBox::currentIndexChanged, box, [=](int i) {
                    auto& current = state->stack[static_cast<size_t>(state->current)];
                    if (i == presets && key == "texture") {
                        if (!current.setTexture(box->itemData(i).toByteArray().toStdString())) return;
                    } else if (i >= 0 && i < static_cast<int>(order.size())) {
                        current.set(key, static_cast<float>(order[static_cast<size_t>(i)]));
                    }
                    changed();
                });
                grid->addWidget(new QLabel(paramLabel(e.filter, key)), row, 0);
                grid->addWidget(box, row++, 1);
                if (key == "texture") {
                    if (e.texture()) showTexture(box, presets, *e.texture());
                    auto* load = new QPushButton(tr(QT_TRANSLATE_NOOP("FilterGallery", "Charger une texture…")));
                    load->setObjectName(QStringLiteral("galleryLoadTexture"));
                    load->setAutoDefault(false);
                    load->setToolTip(tr(QT_TRANSLATE_NOOP("FilterGallery", "Incorporer l’image en niveaux de gris, jusqu’à %1 px de côté.")).arg(g::Texture::maxSide));
                    grid->addWidget(load, row++, 0, 1, 2);
                    auto* fallback = new QLabel;
                    fallback->setObjectName(QStringLiteral("galleryTextureFallback"));
                    fallback->setWordWrap(true);
                    grid->addWidget(fallback, row++, 0, 1, 2);
                    const auto explain = [=] {
                        const auto& current = state->stack[static_cast<size_t>(state->current)];
                        fallback->setVisible(current.texture() != nullptr);
                        if (!current.texture()) return;
                        const auto preset = box->itemText(rowOf(current.get("texture")));
                        fallback->setText(tr(QT_TRANSLATE_NOOP("FilterGallery", "Si Photoshop recalcule ce filtre dynamique, il utilisera « %1 ».")).arg(preset));
                    };
                    explain();
                    QObject::connect(box, &QComboBox::currentIndexChanged, fallback, explain);
                    QObject::connect(load, &QPushButton::clicked, box, [=] {
                        auto t = loadTexture(load);
                        if (!t) return;
                        auto& current = state->stack[static_cast<size_t>(state->current)];
                        if (!current.setTexture(t->w, t->h, std::move(t->pixels))) return;
                        showTexture(box, presets, *current.texture());
                        explain();
                        changed();
                    });
                }
            } else {
                auto* check = new QCheckBox(paramLabel(e.filter, key));
                check->setObjectName(QStringLiteral("gallery_") + QString::fromStdString(key));
                check->setChecked(e.flag(key));
                QObject::connect(check, &QCheckBox::toggled, check, [=](bool on) {
                    state->stack[static_cast<size_t>(state->current)].set(key, on ? 1.0f : 0.0f);
                    changed();
                });
                grid->addWidget(check, row++, 0, 1, 2);
            }
        }
        if (f.colours) {
            auto* colours = new QLabel(tr(QT_TRANSLATE_NOOP("FilterGallery", "Utilise les couleurs de premier plan et d'arrière-plan.")));
            colours->setObjectName(QStringLiteral("galleryUsesColours"));
            colours->setWordWrap(true);
            colours->setEnabled(false);
            grid->addWidget(colours, row++, 0, 1, 2);
        }
        if (f.glow) {
            auto* swatch = new QPushButton;
            swatch->setObjectName(QStringLiteral("gallery_glowColor"));
            swatch->setFixedSize(40, 20);
            swatch->setAutoDefault(false);
            const auto paint = [swatch](const QColor& c) { swatch->setStyleSheet(QStringLiteral("background: %1; border: 1px solid #888;").arg(c.name())); };
            paint(qcolor(e.color));
            QObject::connect(swatch, &QPushButton::clicked, swatch, [=] {
                g::Effect& cur = state->stack[static_cast<size_t>(state->current)];
                const auto before = cur.color;
                const auto show = [&](const QColor& c) { // PhotoCraft #9886
                    cur.color = c == qcolor(before) ? before : rgb(c);
                    paint(c);
                    changed();
                };
                const QColor c = ColorPickerDialog::getColor(qcolor(before), swatch, paramLabel(cur.filter, "glowColor"), show);
                if (c.isValid()) show(c);
            });
            grid->addWidget(new QLabel(tr(QT_TRANSLATE_NOOP("FilterGallery", "Couleur de la lueur"))), row, 0);
            grid->addWidget(swatch, row++, 1, Qt::AlignLeft);
        }
    };
    // Liste des calques d'effet : le dernier appliqué en haut
    const auto buildEffects = [=] {
        const QSignalBlocker block(effects);
        effects->clear();
        const int n = static_cast<int>(state->stack.size());
        for (int row = 0; row < n; ++row) {
            const int i = n - 1 - row;
            const g::Effect& e = state->stack[static_cast<size_t>(i)];
            auto* item = new QListWidgetItem(icons::get(e.visible ? QStringLiteral("eye") : QStringLiteral("eye-off")), galleryFilterName(e.filter));
            item->setData(Qt::UserRole, i);
            item->setFlags(item->flags() | Qt::ItemIsDragEnabled);
            if (!e.visible) item->setForeground(effects->palette().brush(QPalette::Disabled, QPalette::Text));
            effects->addItem(item);
        }
        effects->setCurrentRow(n - 1 - state->current);
        deleteEffect->setEnabled(n > 1);
        moveUp->setEnabled(state->current < n - 1);
        moveDown->setEnabled(state->current > 0);
    };
    const auto selectThumbnail = [=] {
        const int f = state->stack[static_cast<size_t>(state->current)].filter;
        for (int c = 0; c < 6; ++c) {
            QListWidget* list = lists[static_cast<size_t>(c)];
            const QSignalBlocker block(list);
            list->clearSelection();
            for (int r = 0; r < list->count(); ++r)
                if (list->item(r)->data(Qt::UserRole).toInt() == f) {
                    list->setCurrentRow(r);
                    headers[static_cast<size_t>(c)]->setChecked(true);
                }
        }
        const QSignalBlocker block(filterBox);
        filterBox->setCurrentIndex(filterBox->findData(f));
    };
    refreshAll = [=] {
        *rebuilding = true;
        buildSettings();
        buildEffects();
        selectThumbnail();
        *rebuilding = false;
        changed();
    };
    // Choisir un filtre (vignette ou liste) : il remplace celui du calque d'effet choisi, à ses réglages par défaut
    const auto chooseFilter = [=](int f) {
        g::Effect& e = state->stack[static_cast<size_t>(state->current)];
        if (e.filter == f) return;
        g::Effect next = g::makeEffect(f);
        next.foreground = e.foreground;
        next.background = e.background;
        next.visible = e.visible;
        e = std::move(next);
        refreshAll();
    };
    for (QListWidget* list : lists)
        QObject::connect(list, &QListWidget::itemClicked, list, [=](QListWidgetItem* item) { chooseFilter(item->data(Qt::UserRole).toInt()); });
    QObject::connect(filterBox, &QComboBox::activated, filterBox, [=](int i) { chooseFilter(filterBox->itemData(i).toInt()); });
    QObject::connect(effects, &QListWidget::currentRowChanged, effects, [=](int row) {
        if (*rebuilding || row < 0) return;
        state->current = static_cast<int>(state->stack.size()) - 1 - row;
        refreshAll();
    });
    effects->toggled = [=](int row) {
        g::Effect& e = state->stack[state->stack.size() - 1 - static_cast<size_t>(row)];
        e.visible = !e.visible;
        refreshAll();
    };
    // Glisser un calque d'effet : la pile suit l'ordre de la liste
    QObject::connect(effects->model(), &QAbstractItemModel::rowsMoved, effects, [=] {
        QTimer::singleShot(0, effects, [=] {
            std::vector<g::Effect> order;
            int current = state->current;
            const int n = effects->count();
            for (int row = n - 1; row >= 0; --row) {
                const int was = effects->item(row)->data(Qt::UserRole).toInt();
                if (was == state->current) current = static_cast<int>(order.size());
                order.push_back(state->stack[static_cast<size_t>(was)]);
            }
            if (order.size() != state->stack.size()) return;
            state->stack = std::move(order);
            state->current = current;
            refreshAll();
        });
    });
    const auto shift = [=](int by) {
        const int to = state->current + by;
        if (to < 0 || to >= static_cast<int>(state->stack.size())) return;
        std::swap(state->stack[static_cast<size_t>(state->current)], state->stack[static_cast<size_t>(to)]);
        state->current = to;
        refreshAll();
    };
    QObject::connect(moveUp, &QToolButton::clicked, moveUp, [=] { shift(1); });
    QObject::connect(moveDown, &QToolButton::clicked, moveDown, [=] { shift(-1); });
    // Ctrl+Z et Ctrl+Maj+Z : la pile et ses réglages, pas à pas
    const auto travel = [=, &dlg](int by) {
        const qsizetype to = steps->at + by;
        State s;
        if (to < 0 || to >= steps->states.size() || !decodeState(steps->states[to], s)) return;
        steps->at = to;
        steps->merge.clear();
        *state = std::move(s);
        // Le réglage en cours reste celui où l'on tape : ses champs sont refaits
        const QWidget* focus = dlg.focusWidget();
        const QString field = focus && settings->isAncestorOf(focus) ? focus->objectName() : QString();
        refreshAll();
        if (!field.isEmpty())
            for (auto* w : settings->findChildren<QWidget*>(field))
                if (w != focus) {
                    w->show(); // un champ encore caché ne prend pas le clavier
                    w->setFocus();
                }
    };
    new UndoKeys(&dlg, [=](bool back) { travel(back ? -1 : 1); });
    shortcut(Qt::CTRL | Qt::Key_Z, [=] { travel(-1); });
    shortcut(Qt::CTRL | Qt::SHIFT | Qt::Key_Z, [=] { travel(1); });
    shortcut(Qt::CTRL | Qt::Key_Y, [=] { travel(1); });
    // Nouveau calque d'effet : une copie du calque choisi, au-dessus de lui
    QObject::connect(addEffect, &QToolButton::clicked, addEffect, [=] {
        const g::Effect copy = state->stack[static_cast<size_t>(state->current)];
        state->stack.insert(state->stack.begin() + state->current + 1, copy);
        ++state->current;
        refreshAll();
    });
    QObject::connect(deleteEffect, &QToolButton::clicked, deleteEffect, [=] {
        if (state->stack.size() < 2) return;
        state->stack.erase(state->stack.begin() + state->current);
        state->current = std::max(0, state->current - 1);
        refreshAll();
    });
    // Rejoué (action, filtre dynamique) : tout l'état d'après le champ
    QObject::connect(field, &QLineEdit::textChanged, field, [=](const QString& text) {
        State s;
        if (!decodeState(text, s)) return;
        *state = std::move(s);
        refreshAll();
    });

    dlg.setOwnPreview(left, [view, state](bool shown) {
        view->setEffectShown(shown);
        view->setParams(img::json::Value(encodeState(*state).toStdString()));
    });
    // Les dossiers et les réglages prennent toute la hauteur
    if (auto* form = qobject_cast<QGridLayout*>(dlg.layout()->itemAt(1)->layout())) {
        int row = 0, column = 0, rows = 0, columns = 0;
        form->getItemPosition(form->indexOf(body), &row, &column, &rows, &columns);
        form->setRowStretch(row, 1000);
    }
    refreshAll();
    // Toute la fenêtre d'Imagine, l'image entière dans la vue (PhotoCraft)
    fullwindow::cover(&dlg);
    view->setFocus();

    // Fermer la boîte n'attend pas la fin d'un long aperçu
    QObject::connect(&dlg, &QDialog::finished, view, &PluginPreview::stop);
    const bool accepted = dlg.run(name);
    int kept = 0;
    for (int c = 0; c < 6; ++c) kept |= headers[static_cast<size_t>(c)]->isChecked() << c;
    QSettings().setValue(foldersKey, kept);
    if (!accepted) return std::nullopt;
    const bool single = direct && state->stack.size() == 1 && state->stack.front().visible;
    if (!direct || (single && state->stack.front().filter == initialFilter)) QSettings().setValue(settingsKey, encodeState(*state));
    // Tous les effets masqués : OK n'a rien à appliquer
    if (std::none_of(state->stack.begin(), state->stack.end(), [](const g::Effect& e) { return e.visible; })) return std::nullopt;
    LastFilter done{single ? galleryFilterName(state->stack.front().filter) : name, galleryRender(state->stack, docBounds)};
    done.gallery = !direct;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    session->applyFilterNow(makeFilter(session, done.fn), done.name);
    QApplication::restoreOverrideCursor();
    return done;
}
