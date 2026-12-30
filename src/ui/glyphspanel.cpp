#include "glyphspanel.h"

#include "icons.h"
#include "textrender.h"
#include "typefields.h"

#include <QActionGroup>
#include <QComboBox>
#include <QFontComboBox>
#include <QFontDatabase>
#include <QGlyphRun>
#include <QHBoxLayout>
#include <QLabel>
#include <QListView>
#include <QListWidget>
#include <QMenu>
#include <QPainter>
#include <QRawFont>
#include <QScrollArea>
#include <QSettings>
#include <QShortcut>
#include <QSlider>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

constexpr int kForSelection = 1; // « Variantes pour la sélection »

// Un identifiant ne vaut que pour la face qui l'a fourni. Qt la dessine directement, sans caractère de remplacement.
class GlyphDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    // Toute la case : la liste donne à toutes la taille de la première, vide quand la police commence par un glyphe sans caractère
    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        const auto* grid = qobject_cast<const QListView*>(parent());
        return grid ? grid->gridSize() : QStyledItemDelegate::sizeHint(option, index);
    }
    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        QStyledItemDelegate::paint(painter, option, index);
        const quint32 id = index.data(GlyphsModel::GlyphIdRole).toUInt();
        if (!id) return;
        const QRawFont face = QRawFont::fromFont(index.data(Qt::FontRole).value<QFont>());
        if (!face.isValid()) return;
        QGlyphRun run;
        run.setRawFont(face);
        run.setGlyphIndexes({id});
        run.setPositions({QPointF()});
        const QRectF box = option.rect;
        painter->save();
        painter->setClipRect(box, Qt::IntersectClip);
        painter->setPen(option.palette.color(option.state & QStyle::State_Selected ? QPalette::HighlightedText : QPalette::Text));
        painter->drawGlyphRun({box.center().x() - face.boundingRect(id).center().x(), box.top() + box.height() * 0.8}, run);
        painter->restore();
    }
};

// Catégories de la liste Afficher (celles de PhotoCraft, après « Police entière » et « Variantes pour la sélection »)
bool inCategory(char32_t u, int category)
{
    const auto in = [u](char32_t a, char32_t b) { return u >= a && u <= b; };
    switch (category) {
    case 0: return true;
    case 2: return in(0x20, 0x7E);
    case 3: return in(0xA0, 0xFF);
    case 4: return in(0x100, 0x17F);
    case 5: return in(0x180, 0x24F);
    case 6: return in(0x370, 0x3FF) || in(0x1F00, 0x1FFF);
    case 7: return in(0x400, 0x52F);
    case 8: {
        const bool ascii = u < 0x80 && QChar(u).isPunct() && u != '$' && u != '+' && u != '<' && u != '=' && u != '>' && u != '^' && u != '`' && u != '|' && u != '~';
        return ascii || u == 0xA1 || u == 0xA7 || u == 0xAB || u == 0xB6 || u == 0xB7 || u == 0xBB || u == 0xBF || in(0x2010, 0x2027) || in(0x2030, 0x205E) ||
               in(0x2E00, 0x2E7F) || in(0x3000, 0x303F);
    }
    case 9: return QChar::isDigit(u) || QChar::category(u) == QChar::Number_Letter || QChar::category(u) == QChar::Number_Other || in(0x2150, 0x218F);
    case 10: return u == '$' || u == 0xA2 || u == 0xA3 || u == 0xA4 || u == 0xA5 || in(0x20A0, 0x20CF);
    case 11: {
        static const char32_t list[] = {0xA9, 0xAE, 0xB0, 0xA6, 0xA8, 0xAF, 0xB4, 0xB8, 0x2122, 0x2120, 0x2116, 0x212E, '^', '`', '|', '~'};
        for (char32_t c : list)
            if (u == c) return true;
        return in(0x2100, 0x214F) || in(0x2300, 0x23FF) || in(0x2500, 0x25FF);
    }
    case 12: {
        static const char32_t list[] = {'+', '<', '=', '>', 0xB1, 0xD7, 0xF7, 0xAC, 0xB5, 0xB9, 0xB2, 0xB3, 0xBC, 0xBD, 0xBE};
        for (char32_t c : list)
            if (u == c) return true;
        return in(0x2070, 0x209F) || in(0x2200, 0x22FF) || in(0x27C0, 0x27EF) || in(0x2980, 0x2AFF);
    }
    case 13: return in(0x2190, 0x21FF) || in(0x27F0, 0x27FF) || in(0x2900, 0x297F) || in(0x2B00, 0x2BFF);
    case 14: return in(0x2600, 0x27BF) || in(0x1F300, 0x1FAFF) || in(0xE000, 0xF8FF);
    default: return false;
    }
}

