#include "typefields.h"
#include "preferences.h"
#include "similarfonts.h"
#include "textrender.h"
#include "toolstate.h"
#include "valuescrub.h"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QCompleter>
#include <QCoreApplication>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QLocale>
#include <QMessageBox>
#include <QMouseEvent>
#include <QScrollBar>
#include <QSettings>
#include <QStandardItemModel>
#include <QTimer>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <utility>

namespace TypeFields {

double Units::scale() const
{
    if (kind == 1) return 1 / img::pointsPerPixel(dpi);
    if (kind == 2) return 25.4 / 72.;
    return points / 72.; // le calque garde des points PostScript (PhotoCraft #26009)
}

QString Units::suffix() const
{
    if (kind == 1) return QStringLiteral(" px");
    if (kind == 2) return QStringLiteral(" mm");
    return QStringLiteral(" pt");
}

QString Units::format(double points) const
{
    QLocale locale;
    locale.setNumberOptions(QLocale::OmitGroupSeparator);
    const double v = points * scale();
    QString s = locale.toString(v, 'f', std::abs(v) < 0.01 ? 5 : 2);
    while (s.contains(locale.decimalPoint()) && (s.endsWith(QLatin1Char('0')) || s.endsWith(locale.decimalPoint()))) s.chop(1);
    return s + suffix();
}

namespace {
// Un cran de molette part de la mesure écrite, pas de la dernière ligne choisie de la liste : depuis 100 pt, Qt sautait à 6 pt, ou ne
// faisait rien
class MeasureWheel final : public QObject {
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject* o, QEvent* e) override
    {
        auto* box = static_cast<QComboBox*>(o);
        const double factor = box->property("typeScale").toDouble();
        if (e->type() != QEvent::Wheel || !box->isEnabled() || factor <= 0) return false;
        QString text = box->currentText().trimmed();
        while (!text.isEmpty() && !text.back().isDigit()) text.chop(1); // l'unité
        bool ok = false;
        const double value = QLocale().toDouble(text, &ok) / factor;
        const int turned = static_cast<QWheelEvent*>(e)->angleDelta().y();
        if (!ok || turned == 0) return false;
        int next = -1;
        for (int i = 0; i < box->count(); ++i) {
            if (!box->itemData(i).isValid()) continue; // (Auto), Autre
            const double v = box->itemData(i).toDouble();
            if (turned > 0 && v < value * 0.9999) next = i;
            if (turned < 0 && v > value * 1.0001) {
                next = i;
                break;
            }
        }
        e->accept();
        if (next < 0) return true;
        box->setCurrentIndex(next);
        emit box->activated(next);
        emit box->textActivated(box->currentText());
        return true;
    }
};
} // namespace

void Units::choices(QComboBox* box, int first, double maximum) const
{
    if (!box->property("typeScale").isValid()) box->installEventFilter(new MeasureWheel(box));
    const double factor = scale();
    if (box->property("typeScale").toDouble() == factor && box->property("typeUnit").toInt() == kind) return;
    const QSignalBlocker block(box);
    box->setProperty("typeScale", factor);
    box->setProperty("typeUnit", kind);
    ValueScrub::makeScrubbable(box, 0.01 * factor, maximum * factor);
    int index = first;
    // Des points ronds dans la taille choisie, comme on les taperait ; dans une autre unité, ceux du calque
    const double whole = kind == 0 ? factor : 1;
    for (int points : {6, 8, 9, 10, 11, 12, 14, 18, 24, 30, 36, 48, 60, 72}) {
        if (index >= box->count()) box->addItem(format(points / whole), points / whole);
        else {
            box->setItemText(index, format(points / whole));
            box->setItemData(index, points / whole);
        }
        ++index;
    }
}

