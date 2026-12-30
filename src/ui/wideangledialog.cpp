#include "wideangledialog.h"
#include "screenzoom.h"
#include "lensprofile.h"

#include "icons.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QShortcut>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>

#include "core/smartobject.h"
#include "core/exif.h"
#include "undokeys.h"

#include <algorithm>
#include <cmath>

namespace {
WideAngleDialog* gCurrent = nullptr;

QString orientationName(img::WideOrientation o)
{
    switch (o) {
    case img::WideOrientation::Horizontal: return QObject::tr("Horizontale");
    case img::WideOrientation::Vertical: return QObject::tr("Verticale");
    default: return QObject::tr("Libre");
    }
}

// Couleurs des contraintes de Photoshop : libre en cyan, horizontale en jaune, verticale en magenta
QColor orientationColor(img::WideOrientation o)
{
    switch (o) {
    case img::WideOrientation::Horizontal: return QColor(255, 220, 0);
    case img::WideOrientation::Vertical: return QColor(255, 0, 255);
    default: return QColor(0, 220, 255);
    }
}
} // namespace

// L'image (corrigée ou non), les contraintes, et les gestes des outils
class WideAngleView : public QWidget {
public:
    explicit WideAngleView(WideAngleDialog* dlg) : dlg_(dlg)
    {
        setObjectName(QStringLiteral("wideAngleView"));
        setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);
        setMinimumSize(480, 360);
        setAttribute(Qt::WA_OpaquePaintEvent);
        setCursor(Qt::CrossCursor);
    }
    QPointF toView(QPointF doc) const { return origin_ + doc * scale_; }
    QPointF toDoc(QPointF v) const { return (v - origin_) / scale_; }
    void fit()
    {
        const QSize doc = dlg_->docSize();
        if (doc.isEmpty() || width() < 10) return;
        scale_ = std::min({(width() - 20.0) / doc.width(), (height() - 20.0) / doc.height(), 1.0});
        origin_ = QPointF((width() - doc.width() * scale_) / 2, (height() - doc.height() * scale_) / 2);
        update();
    }
    void zoomAt(QPointF at, double factor)
    {
        const QPointF doc = toDoc(at);
        scale_ = std::clamp(scale_ * factor, 0.02, 32.0);
        origin_ = at - doc * scale_;
        moved_ = true;
        dlg_->updateTitle(); // le zoom est dans le titre
        update();
    }
    double scale() const { return scale_; }
    // Pour les tests : un tracé de l'outil Contrainte, en pixels du document
    void dragDoc(QPointF from, QPointF to, bool shift)
    {
        drag_ = std::pair{from, from};
        dlg_->dragging(true);
        drag_->second = to;
        finish(shift);
    }