bool normalStyle(const QString& style)
{
    for (const char* normal : {"Regular", "Book", "Normal", "Roman", "Medium"})
        if (style == QLatin1String(normal)) return true;
    return false;
}

// « ss01=1 »
QString written(const std::optional<img::GlyphAlternate>& a) { return a ? QStringLiteral("%1=%2").arg(QString::fromStdString(a->tag)).arg(a->value) : QString(); }

std::optional<img::GlyphAlternate> readAlternate(const QString& s)
{
    const int value = s.mid(5).toInt();
    if (s.size() < 6 || s[4] != QLatin1Char('=') || value < 1 || value > 65535) return std::nullopt;
    const std::string tag = s.left(4).toStdString();
    if (tag.size() != 4) return std::nullopt;
    return img::GlyphAlternate{tag, value};
}

// La police de la case, avec la fonction de la variante
QFont withAlternate(QFont font, const std::optional<img::GlyphAlternate>& a)
{
    if (a)
        if (const auto tag = QFont::Tag::fromString(QLatin1String(a->tag))) font.setFeature(*tag, static_cast<quint32>(a->value));
    return font;
}

QString codeOf(char32_t u, const std::optional<img::GlyphAlternate>& a)
{
    QString code = QStringLiteral("U+%1").arg(uint(u), 4, 16, QLatin1Char('0')).toUpper();
    if (a) code += QStringLiteral(", ") + QString::fromStdString(a->tag);
    if (a && a->value > 1) code += QStringLiteral(" %1").arg(a->value);
    return code;
}

} // namespace

img::CharPatch GlyphSource::change(const img::CharStyle& at) const
{
    img::CharPatch p;
    p.fields = img::CharPatch::Alternate;
    p.value.alternate = alternate;
    const QString was = QString::fromStdString(at.style);
    const QString own = at.family.empty() ? defaultFontFamily() : QString::fromStdString(at.family);
    if (family.isEmpty() || (own == family && (was == style || (was.isEmpty() && normalStyle(style))))) return p;
    if (!alternate && !recent && !QFontDatabase::hasFamily(own)) return p; // police absente : le panneau n'a pas pu la montrer
    p.fields |= img::CharPatch::Family | img::CharPatch::FontStyle;
    p.value.family = family.toStdString();
    p.value.style = style.toStdString();
    return p;
}

QVariant GlyphsModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() >= rowCount()) return {};
    const FontGlyph& g = glyphs_[static_cast<size_t>(index.row())];
    if (g.unencoded) {
        switch (role) {
        case GlyphIdRole: return g.unencoded;
        case Qt::FontRole: return font_;
        case Qt::AccessibleTextRole:
        case Qt::ToolTipRole: return tr("Glyphe n° %1 (sans caractère)").arg(g.unencoded);
        default: return {};
        }
    }
    switch (role) {
    case Qt::DisplayRole:
    case Qt::UserRole: return QString(QChar::fromUcs4(g.ch)); // un caractère isolé : U+FEFF n'est pas une marque d'ordre des octets
    case AlternateRole: return written(g.alternate());
    case Qt::FontRole: return withAlternate(font_, g.alternate());
    case Qt::TextAlignmentRole: return int(Qt::AlignCenter);
    case Qt::ToolTipRole: return codeOf(g.ch, g.alternate());
    default: return {};
    }
}

void GlyphsModel::setGlyphs(std::vector<FontGlyph> glyphs, const QFont& font)
{
    beginResetModel();
    glyphs_ = std::move(glyphs);
    font_ = font;
    endResetModel();
}

void GlyphsModel::setFont(const QFont& font)
{
    font_ = font;
    if (!glyphs_.empty()) emit dataChanged(index(0), index(rowCount() - 1), {Qt::FontRole});
}

static constexpr int kCell = 30; // côté d'une case au départ

