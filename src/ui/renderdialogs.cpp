#include "renderdialogs.h"

#include "adjustdialogs.h"
#include "canvaswidget.h"
#include "filterpane.h"
#include "imagepick.h"
#include "session.h"

#include "core/path.h"
#include "core/renderart.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QSettings>
#include <QSlider>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>

#include <functional>

namespace {

using img::art::Prim;

QVariant stored(const QString& key, const QVariant& fallback) { return QSettings().value(QStringLiteral("render/") + key, fallback); }
void store(const QString& key, const QVariant& v) { QSettings().setValue(QStringLiteral("render/") + key, v); }

img::art::Rgba toRgba(const QColor& c) { return {static_cast<float>(c.redF()), static_cast<float>(c.greenF()), static_cast<float>(c.blueF()), 1}; }

// La boîte commune : l'aperçu avec zoom des boîtes de filtre, qui montre l'image avec le rendu, et les onglets
class RenderDialog : public QDialog {
public:
    RenderDialog(QWidget* parent, Session* session, const QString& title, std::function<std::vector<Prim>()> build)
        : QDialog(parent)
        , session_(session)
        , build_(std::move(build))
    {
        setWindowTitle(title);
        auto* row = new QHBoxLayout(this);
        if (auto* canvas = qobject_cast<CanvasWidget*>(imagepick::view()); canvas && canvas->session() == session) {
            pane_ = new FilterPane(session, canvas, [session] { return session->documentBeforeArt(); });
            row->addWidget(pane_, 1);
            // Un clic sur l'image centre l'aperçu, comme dans les autres boîtes
            imagepick::attachDrag(this, {[] { return true; }, [this](QPointF p, Qt::KeyboardModifiers) { pane_->centerOn(p); }, [](QPointF) {}, {}, {},
                                         [cursor = AdjustDialog::locatorCursor()](QPointF) { return cursor; }});
        }
        auto* right = new QVBoxLayout;
        tabs_ = new QTabWidget;
        right->addWidget(tabs_);
        preview_ = new QCheckBox(AdjustDialog::tr("Aperçu"));
        preview_->setObjectName(QStringLiteral("preview"));
        preview_->setChecked(true);
        connect(preview_, &QCheckBox::toggled, this, [this] { refresh(); });
        if (pane_) { // case tenue : l'image sans le rendu, dans la boîte seulement
            connect(preview_, &QCheckBox::pressed, pane_, [this] { pane_->setComparing(preview_->isChecked()); });
            connect(preview_, &QCheckBox::released, pane_, [this] { pane_->setComparing(false); });
        }
        right->addWidget(preview_);
        auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        connect(box, &QDialogButtonBox::accepted, this, &QDialog::accept);
        connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
        right->addWidget(box);
        row->addLayout(right);
        timer_.setSingleShot(true);
        timer_.setInterval(60);
        connect(&timer_, &QTimer::timeout, this, &RenderDialog::refresh);
    }

    QFormLayout* page(const QString& name)
    {
        auto* w = new QWidget;
        auto* form = new QFormLayout(w);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        tabs_->addTab(w, name);
        return form;
    }
    // Champ et curseur côte à côte (rangés sous key)
    QDoubleSpinBox* slider(QFormLayout* f, const QString& label, const QString& key, double min, double max, double value)
    {
        auto* w = new QWidget;
        auto* l = new QHBoxLayout(w);
        l->setContentsMargins(0, 0, 0, 0);
        auto* s = new QSlider(Qt::Horizontal);
        s->setRange(static_cast<int>(min), static_cast<int>(max));
        auto* spin = new QDoubleSpinBox;
        spin->setObjectName(key);
        spin->setDecimals(0);
        spin->setRange(min, max);
        spin->setValue(stored(key, value).toDouble());
        s->setValue(static_cast<int>(spin->value()));
        connect(s, &QSlider::valueChanged, spin, [spin](int v) { spin->setValue(v); });
        connect(spin, &QDoubleSpinBox::valueChanged, s, [s](double v) { s->setValue(static_cast<int>(v)); });
        connect(spin, &QDoubleSpinBox::valueChanged, this, [this] { changed(); });
        l->addWidget(s, 1);
        l->addWidget(spin);
        f->addRow(label, w);
        saves_.push_back([spin, key] { store(key, spin->value()); });
        return spin;
    }
    QComboBox* choice(QFormLayout* f, const QString& label, const QString& key, const QStringList& items, int value)
    {
        auto* c = new QComboBox;
        c->setObjectName(key);
        c->addItems(items);
        c->setCurrentIndex(std::clamp(stored(key, value).toInt(), 0, static_cast<int>(items.size()) - 1));
        connect(c, &QComboBox::currentIndexChanged, this, [this] { changed(); });
        f->addRow(label, c);
        saves_.push_back([c, key] { store(key, c->currentIndex()); });
        return c;
    }
    QCheckBox* check(QFormLayout* f, const QString& label, const QString& key, bool value)
    {
        auto* c = new QCheckBox(label);
        c->setObjectName(key);
        c->setChecked(stored(key, value).toBool());
        connect(c, &QCheckBox::toggled, this, [this] { changed(); });
        f->addRow(c);
        saves_.push_back([c, key] { store(key, c->isChecked()); });
        return c;
    }
    ColorSwatch* swatch(QFormLayout* f, const QString& label, const QString& key, const QColor& value)
    {
        auto* s = new ColorSwatch(stored(key, value).value<QColor>(), [this] { changed(); });
        s->setObjectName(key);
        f->addRow(label, s);
        saves_.push_back([s, key] { store(key, s->color()); });
        return s;
    }