protected:
    void resizeEvent(QResizeEvent*) override
    {
        if (!moved_) fit();
    }
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.fillRect(rect(), palette().color(QPalette::Window).darker(115));
        const QSize doc = dlg_->docSize();
        const QRectF target(origin_, QSizeF(doc) * scale_);
        p.save();
        p.setClipRect(target);
        const int c = 8;
        for (int y = static_cast<int>(target.top()); y < target.bottom(); y += c)
            for (int x = static_cast<int>(target.left()); x < target.right(); x += c)
                p.fillRect(x, y, c, c, ((x / c + y / c) & 1) ? QColor(204, 204, 204) : Qt::white);
        p.restore();
        p.setRenderHint(QPainter::SmoothPixmapTransform, screenzoom::smooth(screenzoom::shown(scale_, *this)));
        p.drawImage(target, dlg_->image());
        // Les contraintes : la courbe que la ligne de la scène fait sur l'image, ses extrémités
        p.setRenderHint(QPainter::Antialiasing);
        const img::WideAngle s = dlg_->settings();
        const auto curves = dlg_->curves(dlg_->showingCorrected());
        for (size_t k = 0; k < curves.size() && k < s.constraints.size(); ++k) {
            if (curves[k].size() < 2) continue;
            QPainterPath path(toView(curves[k].front()));
            for (size_t i = 1; i < curves[k].size(); ++i) path.lineTo(toView(curves[k][i]));
            p.setPen(QPen(QColor(0, 0, 0, 160), 3));
            p.drawPath(path);
            p.setPen(QPen(orientationColor(s.constraints[k].orientation), 1.5));
            p.drawPath(path);
            p.setBrush(Qt::white);
            p.setPen(QPen(Qt::black, 1));
            for (const QPointF& e : {curves[k].front(), curves[k].back()}) p.drawEllipse(toView(e), 3, 3);
            p.setBrush(Qt::NoBrush);
        }
        if (drag_) {
            p.setPen(QPen(Qt::white, 1, Qt::DashLine));
            p.drawLine(toView(drag_->first), toView(drag_->second));
        }
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        setFocus();
        if (e->button() == Qt::RightButton) {
            const int k = dlg_->constraintAt(toDoc(e->position()), 6 / scale_);
            if (k >= 0) dlg_->constraintMenu(k, e->globalPosition().toPoint());
            return;
        }
        if (e->button() != Qt::LeftButton) return;
        if (space_ || dlg_->tool() == WideAngleDialog::Tool::Hand) {
            panFrom_ = e->position();
            return;
        }
        if (dlg_->tool() == WideAngleDialog::Tool::Zoom) {
            zoomAt(e->position(), (e->modifiers() & Qt::AltModifier) ? 0.5 : 2.0);
            return;
        }
        const QPointF at = toDoc(e->position());
        const QSize doc = dlg_->docSize();
        if (at.x() < 0 || at.y() < 0 || at.x() > doc.width() || at.y() > doc.height()) return; // hors de l'image
        drag_ = std::pair{at, at};
        dlg_->dragging(true);
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (panFrom_) {
            origin_ += e->position() - *panFrom_;
            panFrom_ = e->position();
            moved_ = true;
            update();
            return;
        }
        if (drag_) {
            drag_->second = toDoc(e->position());
            update();
        }
    }
    void mouseReleaseEvent(QMouseEvent* e) override
    {
        if (panFrom_) {
            panFrom_.reset();
            return;
        }
        if (e->button() == Qt::LeftButton && drag_) {
            drag_->second = toDoc(e->position());
            finish(e->modifiers() & Qt::ShiftModifier);
        }
    }
    void wheelEvent(QWheelEvent* e) override { zoomAt(e->position(), e->angleDelta().y() > 0 ? 1.25 : 0.8); }
    void keyPressEvent(QKeyEvent* e) override
    {
        if (e->key() == Qt::Key_Space && !e->isAutoRepeat()) {
            space_ = true;
            setCursor(Qt::OpenHandCursor);
            return;
        }
        if (e->key() == Qt::Key_Escape && drag_) {
            drag_.reset();
            dlg_->dragging(false);
            update();
            return;
        }
        QWidget::keyPressEvent(e);
    }
    void keyReleaseEvent(QKeyEvent* e) override
    {
        if (e->key() == Qt::Key_Space && !e->isAutoRepeat()) {
            space_ = false;
            setCursor(dlg_->tool() == WideAngleDialog::Tool::Hand ? Qt::OpenHandCursor : Qt::CrossCursor);
            return;
        }
        QWidget::keyReleaseEvent(e);
    }

private:
    void finish(bool shift)
    {
        const auto [a, b] = *drag_;
        drag_.reset();
        dlg_->dragging(false);
        // Un tracé de moins de 6 points d'écran n'ajoute rien (PhotoCraft)
        if (QLineF(toView(a), toView(b)).length() > 6) dlg_->addConstraint(img::wideConstraintFromDrag({a.x(), a.y()}, {b.x(), b.y()}, shift));
        update();
    }

    WideAngleDialog* dlg_;
    double scale_ = 1;
    QPointF origin_;
    bool moved_ = false, space_ = false;
    std::optional<QPointF> panFrom_;
    std::optional<std::pair<QPointF, QPointF>> drag_;
};