GlyphsPanel::GlyphsPanel(QWidget* parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("glyphsPanel"));
    // Dans un groupe bas, le panneau défile au lieu d'être coupé (PhotoCraft #30342)
    auto* whole = new QVBoxLayout(this);
    whole->setContentsMargins(0, 0, 0, 0);
    auto* area = new QScrollArea;
    area->setObjectName(QStringLiteral("glyphsScroll"));
    area->setFrameShape(QFrame::NoFrame);
    area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    area->setWidgetResizable(true);
    auto* page = new QWidget;
    area->setWidget(page);
    whole->addWidget(area);
    auto* root = new QVBoxLayout(page);
    root->setContentsMargins(8, 8, 8, 8);
    root->setSpacing(6);
    auto* family = new TypeFields::FamilyBox;
    family_ = family;
    family_->setObjectName(QStringLiteral("glyphsFamily"));
    style_ = new QComboBox;
    // Glyphes récemment utilisés
    root->addWidget(new QLabel(tr("Glyphes récemment utilisés")));
    recent_ = new QListWidget;
    recent_->setObjectName(QStringLiteral("glyphsRecent"));
    recent_->setViewMode(QListView::IconMode);
    recent_->setFlow(QListView::LeftToRight);
    recent_->setWrapping(false);
    recent_->setMovement(QListView::Static);
    recent_->setFixedHeight(46);
    recent_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    root->addWidget(recent_);
    auto* showRow = new QHBoxLayout;
    showRow->addWidget(new QLabel(tr("Afficher :")));
    category_ = new QComboBox;
    category_->setObjectName(QStringLiteral("glyphsCategory"));
    category_->addItems({tr("Police entière"), tr("Variantes pour la sélection"), tr("Latin de base"), tr("Latin 1"), tr("Latin étendu A"),
                         tr("Latin étendu B"), tr("Grec"), tr("Cyrillique"), tr("Ponctuation"), tr("Chiffres"), tr("Symboles monétaires"),
                         tr("Symboles"), tr("Symboles mathématiques"), tr("Flèches"), tr("Ornements")});
    showRow->addWidget(category_, 1);
    root->addLayout(showRow);
    grid_ = new QListView;
    grid_->setObjectName(QStringLiteral("glyphsGrid"));
    grid_->setFlow(QListView::LeftToRight);
    grid_->setWrapping(true);
    grid_->setMovement(QListView::Static);
    grid_->setResizeMode(QListView::Adjust);
    grid_->setUniformItemSizes(true);
    grid_->setTextElideMode(Qt::ElideNone);
    grid_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    model_ = new GlyphsModel(this);
    grid_->setModel(model_);
    grid_->setItemDelegate(new GlyphDelegate(grid_));
    grid_->setMinimumHeight(4 * kCell);
    root->addWidget(grid_, 1);
    // Bas du panneau, comme Photoshop : police et style ; taille des glyphes, puis des cases
    auto* bottom = new QHBoxLayout;
    // Leur plus long nom ne doit pas élargir la page : le panneau ne défile pas en largeur, il la couperait
    family_->setMinimumWidth(90);
    style_->setMinimumWidth(70);
    category_->setMinimumWidth(90);
    bottom->addWidget(family_, 3);
    bottom->addWidget(style_, 2);
    root->addLayout(bottom);
    bottom = new QHBoxLayout;
    const auto scaler = [&](const char* name, const char* icon, const QString& tip, int step) {
        auto* b = new QToolButton;
        b->setObjectName(QLatin1String(name));
        b->setIcon(icons::get(QLatin1String(icon)));
        b->setToolTip(tip);
        b->setAccessibleName(tip);
        b->setAutoRaise(true);
        connect(b, &QToolButton::clicked, this, [this, step] { scaleGlyphs(step); });
        bottom->addWidget(b);
        return b;
    };
    shrink_ = scaler("glyphsSmaller", "a-arrow-down", tr("Réduire les glyphes"), -10);
    grow_ = scaler("glyphsLarger", "a-arrow-up", tr("Agrandir les glyphes"), 10);
    bottom->addStretch();
    auto* smaller = new QToolButton;
    smaller->setIcon(icons::get(QStringLiteral("zoom-out")));
    smaller->setToolTip(tr("Réduire la taille d'affichage"));
    smaller->setAutoRaise(true);
    zoom_ = new QSlider(Qt::Horizontal);
    zoom_->setRange(16, 64);
    zoom_->setFixedWidth(90);
    zoom_->setValue(QSettings().value(QStringLiteral("glyphs/size"), kCell).toInt());
    auto* larger = new QToolButton;
    larger->setIcon(icons::get(QStringLiteral("zoom-in")));
    larger->setToolTip(tr("Augmenter la taille d'affichage"));
    larger->setAutoRaise(true);
    bottom->addWidget(smaller);
    bottom->addWidget(zoom_);
    bottom->addWidget(larger);
    root->addLayout(bottom);
    connect(smaller, &QToolButton::clicked, this, [this] { zoom_->setValue(zoom_->value() - 8); });
    connect(larger, &QToolButton::clicked, this, [this] { zoom_->setValue(zoom_->value() + 8); });
    connect(zoom_, &QSlider::valueChanged, this, [this](int v) {
        QSettings().setValue(QStringLiteral("glyphs/size"), v);
        resizeCells();
    });

    scale_ = std::clamp(QSettings().value(QStringLiteral("glyphs/scale"), 100).toInt(), 50, 150);
    recentList_ = QSettings().value(QStringLiteral("glyphs/recent")).toStringList();
    connect(family_, &QFontComboBox::currentFontChanged, this, [this] {
        const QString kept = style_->currentText();
        fillStyles();
        style_->setCurrentText(kept); // le style du même nom, si la famille l'a
        fill();
    });
    // Un choix va aux calques de texte choisis, sinon à l'outil ; pendant la saisie, au panneau seul (PhotoCraft #30291)
    const auto picked = [this](const QString& family, const QString& style) {
        if (editing_) held_ = true;
        else emit faceChosen(family, style);
    };
    connect(family_, &QFontComboBox::activated, this, [this, picked](int i) { picked(family_->itemText(i), {}); });
    family->facePicked = [this, picked](const QString& name, const QString& style) {
        fillStyles();
        style_->setCurrentText(style);
        fill();
        picked(name, style);
    };
    connect(style_, &QComboBox::activated, this, [this, picked] {
        fill();
        picked({}, style_->currentText());
    });
    connect(category_, &QComboBox::currentIndexChanged, this, [this] { fill(); });
    const auto choose = [this](const QModelIndex& at) {
        if (!at.isValid()) return;
        if (at.data(GlyphsModel::GlyphIdRole).isValid()) {
            emit refused(tr("Ce glyphe n'a pas de caractère à insérer dans le texte."));
            return;
        }
        emit glyphChosen(at.data(Qt::UserRole).toString(), {readAlternate(at.data(GlyphsModel::AlternateRole).toString()), family_->currentFont().family(), style_->currentText()});
    };
    connect(grid_, &QListView::doubleClicked, this, choose);
    auto* enter = new QShortcut(grid_);
    enter->setKeys({QKeySequence(Qt::Key_Return), QKeySequence(Qt::Key_Enter)});
    enter->setContext(Qt::WidgetShortcut);
    connect(enter, &QShortcut::activated, this, [this, choose] { choose(grid_->currentIndex()); });
    connect(recent_, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
        if (!item) return;
        const QStringList parts = item->data(Qt::UserRole).toString().split(QLatin1Char('\t'));
        const auto alternate = readAlternate(parts.value(1));
        emit glyphChosen(parts[0], !parts.value(2).isEmpty() ? GlyphSource{alternate, parts[2], parts.value(3), true}
                                                             : GlyphSource{{}, family_->currentFont().family(), style_->currentText()});
    });
    fillStyles();
    resizeCells();
}

