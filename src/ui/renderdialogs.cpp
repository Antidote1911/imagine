#include "renderdialogs.h"

#include "adjustdialogs.h"
#include "canvaswidget.h"
#include "filterpane.h"
#include "filterdialogs.h"
#include "imagepick.h"
#include "recordedstate.h"
#include "session.h"

#include "core/path.h"
#include "core/renderart.h"
#include "core/smartobject.h"

#include <QMessageBox>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QSlider>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>

#include <functional>
#include <optional>

namespace {

using img::art::Prim;

QVariant stored(const QString& key, const QVariant& fallback) { return QSettings().value(QStringLiteral("render/") + key, fallback); }
void store(const QString& key, const QVariant& v) { QSettings().setValue(QStringLiteral("render/") + key, v); }

img::art::Rgba toRgba(const QColor& c) { return {static_cast<float>(c.redF()), static_cast<float>(c.greenF()), static_cast<float>(c.blueF()), 1}; }

// Sur un objet dynamique, le rendu se redessine dans la zone de travail ou dans le cadre retenu par Arbre.
Session::Filter artFilter(std::function<std::vector<Prim>(img::Rect)> draw, std::optional<img::Rect> frame)
{
    return [draw = std::move(draw), frame](img::Plane& plane, const img::FilterArea& area, const img::Mask& sel) {
        const auto prims = draw(frame.value_or(area.canvas));
        FilterFn fn([&](img::FloatImage& px, int w, int h, int x0, int y0) { img::art::compositeStraight(px, w, h, x0, y0, prims, area.canvas); });
        return makeFilter(false, std::move(fn))(plane, area, sel);
    };
}

// La boîte commune : l'aperçu avec zoom des boîtes de filtre, qui montre l'image avec le rendu, et les onglets
class RenderDialog : public QDialog, public RecordedState {
public:
    // make : le rendu avec les réglages du moment, pour une zone de travail (sans lien avec la boîte)
    using Draw = std::function<std::vector<Prim>(img::Rect canvas)>;
    RenderDialog(QWidget* parent, Session* session, const QString& title, std::function<Draw()> make)
        : QDialog(parent)
        , session_(session)
        , make_(std::move(make))
        , smart_(session->smartFilterPending() || session->capturingFilter())
    {
        setWindowTitle(title);
        auto* row = new QHBoxLayout(this);
        if (auto* canvas = qobject_cast<CanvasWidget*>(imagepick::view()); canvas && canvas->session() == session) {
            pane_ = new FilterPane(session, canvas, [session, smart = smart_] { return smart ? session->documentBeforePreview() : session->documentBeforeArt(); });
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
        // Alt + Réinitialiser rend les valeurs d'usine (PhotoCraft reset_values)
        bindResetButton(this, box->button(QDialogButtonBox::Cancel), [this] {
            for (const auto& reset : resets_) reset();
        });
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
        resets_.push_back([spin, value] { spin->setValue(value); });
        saves_.push_back([spin, key] { store(key, spin->value()); });
        fields_.push_back({key, [spin] { return QJsonValue(spin->value()); }, [spin](const QJsonValue& v) { spin->setValue(v.toDouble(spin->value())); }});
        return spin;
    }
    // codes : la valeur de chaque ligne, gardée dans les réglages, les actions et les filtres dynamiques ; sans eux, son rang
    QComboBox* choice(QFormLayout* f, const QString& label, const QString& key, const QStringList& items, int value, const std::vector<int>& codes = {})
    {
        auto* c = new QComboBox;
        c->setObjectName(key);
        for (int i = 0; i < items.size(); ++i) c->addItem(items[i], codes.empty() ? i : codes[static_cast<size_t>(i)]);
        const auto show = [c](int code) { c->setCurrentIndex(c->findData(std::clamp(code, 0, c->count() - 1))); };
        show(stored(key, value).toInt());
        connect(c, &QComboBox::currentIndexChanged, this, [this] { changed(); });
        f->addRow(label, c);
        resets_.push_back([show, value] { show(value); });
        saves_.push_back([c, key] { store(key, c->currentData()); });
        fields_.push_back({key, [c] { return QJsonValue(c->currentData().toInt()); }, [c, show](const QJsonValue& v) { show(v.toInt(c->currentData().toInt())); }});
        return c;
    }
    QCheckBox* check(QFormLayout* f, const QString& label, const QString& key, bool value)
    {
        auto* c = new QCheckBox(label);
        c->setObjectName(key);
        c->setChecked(stored(key, value).toBool());
        connect(c, &QCheckBox::toggled, this, [this] { changed(); });
        f->addRow(c);
        resets_.push_back([c, value] { c->setChecked(value); });
        saves_.push_back([c, key] { store(key, c->isChecked()); });
        fields_.push_back({key, [c] { return QJsonValue(c->isChecked()); }, [c](const QJsonValue& v) { c->setChecked(v.toBool(c->isChecked())); }});
        return c;
    }
    ColorSwatch* swatch(QFormLayout* f, const QString& label, const QString& key, const QColor& value)
    {
        auto* s = new ColorSwatch(stored(key, value).value<QColor>(), [this] { changed(); });
        s->setObjectName(key);
        s->setLive();
        f->addRow(label, s);
        resets_.push_back([s, value] { s->setColor(value); });
        saves_.push_back([s, key] { store(key, s->color()); });
        fields_.push_back({key, [s] { return QJsonValue(s->color().name(QColor::HexArgb)); }, [s](const QJsonValue& v) {
                               if (const QColor c(v.toString()); c.isValid()) s->setColor(c);
                           }});
        return s;
    }

    void changed() { timer_.start(); }
    void refresh()
    {
        timer_.stop();
        if (!smart_) session_->previewArt(preview_->isChecked() ? drawn() : std::vector<Prim>{}, layerName_);
        else if (preview_->isChecked()) session_->previewFilter(filter());
        else session_->hidePreview();
    }

    // Tous les champs par leur nom, avec le tracé que suit Flamme et la place du rendu quand l'objet s'est déplacé
    std::string recordedState() const override
    {
        QJsonObject state{{"render", layerName_.isEmpty() ? windowTitle() : layerName_}};
        for (const Field& f : fields_) state[f.key] = f.get();
        if (smart_) {
            if (treeArea_) state["treeArea"] = QJsonArray{treeArea_->x, treeArea_->y, treeArea_->w, treeArea_->h};
            if (move_ != std::array<int, 2>{}) state["moved"] = QJsonArray{move_[0], move_[1]};
            QJsonArray lines;
            for (const auto& line : paths_) {
                QJsonArray points;
                for (const auto& [x, y] : line) points << double(x) << double(y);
                lines << points;
            }
            state["path"] = lines;
        }
        return QJsonDocument(state).toJson(QJsonDocument::Compact).toStdString();
    }
    bool restoreState(const std::vector<std::string>& values) override
    {
        if (values.empty() || !values.front().starts_with("l:{")) return false;
        const auto state = QJsonDocument::fromJson(QByteArray::fromStdString(values.front().substr(2))).object();
        if (!state.contains("render")) return false;
        for (const Field& f : fields_)
            if (state.contains(f.key)) f.set(state[f.key]);
        if (smart_ && !newTree_ && state.contains("path")) { // sinon une action enregistrée sur un calque ordinaire : le tracé du document
            const auto place = [](const QJsonValue& v) { return static_cast<int>(std::clamp(v.toDouble(), -double(1 << 28), double(1 << 28))); };
            if (const auto a = state["treeArea"].toArray(); a.size() == 4) {
                const img::Rect frame{place(a.at(0)), place(a.at(1)), place(a.at(2)), place(a.at(3))};
                if (!frame.empty()) treeArea_ = frame; // un ancien filtre sans cadre occupe toujours la zone de travail
            }
            const auto moved = state["moved"].toArray();
            move_ = {place(moved.at(0)), place(moved.at(1))};
            // Reconstruit, le filtre se calcule à sa place d'origine ; modifié, il reste où l'objet l'a emmené
            if (!session_->capturingFilter()) {
                const auto [dx, dy] = img::filterMove(values);
                move_ = {move_[0] + dx, move_[1] + dy};
            }
            paths_.clear();
            for (const auto& line : state["path"].toArray()) {
                const auto points = line.toArray();
                std::vector<img::art::Pt> pts;
                for (qsizetype i = 0; i + 1 < points.size(); i += 2) {
                    const double x = points[i].toDouble(), y = points[i + 1].toDouble();
                    if (std::abs(x) > (1 << 28) || std::abs(y) > (1 << 28)) return false;
                    pts.emplace_back(static_cast<float>(x), static_cast<float>(y));
                }
                if (!pts.empty()) paths_.push_back(std::move(pts));
            }
        }
        changed();
        return true;
    }
    // Le tracé que suit Flamme, gardé avec le filtre dynamique
    void setPaths(img::art::Polylines paths) { paths_ = std::move(paths); }
    const img::art::Polylines& paths() const { return paths_; }
    // Un nouvel arbre, même issu d'une action, se place dans la sélection du moment (PhotoCraft #32287).
    // Un filtre dynamique relu ou modifié garde son cadre, indépendamment de la sélection et du masque filtrant.
    void drawInSelection()
    {
        newTree_ = !session_->capturingFilter() && !session_->editedFilterValues();
        const img::Document& doc = session_->doc();
        if (newTree_ && doc.hasSelection()) treeArea_ = doc.selection().bounds().intersected(doc.bounds());
    }

    bool exec(const QString& layerName, const QString& label)
    {
        layerName_ = layerName;
        refresh();
        const bool ok = QDialog::exec() == QDialog::Accepted;
        timer_.stop();
        if (session_->capturingFilter()) {
            session_->previewFilter(filter());
            return false;
        }
        if (!smart_) session_->endArtPreview();
        else if (!ok) session_->endPreview(false, label);
        if (!ok) return false;
        for (const auto& save : saves_) save();
        return smart_ ? session_->applyFilterNow(filter(), label) : session_->renderArt(drawn(), false, layerName, label);
    }

private:
    std::vector<Prim> drawn() const
    {
        return make_()(treeArea_.value_or(session_->doc().bounds()));
    }
    Session::Filter filter() const
    {
        const auto [dx, dy] = move_;
        auto fn = artFilter(make_(), treeArea_);
        if (!dx && !dy) return fn;
        return [fn = std::move(fn), dx, dy](img::Plane& p, const img::FilterArea& area, const img::Mask& sel) {
            p.x -= dx, p.y -= dy;
            const img::Rect made = fn(p, img::FilterArea(area.translated(-dx, -dy), area.content.translated(-dx, -dy), area.canvas), sel);
            p.x += dx, p.y += dy;
            return made.translated(dx, dy);
        };
    }

    struct Field {
        QString key;
        std::function<QJsonValue()> get;
        std::function<void(const QJsonValue&)> set;
    };
    Session* session_;
    std::function<Draw()> make_;
    std::optional<img::Rect> treeArea_;
    bool newTree_ = false;
    const bool smart_; // un objet dynamique : le rendu devient un filtre dynamique
    std::vector<Field> fields_;
    std::array<int, 2> move_{};
    img::art::Polylines paths_;
    FilterPane* pane_ = nullptr;
    QCheckBox* preview_ = nullptr;
    QString layerName_;
    QTabWidget* tabs_;
    QTimer timer_;
    std::vector<std::function<void()>> saves_, resets_;
};

// Le tracé que suit Flamme : le tracé choisi dans le panneau Tracés, sinon le tracé de travail, sinon le premier
// (règle de PhotoCraft) ; vide si le document n'en a pas
img::art::Polylines flamePaths(Session* s)
{
    const auto& paths = s->doc().paths;
    const img::Path* path = nullptr;
    const auto usable = [](const auto& p) { return !p.work || !p.path.subpaths.empty(); }; // un tracé de travail vide ne compte pas (PhotoCraft #33463)
    if (s->activePath() >= 0 && s->activePath() < static_cast<int>(paths.size()))
        if (const auto& p = paths[static_cast<size_t>(s->activePath())]; usable(p)) path = &p.path;
    for (const auto& p : paths)
        if (!path && p.work && usable(p)) path = &p.path;
    for (const auto& p : paths)
        if (!path && usable(p)) path = &p.path;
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
    QComboBox *type, *quality, *style, *shape;
    QDoubleSpinBox *length, *width, *angle, *interval, *turbulent, *jag, *opacity, *lines, *bottom, *arrangement;
    QCheckBox *randomLength, *adjust, *custom, *randomShapes;
    ColorSwatch* color;
    RenderDialog* box = nullptr;
    const auto make = [&]() -> RenderDialog::Draw {
        spec.type = static_cast<img::art::FlameType>(type->currentData().toInt());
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
        return [spec, found = box->paths()](img::Rect canvas) {
            img::art::Polylines paths = found;
            if (paths.empty()) {
                if (spec.type == img::art::FlameType::CandleLight)
                    paths = {{{static_cast<float>(canvas.x) + static_cast<float>(canvas.w) * 0.5f, static_cast<float>(canvas.y) + static_cast<float>(canvas.h) * 0.75f}}};
                else
                    paths = {img::art::defaultFlamePath(canvas)};
            }
            return img::art::flame(spec, paths);
        };
    };
    RenderDialog dlg(parent, session, QObject::tr("Flamme"), make);
    box = &dlg;
    dlg.setPaths(flamePaths(session));
    QFormLayout* basic = dlg.page(QObject::tr("De base"));
    // L'ordre de Photoshop, où « dans une direction » est le troisième (PhotoCraft #30287) ; les valeurs gardées n'ont pas changé
    using enum img::art::FlameType;
    type = dlg.choice(basic, QObject::tr("Type de flamme :"), QStringLiteral("flameType"),
                      {QObject::tr("1. Une flamme le long du tracé"), QObject::tr("2. Plusieurs flammes le long du tracé"),
                       QObject::tr("3. Plusieurs flammes dans une direction"), QObject::tr("4. Plusieurs flammes dans la direction du tracé"),
                       QObject::tr("5. Plusieurs flammes avec différentes longueurs"), QObject::tr("6. Flamme de bougie")},
                      0, {int(OneAlongPath), int(MultipleAlongPath), int(MultipleOneDirection), int(MultiplePathDirections), int(MultipleVariousLength), int(CandleLight)});
    length = dlg.slider(basic, QObject::tr("Longueur :"), QStringLiteral("flameLength"), 1, 1000, 150);
    randomLength = dlg.check(basic, QObject::tr("Rendre la longueur aléatoire"), QStringLiteral("flameRandomLength"), false);
    width = dlg.slider(basic, QObject::tr("Largeur :"), QStringLiteral("flameWidth"), 1, 1000, 40);
    angle = dlg.slider(basic, QObject::tr("Angle :"), QStringLiteral("flameAngle"), -180, 180, 0);
    interval = dlg.slider(basic, QObject::tr("Intervalle :"), QStringLiteral("flameInterval"), 1, 1000, 60);
    adjust = dlg.check(basic, QObject::tr("Ajuster l'intervalle pour les boucles"), QStringLiteral("flameAdjust"), true);
    quality = dlg.choice(basic, QObject::tr("Qualité :"), QStringLiteral("flameQuality"),
                         {QObject::tr("Brouillon (rapide)"), QObject::tr("Faible"), QObject::tr("Moyenne"), QObject::tr("Elevée"), QObject::tr("Très élevée")}, 2);
    custom = dlg.check(basic, QObject::tr("Utiliser une couleur personnalisée pour les flammes"), QStringLiteral("flameCustomColor"), false);
    color = dlg.swatch(basic, QObject::tr("Couleur :"), QStringLiteral("flameColor"), QColor(255, 110, 28));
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
    // L'angle ne sert qu'aux flammes dans une direction, l'intervalle aux types à plusieurs flammes (comme Photoshop, grisés sinon)
    const auto enable = [&] {
        const auto t = static_cast<img::art::FlameType>(type->currentData().toInt());
        const bool several = t != OneAlongPath && t != CandleLight;
        angle->parentWidget()->setEnabled(t == MultipleOneDirection);
        interval->parentWidget()->setEnabled(several);
        adjust->setEnabled(several);
        color->setEnabled(custom->isChecked());
    };
    QObject::connect(type, &QComboBox::currentIndexChanged, &dlg, enable);
    QObject::connect(custom, &QCheckBox::toggled, &dlg, enable);
    enable();
    return dlg.exec(QObject::tr("Flamme"), QObject::tr("Flamme"));
}

bool runPictureFrame(QWidget* parent, Session* session)
{
    // Le cadre demande au moins 32 px de côté, dans la sélection s'il y en a une (PhotoCraft #31608)
    const img::Document& doc = session->doc();
    const img::Rect area = doc.hasSelection() ? doc.selection().bounds().intersected(doc.bounds()) : doc.bounds();
    if (std::min(area.w, area.h) < 32) {
        QMessageBox::warning(parent, QObject::tr("Cadre"), QObject::tr("Cadre demande une image ou une sélection d'au moins 32 × 32 pixels."));
        return false;
    }
    img::art::FrameSpec spec;
    QComboBox* frame;
    QDoubleSpinBox *margin, *size, *arrangement, *lines, *thickness, *fade, *seed;
    ColorSwatch *vine, *flower, *leaf;
    RenderDialog dlg(parent, session, QObject::tr("Cadre"), [&]() -> RenderDialog::Draw {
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
        return [spec](img::Rect canvas) { return img::art::pictureFrame(spec, canvas); };
    });
    QFormLayout* basic = dlg.page(QObject::tr("De base"));
    QStringList names;
    const char* styles[img::art::kFrameStyles] = {"Vigne fleurie", "Vigne et feuilles", "Lierre",  "Roses",         "Marguerites", "Baies",   "Bambou", "Vagues",
                                                  "Zigzag",        "Points",            "Corde",   "Festons",       "Double filet", "Flocons", "Etoiles", "Cœurs"};
    for (int i = 0; i < img::art::kFrameStyles; ++i) names << QStringLiteral("%1. %2").arg(i + 1).arg(QObject::tr(styles[i]));
    frame = dlg.choice(basic, QObject::tr("Cadre :"), QStringLiteral("frameStyle"), names, 0);
    vine = dlg.swatch(basic, QObject::tr("Couleur de la vigne :"), QStringLiteral("frameVine"), QColor(64, 84, 35));
    margin = dlg.slider(basic, QObject::tr("Marge :"), QStringLiteral("frameMargin"), 0, 30, 4);
    size = dlg.slider(basic, QObject::tr("Taille :"), QStringLiteral("frameSize"), 1, 100, 50);
    arrangement = dlg.slider(basic, QObject::tr("Disposition :"), QStringLiteral("frameArrangement"), 1, 100, 50);
    QFormLayout* adv = dlg.page(QObject::tr("Avancé"));
    lines = dlg.slider(adv, QObject::tr("Nombre de lignes :"), QStringLiteral("frameLines"), 1, 5, 1);
    thickness = dlg.slider(adv, QObject::tr("Epaisseur :"), QStringLiteral("frameThickness"), 1, 100, 30);
    fade = dlg.slider(adv, QObject::tr("Estomper :"), QStringLiteral("frameFade"), 0, 100, 0);
    flower = dlg.swatch(adv, QObject::tr("Couleur des fleurs :"), QStringLiteral("frameFlower"), QColor(0, 88, 220));
    leaf = dlg.swatch(adv, QObject::tr("Couleur des feuilles :"), QStringLiteral("frameLeaf"), QColor(128, 215, 72));
    seed = dlg.slider(adv, QObject::tr("Variation :"), QStringLiteral("frameSeed"), 0, 100, 0);
    return dlg.exec(QObject::tr("Cadre"), QObject::tr("Cadre photo"));
}

bool runTree(QWidget* parent, Session* session)
{
    img::art::TreeSpec spec;
    QComboBox* type;
    QDoubleSpinBox *light, *amount, *leafSize, *height, *thickness, *seed;
    QCheckBox *defaultLeaves, *customBranch, *flat;
    ColorSwatch *leafColor, *branchColor;
    RenderDialog dlg(parent, session, QObject::tr("Arbre"), [&]() -> RenderDialog::Draw {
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
        return [spec](img::Rect area) { return img::art::tree(spec, area); };
    });
    dlg.drawInSelection();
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