    void changed() { timer_.start(); }
    void refresh()
    {
        timer_.stop();
        session_->previewArt(preview_->isChecked() ? build_() : std::vector<Prim>{}, layerName_);
    }
    bool exec(const QString& layerName, const QString& label)
    {
        layerName_ = layerName;
        refresh();
        const bool ok = QDialog::exec() == QDialog::Accepted;
        session_->endArtPreview();
        if (!ok) return false;
        for (const auto& save : saves_) save();
        return session_->renderArt(build_(), false, layerName, label);
    }

private:
    Session* session_;
    std::function<std::vector<Prim>()> build_;
    FilterPane* pane_ = nullptr;
    QCheckBox* preview_ = nullptr;
    QString layerName_;
    QTabWidget* tabs_;
    QTimer timer_;
    std::vector<std::function<void()>> saves_;
};

// Le tracé que suit Flamme : le tracé choisi dans le panneau Tracés, sinon le tracé de travail, sinon le premier
// (règle de PhotoCraft) ; vide si le document n'en a pas
img::art::Polylines flamePaths(Session* s)
{
    const auto& paths = s->doc().paths;
    const img::Path* path = nullptr;
    if (s->activePath() >= 0 && s->activePath() < static_cast<int>(paths.size())) path = &paths[static_cast<size_t>(s->activePath())].path;
    for (const auto& p : paths)
        if (!path && p.work) path = &p.path;
    if (!path && !paths.empty()) path = &paths.front().path;
    img::art::Polylines out;
    if (!path) return out;
    for (const img::Subpath& sp : path->subpaths) {
        std::vector<img::art::Pt> line;
        for (const img::PathPoint& p : img::flatten(sp, 0.5)) line.emplace_back(static_cast<float>(p.x), static_cast<float>(p.y));
        if (sp.closed && !line.empty()) line.push_back(line.front());
        if (!line.empty()) out.push_back(std::move(line));
    }
    return out;
}

} // namespace