void GlyphsPanel::setFontFamily(const QString& family, const QString& style)
{
    if (family.isEmpty() || held_) return;
    // Une seule lecture de la police, son style compris
    bool changed = false;
    if (family_->currentFont().family() != family) {
        const QSignalBlocker b(family_);
        const QString before = family_->currentFont().family();
        family_->setCurrentFont(QFont(family));
        changed = family_->currentFont().family() != before;
        if (changed) fillStyles();
    }
    if (const int at = style_->findText(style); at >= 0 && at != style_->currentIndex()) {
        style_->setCurrentIndex(at);
        changed = true;
    }
    if (changed) fill();
}

void GlyphsPanel::setEditing(bool on)
{
    editing_ = on;
    if (!on) held_ = false;
}

void GlyphsPanel::setSelection(const QString& ch)
{
    if (ch == selected_) return;
    selected_ = ch;
    if (category_->currentIndex() == kForSelection) fill();
}

void GlyphsPanel::showEvent(QShowEvent* e)
{
    QWidget::showEvent(e);
    if (stale_) fill();
}

void GlyphsPanel::fillStyles()
{
    const QSignalBlocker b(style_);
    style_->clear();
    const QStringList styles = QFontDatabase::styles(family_->currentFont().family());
    style_->addItems(styles);
    // Style normal de la famille d'abord, comme Photoshop
    for (const char* normal : {"Regular", "Book", "Normal", "Roman", "Medium"})
        if (styles.contains(QLatin1String(normal))) {
            style_->setCurrentText(QLatin1String(normal));
            break;
        }
}

QFont GlyphsPanel::cellFont() const { return cellFont(family_->currentFont().family(), style_->currentText()); }