std::optional<double> Units::readLength(const QComboBox* box) const
{
    // La liste garde la mesure exacte en points, même si le libellé en millimètres est arrondi.
    const int index = box->currentIndex();
    if (index >= 0 && box->currentText() == box->itemText(index) && box->currentData().isValid()) return box->currentData().toDouble();
    QString text = box->currentText().trimmed().toLower();
    double factor = 1. / scale();
    for (const auto& [unit, multiple] : {std::pair{"pt", 72.0 / points}, {"px", 72.0 / std::max(1.0, dpi)}, {"in", 72.0}, {"po", 72.0},
                                         {"cm", 72.0 / 2.54}, {"mm", 72.0 / 25.4}, {"pc", 12 * 72.0 / points}}) {
        if (!text.endsWith(QLatin1String(unit))) continue;
        text.chop(2);
        factor = multiple;
        break;
    }
    QLocale locale;
    locale.setNumberOptions(QLocale::RejectGroupSeparator | QLocale::OmitGroupSeparator);
    bool ok = false;
    text = text.trimmed();
    double length = locale.toDouble(text, &ok);
    // L'autre marque décimale aussi : en français, le pavé numérique donne souvent un point. Trois chiffres après elle feraient
    // un séparateur de milliers : refusé
    const QChar other = locale.decimalPoint() == QLatin1String(",") ? QLatin1Char('.') : QLatin1Char(',');
    if (const qsizetype at = text.indexOf(other); !ok && at >= 0 && text.size() - at - 1 != 3)
        length = QLocale::c().toDouble(QString(text).replace(at, 1, QLatin1Char('.')), &ok);
    length *= factor;
    if (!ok || !std::isfinite(length)) return std::nullopt;
    return length;
}

// Une borne affichée au centième rend la borne exacte : 0,01 et 1 300,86 pt traditionnels sont permis
double Units::atEnd(double length, double low, double high) const
{
    if (kind != 0 || points == 72) return length;
    for (const double end : {low, high})
        if (std::round(length * scale() * 100) == std::round(end * scale() * 100)) return end;
    return length;
}

SizeEntry Units::readSize(const QComboBox* box, bool cents) const
{
    auto points = readLength(box);
    if (points && cents && kind == 0) points = std::round(*points * scale() * 100) / 100 / scale();
    if (points) points = atEnd(*points, 0.01, 1296);
    if (points && *points >= 0.01 && *points <= 1296) return {points, {}};

    const QString minimum = format(0.01);
    const QString maximum = format(1296);
    if (!points) {
        return {std::nullopt, invalidEntry(minimum, maximum)};
    }
    return outOfRange(*points);
}

SizeEntry Units::outOfRange(double points, double low, double high) const
{
    return {std::clamp(points, low, high), rangeWarning(format(low), format(high))};
}

QString invalidEntry(const QString& low, const QString& high)
{
    return QCoreApplication::translate("TypeFields", "Saisie numérique incorrecte. Un nombre compris entre %1 et %2 est requis. La dernière valeur valide a été rétablie.").arg(low, high);
}

QString rangeWarning(const QString& low, const QString& high)
{
    return QCoreApplication::translate("TypeFields", "Une valeur comprise entre %1 et %2 est requise. La valeur la plus proche a été insérée.").arg(low, high);
}

QValidator::State LimitSpin::validate(QString& text, int& pos) const
{
    const auto state = QDoubleSpinBox::validate(text, pos);
    return state != QValidator::Intermediate && outside(text) ? QValidator::Intermediate : state;
}

void LimitSpin::fixup(QString& text) const
{
    const auto typed = outside(text);
    const double low = least.value_or(minimum());
    const auto end = [this](double v) { return locale().toString(v, 'g', 6) + (alertUnit ? suffix() : QString()); };
    if (!typed) {
        if (alertEmpty) warn(invalidEntry(end(low), end(maximum())));
        return QDoubleSpinBox::fixup(text);
    }
    text = textFromValue(std::clamp(*typed, low, maximum())) + suffix();
    warn(rangeWarning(end(low), end(maximum())));
}

void LimitSpin::warn(const QString& warning) const
{
    if (!alerts || owed) return;
    auto* self = const_cast<LimitSpin*>(this);
    owed = true;
    QTimer::singleShot(0, self, [self, warning] {
        self->owed = false;
        SizeEntry{std::nullopt, warning}.warn(self);
    });
}

std::optional<double> LimitSpin::outside(QString text) const
{
    text = text.trimmed();
    if (const QString unit = suffix().trimmed(); !unit.isEmpty() && text.endsWith(unit)) text.chop(unit.size());
    bool ok = false;
    const double v = locale().toDouble(text.trimmed(), &ok);
    return ok && std::isfinite(v) && (v < least.value_or(minimum()) || v > maximum()) ? std::optional(v) : std::nullopt;
}

void SizeEntry::warn(QWidget* parent) const
{
    if (warning.isEmpty()) return;
    QMessageBox box(QMessageBox::Warning, QStringLiteral("Imagine"), warning, QMessageBox::Ok, parent);
    box.setObjectName(QStringLiteral("typeSizeWarning"));
    box.exec();
}