bool runFlame(QWidget* parent, Session* session)
{
    img::art::FlameSpec spec;
    const img::Rect canvas = session->doc().bounds();
    img::art::Polylines found = flamePaths(session);
    QComboBox *type, *quality, *style, *shape;
    QDoubleSpinBox *length, *width, *angle, *interval, *turbulent, *jag, *opacity, *lines, *bottom, *arrangement;
    QCheckBox *randomLength, *adjust, *custom, *randomShapes;
    ColorSwatch* color;
    const auto build = [&] {
        spec.type = static_cast<img::art::FlameType>(type->currentIndex());
        spec.length = static_cast<float>(length->value());
        spec.randomizeLength = randomLength->isChecked();
        spec.width = static_cast<float>(width->value());
        spec.angle = static_cast<float>(angle->value());
        spec.interval = static_cast<float>(interval->value());
        spec.adjustIntervalForLoops = adjust->isChecked();
        spec.quality = static_cast<uint32_t>(quality->currentIndex());
        spec.customColor = custom->isChecked();
        spec.color = toRgba(color->color());
        spec.turbulent = static_cast<float>(turbulent->value());
        spec.jag = static_cast<float>(jag->value());
        spec.opacity = static_cast<float>(opacity->value());
        spec.flameLines = static_cast<float>(lines->value());
        spec.bottomAlignment = static_cast<float>(bottom->value());
        spec.style = static_cast<img::art::FlameStyle>(style->currentIndex());
        spec.shape = static_cast<img::art::FlameShape>(shape->currentIndex());
        spec.randomizeShapes = randomShapes->isChecked();
        spec.seed = static_cast<uint32_t>(arrangement->value());
        img::art::Polylines paths = found;
        if (paths.empty()) {
            if (spec.type == img::art::FlameType::CandleLight)
                paths = {{{static_cast<float>(canvas.x) + static_cast<float>(canvas.w) * 0.5f, static_cast<float>(canvas.y) + static_cast<float>(canvas.h) * 0.75f}}};
            else
                paths = {img::art::defaultFlamePath(canvas)};
        }
        return img::art::flame(spec, paths);
    };
    RenderDialog dlg(parent, session, QObject::tr("Flamme"), [&] { return build(); });
    QFormLayout* basic = dlg.page(QObject::tr("De base"));
    type = dlg.choice(basic, QObject::tr("Type de flamme :"), QStringLiteral("flameType"),
                      {QObject::tr("1. Une flamme le long du tracé"), QObject::tr("2. Plusieurs flammes le long du tracé"),
                       QObject::tr("3. Plusieurs flammes dans la direction du tracé"), QObject::tr("4. Plusieurs flammes avec différentes longueurs"),
                       QObject::tr("5. Flamme de bougie"), QObject::tr("6. Plusieurs flammes dans une direction")},
                      0);
    length = dlg.slider(basic, QObject::tr("Longueur :"), QStringLiteral("flameLength"), 1, 1000, 150);
    randomLength = dlg.check(basic, QObject::tr("Rendre la longueur aléatoire"), QStringLiteral("flameRandomLength"), false);
    width = dlg.slider(basic, QObject::tr("Largeur :"), QStringLiteral("flameWidth"), 1, 1000, 40);
    angle = dlg.slider(basic, QObject::tr("Angle :"), QStringLiteral("flameAngle"), -180, 180, 0);
    interval = dlg.slider(basic, QObject::tr("Intervalle :"), QStringLiteral("flameInterval"), 1, 1000, 60);
    adjust = dlg.check(basic, QObject::tr("Ajuster l'intervalle pour les boucles"), QStringLiteral("flameAdjust"), true);
    quality = dlg.choice(basic, QObject::tr("Qualité :"), QStringLiteral("flameQuality"),
                         {QObject::tr("Brouillon (rapide)"), QObject::tr("Faible"), QObject::tr("Moyenne"), QObject::tr("Elevée"), QObject::tr("Très élevée")}, 2);
    custom = dlg.check(basic, QObject::tr("Utiliser une couleur personnalisée pour les flammes"), QStringLiteral("flameCustomColor"), false);
    color = dlg.swatch(basic, QObject::tr("Couleur :"), QStringLiteral("flameColor"), QColor(255, 128, 0));
    QFormLayout* adv = dlg.page(QObject::tr("Avancé"));
    turbulent = dlg.slider(adv, QObject::tr("Turbulence :"), QStringLiteral("flameTurbulent"), 0, 100, 25);
    jag = dlg.slider(adv, QObject::tr("Irrégularité :"), QStringLiteral("flameJag"), 0, 100, 25);
    opacity = dlg.slider(adv, QObject::tr("Opacité :"), QStringLiteral("flameOpacity"), 0, 100, 75);
    lines = dlg.slider(adv, QObject::tr("Lignes de flamme (complexité) :"), QStringLiteral("flameLines"), 1, 100, 20);
    bottom = dlg.slider(adv, QObject::tr("Alignement inférieur des flammes :"), QStringLiteral("flameBottom"), 0, 100, 20);
    style = dlg.choice(adv, QObject::tr("Style de flamme :"), QStringLiteral("flameStyle"), {QObject::tr("1. Normal"), QObject::tr("2. Violent"), QObject::tr("3. Plat")}, 0);
    shape = dlg.choice(adv, QObject::tr("Forme de flamme :"), QStringLiteral("flameShape"),
                       {QObject::tr("1. Parallèle"), QObject::tr("2. Vers le centre"), QObject::tr("3. Etaler"), QObject::tr("4. Ovale"), QObject::tr("5. Pointu")}, 0);
    randomShapes = dlg.check(adv, QObject::tr("Rendre les formes de flamme aléatoires"), QStringLiteral("flameRandomShapes"), false);
    arrangement = dlg.slider(adv, QObject::tr("Disposition :"), QStringLiteral("flameArrangement"), 0, 100, 0);
    // L'angle ne sert qu'au type 6, l'intervalle aux types à plusieurs flammes (comme Photoshop, grisés sinon)
    const auto enable = [&] {
        const int t = type->currentIndex();
        angle->parentWidget()->setEnabled(t == 5);
        interval->parentWidget()->setEnabled(t != 0 && t != 4);
        adjust->setEnabled(t != 0 && t != 4);
        color->setEnabled(custom->isChecked());
    };
    QObject::connect(type, &QComboBox::currentIndexChanged, &dlg, enable);
    QObject::connect(custom, &QCheckBox::toggled, &dlg, enable);
    enable();
    return dlg.exec(QObject::tr("Flamme"), QObject::tr("Flamme"));
}