QFont GlyphsPanel::cellFont(const QString& family, const QString& style, int cell) const
{
    QFont f = style.isEmpty() ? QFont(family) : QFontDatabase::font(family, style, 12);
    f.setPixelSize(std::max(8, cell ? cell * 2 / 3 : zoom_->value() * scale_ / 150));
    f.setStyleStrategy(QFont::NoFontMerging); // les caractères de la police seule
    return f;
}

void GlyphsPanel::addRecent(const QString& ch, const GlyphSource& source)
{
    // Un récent garde la police où il a été pris (PhotoCraft #30288) ; ceux d'avant suivent celle du panneau
    const QString entry = !source.family.isEmpty() ? QStringList{ch, written(source.alternate), source.family, source.style}.join(QLatin1Char('\t')) : ch;
    recentList_.removeAll(entry);
    recentList_.prepend(entry);
    while (recentList_.size() > 20) recentList_.removeLast();
    QSettings().setValue(QStringLiteral("glyphs/recent"), recentList_);
    fillRecent();
}

void GlyphsPanel::setUnicodeOrder(bool on)
{
    if (unicodeOrder_ == on) return;
    unicodeOrder_ = on;
    fill();
}

void GlyphsPanel::fillMenu(QMenu& menu)
{
    auto* order = new QActionGroup(&menu);
    for (const bool unicode : {false, true}) {
        QAction* a = menu.addAction(unicode ? tr("Trier les glyphes par Unicode") : tr("Trier les glyphes par GID/CID"), this,
                                    [this, unicode] { setUnicodeOrder(unicode); });
        a->setCheckable(true);
        a->setChecked(unicodeOrder_ == unicode);
        order->addAction(a);
    }
    menu.addSeparator();
    menu.addAction(tr("Effacer les glyphes récents"), this, [this] {
        recentList_.clear();
        QSettings().remove(QStringLiteral("glyphs/recent"));
        fillRecent();
    })->setEnabled(!recentList_.isEmpty());
}

void GlyphsPanel::fillRecent()
{
    // Un double-clic sur un récent : la liste est refaite après la fin du signal
    QTimer::singleShot(0, this, [this] {
        // Des cases à la taille de départ : le curseur ne règle que la grille, et la rangée ne coupe rien (PhotoCraft #30333)
        const QSize cell(kCell, kCell);
        recent_->clear();
        for (const QString& s : recentList_) {
            const QStringList parts = s.split(QLatin1Char('\t'));
            const QList<uint> u = parts[0].toUcs4();
            if (u.isEmpty()) continue;
            const auto alternate = readAlternate(parts.value(1));
            auto* it = new QListWidgetItem(parts[0], recent_);
            it->setData(Qt::UserRole, s);
            it->setFont(!parts.value(2).isEmpty() ? withAlternate(cellFont(parts.value(2), parts.value(3), kCell), alternate) : cellFont(family_->currentFont().family(), style_->currentText(), kCell));
            it->setTextAlignment(Qt::AlignCenter);
            it->setSizeHint(cell);
            it->setToolTip(codeOf(u.front(), alternate));
        }
    });
}

void GlyphsPanel::resizeCells()
{
    grid_->setGridSize(QSize(zoom_->value(), zoom_->value()));
    model_->setFont(cellFont());
    fillRecent();
    scaleGlyphs(0);
}

void GlyphsPanel::scaleGlyphs(int step)
{
    if (const int scale = std::clamp(scale_ + step, 50, 150); scale != scale_) {
        scale_ = scale;
        QSettings().setValue(QStringLiteral("glyphs/scale"), scale_);
        model_->setFont(cellFont());
    }
    shrink_->setEnabled(scale_ > 50 && zoom_->value() > zoom_->minimum()); // la plus petite case n'a plus rien à réduire
    grow_->setEnabled(scale_ < 150);
}

void GlyphsPanel::fill()
{
    stale_ = !isVisible();
    if (stale_) return;
    fillRecent();
    const QFont font = cellFont();
    const QRawFont raw = QRawFont::fromFont(font);
    const int category = category_->currentIndex();
    std::vector<FontGlyph> glyphs;
    if (category != kForSelection) glyphs = fontGlyphs(raw, [category](char32_t u) { return inCategory(u, category); }, category == 0);
    else if (const QList<uint> u = selected_.toUcs4(); u.size() == 1 && raw.supportsCharacter(u.front())) {
        glyphs = characterAlternates(raw, u.front());
        glyphs.insert(glyphs.begin(), FontGlyph{u.front()});
    }
    if (category != kForSelection && !unicodeOrder_) sortByGlyphId(glyphs);
    model_->setGlyphs(std::move(glyphs), font);
}