namespace {

// La liste ouverte reçoit elle-même les touches. Échap doit aussi rendre le clavier à la vue dans ce cas.
class FamilyPicker final : public QObject {
public:
    FamilyPicker(QFontComboBox* box, std::function<void()> restore, std::function<void(const QString&)> preview)
        : QObject(box), box_(box), view_(box->view()), restore_(std::move(restore)), preview_(std::move(preview))
    {
        box->installEventFilter(this);
        box->lineEdit()->installEventFilter(this);
        view_->installEventFilter(this);
        view_->window()->installEventFilter(this);
        view_->viewport()->installEventFilter(this);
        view_->setMouseTracking(true);
        connect(view_->verticalScrollBar(), &QScrollBar::valueChanged, this, [this] {
            if (!hovered_.isEmpty()) follow(view_->viewport()->mapFromGlobal(QCursor::pos()));
        });
    }

    bool eventFilter(QObject* object, QEvent* e) override
    {
        if (e->type() == QEvent::Hide || (e->type() == QEvent::Leave && object == view_->viewport())) show({});
        if (e->type() == QEvent::MouseMove && object == view_->viewport()) follow(static_cast<QMouseEvent*>(e)->position().toPoint());
        if (e->type() != QEvent::ShortcutOverride && e->type() != QEvent::KeyPress) return false;
        const auto* key = static_cast<QKeyEvent*>(e);
        // La touche Tab parcourt les champs de la barre au lieu de masquer les panneaux.
        if (e->type() == QEvent::ShortcutOverride && (key->key() == Qt::Key_Tab || key->key() == Qt::Key_Backtab)) {
            e->accept();
            return true;
        }
        if (key->key() != Qt::Key_Escape) return false;
        e->accept();
        if (e->type() == QEvent::KeyPress) {
            box_->hidePopup();
            restore_();
            box_->clearFocus();
        }
        return true;
    }

private:
    void follow(QPoint point)
    {
        const QModelIndex index = view_->indexAt(point);
        show(index.isValid() && index.flags().testFlag(Qt::ItemIsEnabled) ? index.data().toString() : QString());
    }

    void show(const QString& family)
    {
        if (hovered_ == family) return;
        hovered_ = family;
        preview_(family);
    }

    QFontComboBox* box_;
    QAbstractItemView* view_;
    std::function<void()> restore_;
    std::function<void(const QString&)> preview_;
    QString hovered_;
};

} // namespace

bool missingFont(const ToolState& tools)
{
    const img::TextContent& t = tools.text;
    if (tools.textIsDefault || tools.mixedText(img::CharPatch::Family)) return false;
    const bool family = QFontDatabase::hasFamily(QString::fromStdString(t.family));
    // Une graisse choisie sur l'axe d'une police variable ne vient pas du style
    if (family && (tools.mixedText(img::CharPatch::FontStyle) || t.axis("wght"))) return false;
    return !missingTextFont(t).isEmpty();
}

QString familyText(const ToolState& tools, const QString& family)
{
    if (tools.mixedText(img::CharPatch::Family)) return {};
    return missingFont(tools) ? QLatin1Char('[') + family + QLatin1Char(']') : family;
}

void showMissingStyle(QComboBox* box, const ToolState& tools)
{
    const QSignalBlocker b(box);
    const QString style = QString::fromStdString(tools.text.style);
    box->clear();
    box->setPlaceholderText(tools.mixedText(img::CharPatch::FontStyle) ? QString() : QLatin1Char('[') + (style.isEmpty() ? QStringLiteral("Regular") : style) + QLatin1Char(']'));
}