namespace {
struct SavedWide {
    img::WideAngle settings;
    img::Rect frame;
};

std::string encodeWide(const SavedWide& s)
{
    QJsonArray lines;
    for (const img::WideConstraint& c : s.settings.constraints) lines.append(QJsonArray{c.a[0], c.a[1], c.b[0], c.b[1], int(c.orientation)});
    const QJsonObject o{{"wideAngle", 1},
                        {"model", int(s.settings.model)},
                        {"focal", s.settings.focalLength},
                        {"crop", s.settings.cropFactor},
                        {"scale", s.settings.scale},
                        {"frame", QJsonArray{s.frame.x, s.frame.y, s.frame.w, s.frame.h}},
                        {"constraints", lines}};
    return QJsonDocument(o).toJson(QJsonDocument::Compact).toStdString();
}

std::optional<SavedWide> decodeWide(const std::vector<std::string>& values)
{
    if (values.empty() || !values.front().starts_with("l:{") || values.front().size() > (1u << 20)) return {};
    const auto o = QJsonDocument::fromJson(QByteArray::fromStdString(values.front().substr(2))).object();
    const auto in = [](const QJsonValue& v, double low, double high) { return v.isDouble() && v.toDouble() >= low && v.toDouble() <= high; };
    const auto frame = o["frame"].toArray(), lines = o["constraints"].toArray();
    constexpr double far = 1 << 28;
    if (o["wideAngle"].toInt() != 1 || !in(o["model"], 0, 3) || !in(o["focal"], 0, 10000) || !in(o["crop"], 0, 100) || !in(o["scale"], 1, 1000) ||
        frame.size() != 4 || !in(frame[0], -far, far) || !in(frame[1], -far, far) || !in(frame[2], 1, 1 << 20) || !in(frame[3], 1, 1 << 20) || lines.size() > 1000)
        return {};
    SavedWide out;
    out.settings.model = static_cast<img::WideModel>(o["model"].toInt());
    out.settings.focalLength = o["focal"].toDouble();
    out.settings.cropFactor = o["crop"].toDouble();
    out.settings.scale = o["scale"].toDouble();
    out.frame = {frame[0].toInt(), frame[1].toInt(), frame[2].toInt(), frame[3].toInt()};
    for (const auto& line : lines) {
        const auto c = line.toArray();
        if (c.size() != 5 || !in(c[4], 0, 2)) return {};
        for (int k = 0; k < 4; ++k)
            if (!in(c[k], -far, far)) return {};
        out.settings.constraints.push_back({{c[0].toDouble(), c[1].toDouble()}, {c[2].toDouble(), c[3].toDouble()}, static_cast<img::WideOrientation>(c[4].toInt())});
    }
    return out;
}

// Le cadre fait partie du réglage : le reste de l'objet, autour, ne change pas (PhotoCraft)
Session::Filter onFrame(Session::Filter fn, img::Rect frame)
{
    return [fn = std::move(fn), frame](img::Plane& p, const img::FilterArea& area, const img::Mask& sel) { return fn(p, img::FilterArea(frame, area.content, frame), sel); };
}
} // namespace