bool runPictureFrame(QWidget* parent, Session* session)
{
    img::art::FrameSpec spec;
    const img::Rect canvas = session->doc().bounds();
    QComboBox* frame;
    QDoubleSpinBox *margin, *size, *arrangement, *lines, *thickness, *fade, *seed;
    ColorSwatch *vine, *flower, *leaf;
    RenderDialog dlg(parent, session, QObject::tr("Cadre"), [&] {
        spec.frame = static_cast<uint32_t>(frame->currentIndex() + 1);
        spec.margin = static_cast<float>(margin->value());
        spec.size = static_cast<float>(size->value());
        spec.arrangement = static_cast<float>(arrangement->value());
        spec.lines = static_cast<uint32_t>(lines->value());
        spec.thickness = static_cast<float>(thickness->value());
        spec.fade = static_cast<float>(fade->value());
        spec.vineColor = toRgba(vine->color());
        spec.flowerColor = toRgba(flower->color());
        spec.leafColor = toRgba(leaf->color());
        spec.seed = static_cast<uint32_t>(seed->value());
        return img::art::pictureFrame(spec, canvas);
    });
    QFormLayout* basic = dlg.page(QObject::tr("De base"));
    QStringList names;
    const char* styles[img::art::kFrameStyles] = {"Vigne fleurie", "Vigne et feuilles", "Lierre",  "Roses",         "Marguerites", "Baies",   "Bambou", "Vagues",
                                                  "Zigzag",        "Points",            "Corde",   "Festons",       "Double filet", "Flocons", "Etoiles", "Cœurs"};
    for (int i = 0; i < img::art::kFrameStyles; ++i) names << QStringLiteral("%1. %2").arg(i + 1).arg(QObject::tr(styles[i]));
    frame = dlg.choice(basic, QObject::tr("Cadre :"), QStringLiteral("frameStyle"), names, 0);
    vine = dlg.swatch(basic, QObject::tr("Couleur de la vigne :"), QStringLiteral("frameVine"), QColor(64, 102, 38));
    margin = dlg.slider(basic, QObject::tr("Marge :"), QStringLiteral("frameMargin"), 0, 30, 4);
    size = dlg.slider(basic, QObject::tr("Taille :"), QStringLiteral("frameSize"), 1, 100, 50);
    arrangement = dlg.slider(basic, QObject::tr("Disposition :"), QStringLiteral("frameArrangement"), 1, 100, 50);
    QFormLayout* adv = dlg.page(QObject::tr("Avancé"));
    lines = dlg.slider(adv, QObject::tr("Nombre de lignes :"), QStringLiteral("frameLines"), 1, 5, 1);
    thickness = dlg.slider(adv, QObject::tr("Epaisseur :"), QStringLiteral("frameThickness"), 1, 100, 30);
    fade = dlg.slider(adv, QObject::tr("Estomper :"), QStringLiteral("frameFade"), 0, 100, 0);
    flower = dlg.swatch(adv, QObject::tr("Couleur des fleurs :"), QStringLiteral("frameFlower"), QColor(230, 77, 115));
    leaf = dlg.swatch(adv, QObject::tr("Couleur des feuilles :"), QStringLiteral("frameLeaf"), QColor(77, 153, 51));
    seed = dlg.slider(adv, QObject::tr("Variation :"), QStringLiteral("frameSeed"), 0, 100, 0);
    return dlg.exec(QObject::tr("Cadre"), QObject::tr("Cadre photo"));
}