FamilyBox::FamilyBox(QWidget* parent) : QFontComboBox(parent), line_(new QWidget(view()->viewport()))
{
    line_->setObjectName(QStringLiteral("recentFontsLine"));
    line_->setAutoFillBackground(true);
    line_->setBackgroundRole(QPalette::Mid);
    line_->setAttribute(Qt::WA_TransparentForMouseEvents);
    line_->hide();
    connect(this, &QComboBox::activated, this, [this](int i) {
        typed_ = false;
        if (const QString family = itemText(i); !stepping_ && !family.isEmpty()) noteRecent(family);
    });
    // Sous la liste, dans son menu
    auto* foot = foot_ = new QWidget;
    foot->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed); // la liste garde toute la hauteur
    foot->setAutoFillBackground(true); // sur le fond d'un menu, la case se confondrait avec lui
    auto* row = new QHBoxLayout(foot);
    row->setContentsMargins(6, 2, 6, 2);
    similar_ = new QCheckBox(QCoreApplication::translate("TypeFields", "Afficher les polices similaires"));
    similar_->setObjectName(QStringLiteral("similarFonts"));
    similar_->setFocusPolicy(Qt::NoFocus); // le clavier reste à la liste
    similarTo_ = new QLabel;
    similarTo_->setObjectName(QStringLiteral("similarFontsTo"));
    row->addWidget(similar_);
    row->addStretch();
    row->addWidget(similarTo_);
    if (auto* layout = qobject_cast<QBoxLayout*>(view()->parentWidget()->layout())) layout->addWidget(foot);
    else foot->setParent(this), foot->hide();
    view()->viewport()->installEventFilter(this);
    connect(similar_, &QCheckBox::toggled, this, &FamilyBox::showSimilar);
    // La recherche remplace la complétion de Qt, qui ne connaît que le début des familles
    setCompleter(nullptr);
    setInsertPolicy(QComboBox::NoInsert); // une frappe sans réponse n'est pas une famille
    auto* rows = new QStandardItemModel(this);
    search_ = new QCompleter(rows, this);
    search_->setCompletionMode(QCompleter::UnfilteredPopupCompletion);
    search_->setMaxVisibleItems(14);
    search_->setWidget(this);
    lineEdit()->installEventFilter(this);
    before_ = currentText();
    connect(lineEdit(), &QLineEdit::textChanged, this, [this](const QString& text) {
        if (std::exchange(edited_, false)) return;
        typed_ = false;
        before_ = text;
    });
    connect(lineEdit(), &QLineEdit::textEdited, this, [this, rows](const QString& text) {
        typed_ = edited_ = true; // Qt annonce la frappe avant le changement
        rows->clear();
        for (const QString& face : foundFaces(text)) {
            auto* row = new QStandardItem(QString(face).replace(QLatin1Char('\t'), QLatin1Char(' ')));
            row->setData(face);
            rows->appendRow(row);
        }
        if (!rows->rowCount()) return search_->popup()->hide();
        QRect at = rect();
        at.setWidth(std::max(width(), search_->popup()->sizeHintForColumn(0) + 40));
        search_->complete(at);
        search_->popup()->setCurrentIndex({}); // aucune ligne choisie d'avance
    });
    connect(search_, qOverload<const QModelIndex&>(&QCompleter::activated), this, [this](const QModelIndex& index) { pickFace(index.data(Qt::UserRole + 1).toString()); });
}

FamilyBox::~FamilyBox() { stopSearch(); }

void FamilyBox::stopSearch()
{
    cancel_ = true;
    if (finder_.joinable()) finder_.join();
    cancel_ = false;
}

void FamilyBox::showSimilar(bool on)
{
    stopSearch();
    similarTo_->clear();
    if (!on) {
        dropRecents();
        showRecents();
        view()->scrollToTop();
        return;
    }
    const QString reference = !under_.isEmpty() ? under_ : currentIndex() >= 0 ? itemText(currentIndex()) : currentText();
    similarTo_->setText(QCoreApplication::translate("TypeFields", "Recherche…"));
    finder_ = std::thread([this, reference, asked = ++searches_] {
        const QStringList found = similarfonts::nearest(reference, cancel_);
        if (cancel_) return;
        QMetaObject::invokeMethod(this, [this, reference, found, asked] {
            if (asked != searches_ || !similar_->isChecked() || !view()->isVisible() || cancel_) return;
            similarTo_->setText(found.isEmpty() ? QCoreApplication::translate("TypeFields", "Aucune police comparable") : QCoreApplication::translate("TypeFields", "Similaires à %1").arg(reference));
            if (found.isEmpty()) return;
            dropRecents();
            QStringList rows = QStringList{reference} + found;
            rows.removeIf([this](const QString& f) { return findText(f, Qt::MatchExactly | Qt::MatchCaseSensitive) < 0; });
            showHead(rows);
            onlyHead_ = true;
            if (auto* list = qobject_cast<QListView*>(view()))
                for (int i = static_cast<int>(rows.size()); i < count(); ++i) list->setRowHidden(i, true);
            line_->hide();
            view()->scrollToTop();
        }, Qt::QueuedConnection);
    });
}