WideAngleDialog::WideAngleDialog(QWidget* parent, Session* session, double focal, double focal35)
    : QDialog(parent), session_(session), focal_(focal), focal35_(focal35)
{
    gCurrent = this;
    setObjectName(QStringLiteral("wideAngleDialog"));
    bounds_ = session->doc().bounds();
    if (const auto values = session->editedFilterValues())
        if (const auto saved = decodeWide(*values)) {
            const auto [dx, dy] = img::filterMove(*values);
            if (img::workableFrame(saved->frame, bounds_)) bounds_ = saved->frame.translated(dx, dy);
        }
    // Le calque cible, réduit à 800 pixels de côté au plus pour l'aperçu (PhotoCraft)
    {
        const std::optional<img::Plane> target = session->filterInput();
        std::vector<uint8_t> full(static_cast<size_t>(bounds_.w) * static_cast<size_t>(bounds_.h) * 4);
        target->pixels.readRect(bounds_.translated(-target->x, -target->y), full.data(), static_cast<std::ptrdiff_t>(bounds_.w) * 4);
        proxyScale_ = std::min(1.0, 800.0 / std::max({bounds_.w, bounds_.h, 1}));
        pw_ = std::max(1, static_cast<int>(std::lround(bounds_.w * proxyScale_)));
        ph_ = std::max(1, static_cast<int>(std::lround(bounds_.h * proxyScale_)));
        proxy_.assign(static_cast<size_t>(pw_) * ph_ * 4, 0);
        for (int y = 0; y < ph_; ++y) {
            const int y0 = y * bounds_.h / ph_, y1 = std::max(y0 + 1, (y + 1) * bounds_.h / ph_);
            for (int x = 0; x < pw_; ++x) {
                const int x0 = x * bounds_.w / pw_, x1 = std::max(x0 + 1, (x + 1) * bounds_.w / pw_);
                double acc[4] = {0, 0, 0, 0};
                for (int yy = y0; yy < y1; ++yy)
                    for (int xx = x0; xx < x1; ++xx)
                        for (int c = 0; c < 4; ++c) acc[c] += full[(static_cast<size_t>(yy) * bounds_.w + xx) * 4 + c];
                const double nPix = static_cast<double>((y1 - y0) * (x1 - x0)), a = acc[3] / nPix / 255;
                float* o = &proxy_[(static_cast<size_t>(y) * pw_ + x) * 4];
                for (int c = 0; c < 3; ++c) o[c] = a > 0 ? static_cast<float>(std::min(acc[c] / nPix / 255 / a, 1.0)) : 0; // prémultiplié → droit
                o[3] = static_cast<float>(a);
            }
        }
        source_ = QImage(pw_, ph_, QImage::Format_RGBA8888);
        for (int y = 0; y < ph_; ++y)
            for (int x = 0; x < pw_; ++x) {
                const float* q = &proxy_[(static_cast<size_t>(y) * pw_ + x) * 4];
                source_.setPixelColor(x, y, QColor::fromRgbF(q[0], q[1], q[2], q[3]));
            }
        shown_ = source_;
    }

    auto* root = new QHBoxLayout(this);
    // Outils, à gauche : Contrainte (A), Main (H), Zoom (Z)
    auto* toolCol = new QVBoxLayout;
    tools_ = new QButtonGroup(this);
    struct ToolDef {
        Tool tool;
        const char* name;
        const char* icon;
        const char* key;
        const char* object;
    };
    static const ToolDef defs[] = {
        {Tool::Constraint, QT_TR_NOOP("Outil Contrainte"), "spline", "A", "wideConstraintTool"},
        {Tool::Hand, QT_TR_NOOP("Outil Main"), "hand", "H", "wideHandTool"},
        {Tool::Zoom, QT_TR_NOOP("Outil Zoom"), "zoom-in", "Z", "wideZoomTool"},
    };
    for (const ToolDef& d : defs) {
        auto* b = new QToolButton;
        b->setObjectName(QString::fromLatin1(d.object));
        b->setIcon(icons::get(QString::fromLatin1(d.icon)));
        b->setToolTip(tr(d.name) + QStringLiteral(" (") + QString::fromLatin1(d.key) + QStringLiteral(")"));
        b->setShortcut(QKeySequence(QString::fromLatin1(d.key)));
        b->setCheckable(true);
        b->setAutoRaise(true);
        tools_->addButton(b, static_cast<int>(d.tool));
        toolCol->addWidget(b);
    }
    toolCol->addStretch();
    tools_->button(0)->setChecked(true);
    connect(tools_, &QButtonGroup::idClicked, this, [this](int id) { setTool(static_cast<Tool>(id)); });
    root->addLayout(toolCol);
    view_ = new WideAngleView(this);
    root->addWidget(view_, 1);

    // Colonne des réglages
    auto* side = new QVBoxLayout;
    auto* correction = new QGroupBox(tr("Correction"));
    auto* form = new QFormLayout(correction);
    model_ = new QComboBox;
    model_->setObjectName(QStringLiteral("wideModel"));
    model_->addItems({tr("Auto"), tr("Fisheye"), tr("Perspective"), tr("Sphérique complète")}); // dans l'ordre de WideModel
    form->addRow(tr("Correction :"), model_);
    const auto spin = [&](const QString& label, const char* name, double lo, double hi, double value, int decimals, double step, const QString& suffix) {
        auto* s = new QDoubleSpinBox;
        s->setObjectName(QLatin1String(name));
        s->setRange(lo, hi);
        s->setDecimals(decimals);
        s->setSingleStep(step);
        s->setValue(value);
        s->setSuffix(suffix);
        form->addRow(label, s);
        return s;
    };
    scale_ = spin(tr("Échelle :"), "wideScale", 50, 150, 100, 0, 1, QStringLiteral(" %"));
    focal_Field = spin(tr("Focale :"), "wideFocal", 0, 200, 0, 2, 1, QStringLiteral(" mm"));
    crop_ = spin(tr("Facteur de recadrage :"), "wideCrop", 0.1, 10, 1, 2, 0.1, QString());
    side->addWidget(correction);
    constraintsBox_ = new QGroupBox;
    constraintsBox_->setObjectName(QStringLiteral("wideConstraints"));
    auto* cl = new QVBoxLayout(constraintsBox_);
    rows_ = new QVBoxLayout;
    cl->addLayout(rows_);
    auto* add = new QPushButton(tr("Ajouter une contrainte…"));
    add->setObjectName(QStringLiteral("wideAddConstraint"));
    cl->addWidget(add);
    side->addWidget(constraintsBox_);
    preview_ = new QCheckBox(tr("Aperçu"));
    preview_->setObjectName(QStringLiteral("widePreview"));
    preview_->setChecked(true);
    side->addWidget(preview_);
    auto* hint = new QLabel(tr("Faites glisser sur l'image pour ajouter une contrainte ; Maj pour horizontale ou verticale ; "
                               "clic droit sur une contrainte pour la changer ou la supprimer."));
    hint->setWordWrap(true);
    QFont small = hint->font();
    small.setPointSizeF(small.pointSizeF() * 0.9);
    hint->setFont(small);
    side->addWidget(hint);
    side->addStretch();
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("OK"));
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("Annuler"));
    side->addWidget(buttons);
    auto* sideWidget = new QWidget;
    sideWidget->setLayout(side);
    sideWidget->setFixedWidth(300);
    root->addWidget(sideWidget);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    // Réglages : la focale vient du fichier tant qu'elle n'est pas donnée (PhotoCraft)
    img::WideAngle start = img::wideAngleWithCamera(img::WideAngle{}, focal_, focal35_);
    loading_ = true;
    model_->setCurrentIndex(static_cast<int>(start.model));
    scale_->setValue(start.scale);
    focal_Field->setValue(start.focalLength);
    crop_->setValue(start.cropFactor);
    loading_ = false;
    state_ = start;
    history_ = {state_};
    historyAt_ = 0;
    connect(model_, &QComboBox::currentIndexChanged, this, [this] { readFields(); });
    for (QDoubleSpinBox* s : {scale_, focal_Field, crop_}) connect(s, &QDoubleSpinBox::editingFinished, this, [this] { readFields(); });
    for (QDoubleSpinBox* s : {scale_, focal_Field, crop_}) connect(s, &QDoubleSpinBox::valueChanged, this, [this, s] {
            if (!s->hasFocus()) readFields(); // flèches et molette ; la saisie attend la fin
        });
    connect(preview_, &QCheckBox::toggled, this, [this] { refresh(); });
    connect(add, &QPushButton::clicked, this, [this] {
        // Ajouter une contrainte… : Début, Fin (pixels du document) et Orientation
        QDialog form(this);
        form.setWindowTitle(tr("Ajouter une contrainte"));
        auto* fl = new QFormLayout(&form);
        const auto coord = [&](double max, double value) {
            auto* s = new QDoubleSpinBox;
            s->setRange(-max, 2 * max);
            s->setDecimals(1);
            s->setValue(value);
            return s;
        };
        auto* ax = coord(bounds_.w, bounds_.w * 0.25);
        auto* ay = coord(bounds_.h, bounds_.h * 0.5);
        auto* bx = coord(bounds_.w, bounds_.w * 0.75);
        auto* by = coord(bounds_.h, bounds_.h * 0.5);
        auto* start = new QHBoxLayout;
        start->addWidget(ax);
        start->addWidget(ay);
        auto* end = new QHBoxLayout;
        end->addWidget(bx);
        end->addWidget(by);
        fl->addRow(tr("Début :"), start);
        fl->addRow(tr("Fin :"), end);
        auto* orient = new QComboBox;
        orient->addItems({tr("Libre"), tr("Horizontale"), tr("Verticale")});
        fl->addRow(tr("Orientation :"), orient);
        auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        bb->button(QDialogButtonBox::Ok)->setText(tr("OK"));
        bb->button(QDialogButtonBox::Cancel)->setText(tr("Annuler"));
        fl->addRow(bb);
        connect(bb, &QDialogButtonBox::accepted, &form, &QDialog::accept);
        connect(bb, &QDialogButtonBox::rejected, &form, &QDialog::reject);
        if (form.exec() != QDialog::Accepted) return;
        addConstraint({{ax->value(), ay->value()}, {bx->value(), by->value()}, static_cast<img::WideOrientation>(orient->currentIndex())});
    });
    new UndoKeys(this, [this](bool back) { back ? undo() : redo(); });
    auto* undoKey = new QShortcut(QKeySequence::Undo, this);
    connect(undoKey, &QShortcut::activated, this, [this] { undo(); });
    auto* redoKey = new QShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+Z")), this);
    connect(redoKey, &QShortcut::activated, this, [this] { redo(); });
    resize(1100, 720);
    rebuildList();
    refresh();
}