bool runTree(QWidget* parent, Session* session)
{
    img::art::TreeSpec spec;
    const img::Rect canvas = session->doc().bounds();
    QComboBox* type;
    QDoubleSpinBox *light, *amount, *leafSize, *height, *thickness, *seed;
    QCheckBox *defaultLeaves, *customBranch, *flat;
    ColorSwatch *leafColor, *branchColor;
    RenderDialog dlg(parent, session, QObject::tr("Arbre"), [&] {
        spec.type = static_cast<uint32_t>(type->currentIndex() + 1);
        spec.lightDirection = static_cast<uint32_t>(light->value());
        spec.leavesAmount = static_cast<float>(amount->value());
        spec.leavesSize = static_cast<float>(leafSize->value());
        spec.branchesHeight = static_cast<float>(height->value());
        spec.branchesThickness = static_cast<float>(thickness->value());
        spec.defaultLeaves = !defaultLeaves->isChecked();
        spec.leavesColor = toRgba(leafColor->color());
        spec.customBranchColor = customBranch->isChecked();
        spec.branchesColor = toRgba(branchColor->color());
        spec.flatShading = flat->isChecked();
        spec.seed = static_cast<uint32_t>(seed->value());
        return img::art::tree(spec, canvas);
    });
    QFormLayout* basic = dlg.page(QObject::tr("De base"));
    const char* trees[img::art::kTreeTypes] = {"Chêne",         "Erable",         "Pin",          "Palmier",       "Bouleau",     "Saule pleureur",
                                               "Cerisier en fleurs", "Bambou",    "Cyprès",       "Baobab",        "Ginkgo",      "Epicéa",
                                               "Arbre d'hiver dénudé", "Pommier", "Acacia",       "Peuplier",      "Orme",        "Magnolia",
                                               "Bananier",      "Bonsaï",         "Jacaranda",    "Erable d'automne", "Automne doré", "Olivier",
                                               "Sapin",         "Cèdre",          "Citronnier",   "Glycine",       "Jeune arbre", "Arbre mort",
                                               "Cocotier",      "Arbuste",        "Prunier en fleurs", "Pin nuage"};
    QStringList names;
    for (int i = 0; i < img::art::kTreeTypes; ++i) names << QStringLiteral("%1 : %2").arg(i + 1).arg(QObject::tr(trees[i]));
    type = dlg.choice(basic, QObject::tr("Type d'arbre de base :"), QStringLiteral("treeType"), names, 0);
    light = dlg.slider(basic, QObject::tr("Direction de la lumière :"), QStringLiteral("treeLight"), 1, 5, 3);
    amount = dlg.slider(basic, QObject::tr("Quantité de feuilles :"), QStringLiteral("treeLeaves"), 0, 100, 50);
    leafSize = dlg.slider(basic, QObject::tr("Taille des feuilles :"), QStringLiteral("treeLeafSize"), 0, 200, 100);
    height = dlg.slider(basic, QObject::tr("Hauteur des branches :"), QStringLiteral("treeHeight"), 50, 300, 100);
    thickness = dlg.slider(basic, QObject::tr("Epaisseur des branches :"), QStringLiteral("treeThickness"), 50, 200, 100);
    QFormLayout* adv = dlg.page(QObject::tr("Avancé"));
    defaultLeaves = dlg.check(adv, QObject::tr("Utiliser une couleur personnalisée pour les feuilles"), QStringLiteral("treeCustomLeaves"), false);
    leafColor = dlg.swatch(adv, QObject::tr("Couleur des feuilles :"), QStringLiteral("treeLeafColor"), QColor(61, 133, 41));
    customBranch = dlg.check(adv, QObject::tr("Utiliser une couleur personnalisée pour les branches"), QStringLiteral("treeCustomBranches"), false);
    branchColor = dlg.swatch(adv, QObject::tr("Couleur des branches :"), QStringLiteral("treeBranchColor"), QColor(92, 64, 41));
    flat = dlg.check(adv, QObject::tr("Ombrage plat"), QStringLiteral("treeFlat"), false);
    seed = dlg.slider(adv, QObject::tr("Disposition :"), QStringLiteral("treeSeed"), 0, 100, 0);
    const auto enable = [&] {
        leafColor->setEnabled(defaultLeaves->isChecked());
        branchColor->setEnabled(customBranch->isChecked());
    };
    QObject::connect(defaultLeaves, &QCheckBox::toggled, &dlg, enable);
    QObject::connect(customBranch, &QCheckBox::toggled, &dlg, enable);
    enable();
    return dlg.exec(QObject::tr("Arbre"), QObject::tr("Arbre"));
}