void FamilyBox::noteRecent(const QString& family)
{
    QSettings settings;
    const int most = std::clamp(settings.value(QStringLiteral("prefs/recentFonts"), Preferences().recentFonts).toInt(), 0, 100);
    QStringList list = settings.value(QStringLiteral("fonts/recent")).toStringList();
    list.removeAll(family);
    list.prepend(family);
    settings.setValue(QStringLiteral("fonts/recent"), list.mid(0, most));
}

QStringList FamilyBox::foundFaces(const QString& typed)
{
    static QStringList all; // relue quand les polices changent
    static const bool watched = [] {
        QObject::connect(qApp, &QGuiApplication::fontDatabaseChanged, qApp, [] { all.clear(); });
        return true;
    }();
    Q_UNUSED(watched)
    const QStringList words = typed.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (words.isEmpty()) return {};
    if (all.isEmpty())
        for (const QString& family : QFontDatabase::families())
            if (!QFontDatabase::isPrivateFamily(family))
                for (const QString& style : QFontDatabase::styles(family)) all << family + QLatin1Char('\t') + style;
    QStringList found;
    for (const QString& face : all)
        if (std::ranges::all_of(words, [&](const QString& word) { return face.contains(word, Qt::CaseInsensitive); })) found << face;
    return found;
}

void FamilyBox::pickFace(const QString& face)
{
    const QString family = face.section(QLatin1Char('\t'), 0, 0), style = face.section(QLatin1Char('\t'), 1);
    if (family.isEmpty()) return;
    typed_ = false;
    {
        const QSignalBlocker b(this);
        setCurrentFont(QFont(family));
        setEditText(family);
    }
    noteRecent(family);
    if (facePicked) facePicked(family, style);
}

bool FamilyBox::enterPicks()
{
    if (!typed_) return false;
    const QString text = currentText().simplified();
    const QModelIndex row = search_->popup()->isVisible() ? search_->popup()->currentIndex() : QModelIndex();
    search_->popup()->hide();
    if (row.isValid()) { // une ligne atteinte aux flèches
        pickFace(row.data(Qt::UserRole + 1).toString());
        return true;
    }
    if (const int at = findText(text, Qt::MatchFixedString); at >= 0) {
        setCurrentIndex(at);
        emit activated(at);
        return true;
    }
    const QStringList found = foundFaces(text);
    if (found.isEmpty()) { // aucune police : le champ ne garde pas un nom que le texte n'a pas
        setEditText(before_);
        return true;
    }
    pickFace(found.first());
    return true;
}

bool FamilyBox::eventFilter(QObject* o, QEvent* e)
{
    if (o == lineEdit() && e->type() == QEvent::KeyPress)
        if (const int key = static_cast<QKeyEvent*>(e)->key(); (key == Qt::Key_Return || key == Qt::Key_Enter) && enterPicks()) return true;
    if (o == view()->viewport() && e->type() == QEvent::MouseMove)
        if (const QModelIndex at = view()->indexAt(static_cast<QMouseEvent*>(e)->position().toPoint()); at.isValid()) under_ = at.data().toString();
    return QFontComboBox::eventFilter(o, e);
}

void FamilyBox::showPopup()
{
    dropRecents();
    stopSearch();
    under_.clear();
    similarTo_->clear();
    {
        const QSignalBlocker b(similar_);
        similar_->setChecked(false);
    }
    showRecents();
    QFontComboBox::showPopup();
    // Qt compte la hauteur des seules lignes : la case s'y ajoute, s'il reste de la place en bas de l'écran
    if (QWidget* list = view()->window(); list != window() && list->isVisible()) {
        const int more = foot_->sizeHint().height(), top = mapToGlobal(QPoint()).y();
        const QRect room = screen()->availableGeometry();
        if (list->y() < top && list->y() - more >= room.top()) list->move(list->x(), list->y() - more), list->resize(list->width(), list->height() + more);
        else if (list->y() >= top && list->geometry().bottom() + more <= room.bottom()) list->resize(list->width(), list->height() + more);
    }
    // La liste s'ouvre sur la famille du texte : les lignes ajoutées en tête la lui font oublier la première fois
    if (const QModelIndex now = model()->index(currentIndex(), modelColumn(), rootModelIndex()); now.isValid()) {
        view()->setCurrentIndex(now);
        view()->scrollTo(now, QAbstractItemView::PositionAtCenter);
    }
    placeLine();
}