WideAngleDialog::~WideAngleDialog()
{
    if (gCurrent == this) gCurrent = nullptr;
}

img::WideAngle WideAngleDialog::settings() const { return state_; }

void WideAngleDialog::readFields()
{
    if (loading_) return;
    img::WideAngle s = state_;
    s.model = static_cast<img::WideModel>(model_->currentIndex());
    s.scale = scale_->value();
    s.focalLength = focal_Field->value();
    s.cropFactor = crop_->value();
    if (s == state_) return;
    state_ = s;
    record();
    refresh();
}

void WideAngleDialog::setSettings(const img::WideAngle& p, bool rec)
{
    state_ = p;
    loading_ = true;
    model_->setCurrentIndex(static_cast<int>(p.model));
    scale_->setValue(p.scale);
    focal_Field->setValue(p.focalLength);
    crop_->setValue(p.cropFactor);
    loading_ = false;
    if (rec) record();
    rebuildList();
    refresh();
}

void WideAngleDialog::record()
{
    history_.resize(historyAt_ + 1);
    history_.push_back(state_);
    historyAt_ = history_.size() - 1;
}

bool WideAngleDialog::undo()
{
    if (historyAt_ == 0) return false;
    --historyAt_;
    setSettings(history_[historyAt_], false);
    return true;
}

bool WideAngleDialog::redo()
{
    if (historyAt_ + 1 >= history_.size()) return false;
    ++historyAt_;
    setSettings(history_[historyAt_], false);
    return true;
}

void WideAngleDialog::addConstraint(const img::WideConstraint& c)
{
    state_.constraints.push_back(c);
    record();
    rebuildList();
    refresh();
}

void WideAngleDialog::setOrientation(int index, img::WideOrientation o)
{
    if (index < 0 || index >= static_cast<int>(state_.constraints.size()) || state_.constraints[index].orientation == o) return;
    state_.constraints[index].orientation = o;
    record();
    rebuildList();
    refresh();
}

void WideAngleDialog::removeConstraint(int index)
{
    if (index < 0 || index >= static_cast<int>(state_.constraints.size())) return;
    state_.constraints.erase(state_.constraints.begin() + index);
    record();
    rebuildList();
    refresh();
}

void WideAngleDialog::rebuildList()
{
    // Les anciennes lignes partent plus tard : la ligne dont le signal reconstruit la liste est encore en cours
    while (QLayoutItem* item = rows_->takeAt(0)) {
        if (QLayout* l = item->layout()) {
            while (QLayoutItem* sub = l->takeAt(0)) {
                if (QWidget* w = sub->widget()) {
                    w->hide();
                    w->deleteLater();
                }
                delete sub;
            }
        }
        delete item;
    }
    constraintsBox_->setTitle(tr("Contraintes (%1)").arg(state_.constraints.size()));
    for (int k = 0; k < static_cast<int>(state_.constraints.size()); ++k) {
        auto* row = new QHBoxLayout;
        row->addWidget(new QLabel(QString::number(k + 1)));
        auto* orient = new QComboBox;
        orient->setObjectName(QStringLiteral("wideOrientation%1").arg(k + 1));
        orient->setAccessibleName(tr("Orientation de la contrainte %1").arg(k + 1));
        orient->addItems({tr("Libre"), tr("Horizontale"), tr("Verticale")});
        orient->setCurrentIndex(static_cast<int>(state_.constraints[k].orientation));
        connect(orient, &QComboBox::currentIndexChanged, this, [this, k](int i) { setOrientation(k, static_cast<img::WideOrientation>(i)); });
        row->addWidget(orient, 1);
        auto* del = new QPushButton(tr("Supprimer"));
        del->setObjectName(QStringLiteral("wideDelete%1").arg(k + 1));
        del->setAccessibleName(tr("Supprimer la contrainte %1").arg(k + 1));
        connect(del, &QPushButton::clicked, this, [this, k] { removeConstraint(k); });
        row->addWidget(del);
        rows_->addLayout(row);
        if (isVisible())
            for (int i = 0; i < row->count(); ++i)
                if (QWidget* w = row->itemAt(i)->widget()) w->show();
    }
}