bool FamilyBox::event(QEvent* e)
{
    const bool done = QFontComboBox::event(e);
    // Qt fige la liste aux cinq tiers du champ : un champ étroit couperait les exemples
    if (e->type() == QEvent::Resize && view()->window() != window())
        view()->window()->setFixedWidth(std::max(width() * 5 / 3, view()->minimumWidth() + 2));
    return done;
}

void FamilyBox::showRecents()
{
    QSettings settings;
    const int most = std::clamp(settings.value(QStringLiteral("prefs/recentFonts"), Preferences().recentFonts).toInt(), 0, 100);
    QStringList list = settings.value(QStringLiteral("fonts/recent")).toStringList().mid(0, most);
    list.removeIf([this](const QString& f) { return findText(f, Qt::MatchExactly | Qt::MatchCaseSensitive) < 0; });
    showHead(list);
}

void FamilyBox::showHead(const QStringList& list)
{
    const QString shown = currentText();
    const bool listed = currentIndex() >= 0 && itemText(currentIndex()) == shown;
    if (!list.isEmpty()) {
        const QSignalBlocker b(this);
        insertItems(0, list);
        // La famille du texte se marque parmi les récentes quand elle y est
        if (const auto at = list.indexOf(shown); listed && at >= 0) setCurrentIndex(static_cast<int>(at));
        if (currentText() != shown) setEditText(shown); // une police manquante garde ses crochets
        recents_ = list;
    }
    placeLine();
}

void FamilyBox::placeLine()
{
    if (recents_.isEmpty() || !view()->isVisible()) return;
    const QRect last = view()->visualRect(model()->index(static_cast<int>(recents_.size()) - 1, modelColumn(), rootModelIndex()));
    line_->setGeometry(6, last.bottom(), std::max(0, view()->viewport()->width() - 12), 1); // la liste l'emporte en défilant
    line_->show();
    line_->raise();
}

void FamilyBox::hidePopup()
{
    cancel_ = true;
    QFontComboBox::hidePopup();
    QTimer::singleShot(0, this, &FamilyBox::dropRecents); // le choix du menu arrive après sa fermeture
}

void FamilyBox::dropRecents()
{
    line_->hide();
    if (std::exchange(onlyHead_, false))
        if (auto* all = qobject_cast<QListView*>(view()))
            for (int i = 0; i < count(); ++i) all->setRowHidden(i, false);
    const QStringList list = std::exchange(recents_, {});
    if (list.isEmpty() || itemText(0) != list.first() || model()->rowCount() < list.size() * 2) return;
    // Une nouvelle liste de polices, relue entre-temps, n'a plus ces lignes
    if (model()->match(model()->index(0, 0), Qt::DisplayRole, list.first(), 2, Qt::MatchExactly | Qt::MatchCaseSensitive).size() < 2) return;
    const QSignalBlocker b(this);
    const QString shown = currentText();
    const int n = static_cast<int>(list.size()), at = currentIndex();
    if (at >= 0 && at < n)
        for (int i = n; i < count(); ++i)
            if (itemText(i) == list[at]) {
                setCurrentIndex(i);
                break;
            }
    model()->removeRows(0, n);
    if (currentText() != shown) setEditText(shown);
}

void FamilyBox::keyPressEvent(QKeyEvent* e)
{
    if ((e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) && enterPicks()) return e->accept();
    stepping_ = !view()->isVisible() && e->key() != Qt::Key_Return && e->key() != Qt::Key_Enter;
    QFontComboBox::keyPressEvent(e);
    stepping_ = false;
}

void FamilyBox::focusOutEvent(QFocusEvent* e)
{
    QFontComboBox::focusOutEvent(e);
    // Une recherche laissée sans choix ; les listes prennent le clavier un moment
    if (typed_ && e->reason() != Qt::PopupFocusReason && e->reason() != Qt::ActiveWindowFocusReason && !search_->popup()->isVisible() && !view()->isVisible()) setEditText(before_);
}

void FamilyBox::wheelEvent(QWheelEvent* e)
{
    stepping_ = true;
    QFontComboBox::wheelEvent(e);
    stepping_ = false;
}

void watchFamily(QFontComboBox* box, std::function<void()> restore, std::function<void(const QString&)> preview)
{
    new FamilyPicker(box, std::move(restore), std::move(preview));
}

} // namespace TypeFields