void WideAngleDialog::updateTitle()
{
    // « Grand-angle adaptatif (calque, 66 %) »
    const img::Layer* layer = session_->doc().activeLayer();
    const QString name = layer ? QString::fromStdString(layer->name) : QString();
    setWindowTitle(tr("Grand-angle adaptatif (%1, %2 %)").arg(name, QString::number(std::lround(view_->scale() * 100))));
}

bool WideAngleDialog::preview() const { return preview_->isChecked(); }
void WideAngleDialog::setPreview(bool on) { preview_->setChecked(on); }

bool WideAngleDialog::showingCorrected() const { return preview_->isChecked() && !dragging_ && mesh_.has_value(); }

void WideAngleDialog::dragging(bool on)
{
    // Pendant un tracé, l'image source (PhotoCraft)
    if (dragging_ == on) return;
    dragging_ = on;
    shown_ = showingCorrected() ? shown_ : source_;
    if (!on) refresh();
    view_->update();
}

void WideAngleDialog::setTool(Tool t)
{
    tool_ = t;
    if (QAbstractButton* b = tools_->button(static_cast<int>(t))) b->setChecked(true);
    view_->setCursor(t == Tool::Hand ? Qt::OpenHandCursor : t == Tool::Zoom ? Qt::PointingHandCursor : Qt::CrossCursor);
}

std::vector<std::vector<QPointF>> WideAngleDialog::curves(bool corrected) const
{
    const img::WideCamera cam(state_, img::Rect{0, 0, bounds_.w, bounds_.h});
    std::vector<std::vector<QPointF>> out;
    for (const img::WideConstraint& c : state_.constraints) {
        std::vector<QPointF> pts;
        for (const auto& q : cam.arc(c.a, c.b, 24)) {
            if (corrected && mesh_) {
                // Par le maillage de l'aperçu (pixels du proxy)
                const auto m = mesh_->map(img::Rect{0, 0, pw_, ph_}, {q[0] * proxyScale_, q[1] * proxyScale_});
                pts.emplace_back(m[0] / proxyScale_, m[1] / proxyScale_);
            } else {
                pts.emplace_back(q[0], q[1]);
            }
        }
        out.push_back(std::move(pts));
    }
    return out;
}

int WideAngleDialog::constraintAt(QPointF doc, double tolerance) const
{
    const auto shown = curves(showingCorrected());
    int best = -1;
    double bestD = tolerance;
    for (int k = 0; k < static_cast<int>(shown.size()); ++k)
        for (size_t i = 1; i < shown[k].size(); ++i) {
            const QPointF a = shown[k][i - 1], b = shown[k][i], d = b - a;
            const double l2 = QPointF::dotProduct(d, d);
            const double t = l2 > 0 ? std::clamp(QPointF::dotProduct(doc - a, d) / l2, 0.0, 1.0) : 0;
            const double dist = QLineF(doc, a + d * t).length();
            if (dist <= bestD) bestD = dist, best = k;
        }
    return best;
}

void WideAngleDialog::constraintMenu(int index, const QPoint& global)
{
    QMenu menu(this);
    for (img::WideOrientation o : {img::WideOrientation::Free, img::WideOrientation::Horizontal, img::WideOrientation::Vertical}) {
        QAction* a = menu.addAction(orientationName(o));
        a->setCheckable(true);
        a->setChecked(state_.constraints[index].orientation == o);
        connect(a, &QAction::triggered, this, [this, index, o] { setOrientation(index, o); });
    }
    menu.addSeparator();
    connect(menu.addAction(tr("Supprimer")), &QAction::triggered, this, [this, index] { removeConstraint(index); });
    menu.exec(global);
}

void WideAngleDialog::refresh()
{
    mesh_.reset();
    if (preview_->isChecked()) {
        // La correction sur le proxy : les contraintes passent en pixels du proxy
        img::WideAngle p = state_;
        for (auto& c : p.constraints) {
            c.a = {c.a[0] * proxyScale_, c.a[1] * proxyScale_};
            c.b = {c.b[0] * proxyScale_, c.b[1] * proxyScale_};
        }
        mesh_ = img::solveWideAngle(p, img::Rect{0, 0, pw_, ph_});
        std::vector<float> px = proxy_;
        img::wideAngleStraight(px, pw_, ph_, *mesh_);
        QImage im(pw_, ph_, QImage::Format_RGBA8888);
        for (int y = 0; y < ph_; ++y) {
            uchar* line = im.scanLine(y);
            for (int x = 0; x < pw_; ++x)
                for (int c = 0; c < 4; ++c) line[x * 4 + c] = static_cast<uchar>(std::lround(std::clamp(px[(static_cast<size_t>(y) * pw_ + x) * 4 + c], 0.0f, 1.0f) * 255));
        }
        shown_ = dragging_ ? source_ : im;
    } else {
        shown_ = source_;
    }
    updateTitle();
    view_->update();
}

WideAngleDialog* currentWideAngleDialog() { return gCurrent; }

std::string WideAngleDialog::recordedState() const { return encodeWide({state_, bounds_}); }

bool WideAngleDialog::restoreState(const std::vector<std::string>& values)
{
    auto saved = decodeWide(values);
    if (!saved) return false;
    // Une action rejouée sur une image d'une autre taille : les contraintes gardent leur place relative
    const double sx = static_cast<double>(bounds_.w) / saved->frame.w, sy = static_cast<double>(bounds_.h) / saved->frame.h;
    for (img::WideConstraint& c : saved->settings.constraints)
        for (auto* q : {&c.a, &c.b}) *q = {(*q)[0] * sx, (*q)[1] * sy};
    setSettings(saved->settings);
    return true;
}

Session::Filter recordedWideAngle(const std::vector<std::string>& values)
{
    const auto saved = decodeWide(values);
    if (!saved) return {};
    return onFrame(makeFilter(false, wideAngleFilter(saved->settings)), saved->frame);
}

FilterFn wideAngleFilter(const img::WideAngle& p)
{
    // Géométrique : toutes les couches à la fois, l'encre noire du CMJN par le même maillage
    img::FilterExact exact{img::FilterSamples::Together, [p](img::FloatImage& px, img::FloatImage& black, const img::DocumentColor& c, int w, int h, int, int) {
                               const img::WideMesh mesh = img::solveWideAngle(p, img::Rect{0, 0, w, h});
                               const bool unbounded = c.format.sample == img::SampleType::F32;
                               img::wideAngleStraight(px, w, h, mesh, unbounded);
                               if (!black.empty()) img::wideAngleStraight(black, w, h, mesh, unbounded);
                           },
                           {}};
    return FilterFn{[p](img::FloatImage& px, int w, int h, int, int) { img::wideAngleStraight(px, w, h, p); }, img::FilterReach::Canvas, std::move(exact)};
}

std::optional<LastFilter> runAdaptiveWideAngle(QWidget* parent, Session* session)
{
    if (!session->canAdjust()) return std::nullopt;
    // La focale du fichier du document (EXIF), s'il en a un
    const auto camera = cameraInfoForFile(session->path());
    WideAngleDialog dlg(parent, session, camera.focal, camera.focal35);
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    const img::WideAngle p = dlg.settings();
    if (p.constraints.empty() && std::abs(p.scale - 100) < 1e-9 && !session->editedFilterValues()) return std::nullopt; // rien à faire
    const FilterFn fn = wideAngleFilter(p);
    QApplication::setOverrideCursor(Qt::WaitCursor);
    // L'arrière-plan devient un calque : les bords libérés sont transparents (PhotoCraft)
    session->floatActiveBackground();
    Session::Filter filter = session->smartFilterPending() ? onFrame(makeFilter(false, fn), dlg.frame()) : makeFilter(session, fn);
    // Un calque de pixels est redressé en entier, sélection ou non : elle briserait l'image à son bord (PhotoCraft #27516).
    // Un objet dynamique, un masque et une couche la gardent
    filter = onWholeLayer(session, std::move(filter));
    const bool ok = session->applyFilterNow(filter, QObject::tr("Grand-angle adaptatif"));
    QApplication::restoreOverrideCursor();
    if (!ok) return std::nullopt;
    return LastFilter{.name = QObject::tr("Grand-angle adaptatif"), .fn = fn, .wholeLayer = true};
}
