#include "glyphspanel.h"

#include "icons.h"

#include <QComboBox>
#include <QFontComboBox>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QRawFont>
#include <QSettings>
#include <QSlider>
#include <QStandardItemModel>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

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

} // namespace

GlyphsPanel::GlyphsPanel(QWidget* parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("glyphsPanel"));
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(8, 8, 8, 8);
    root->setSpacing(6);
    family_ = new QFontComboBox;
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
    if (auto* model = qobject_cast<QStandardItemModel*>(category_->model())) model->item(1)->setEnabled(false); // pas encore fait
    showRow->addWidget(category_, 1);
    root->addLayout(showRow);
    grid_ = new QListWidget;
    grid_->setObjectName(QStringLiteral("glyphsGrid"));
    grid_->setViewMode(QListView::IconMode);
    grid_->setMovement(QListView::Static);
    grid_->setResizeMode(QListView::Adjust);
    grid_->setUniformItemSizes(true);
    grid_->setSpacing(0);
    root->addWidget(grid_, 1);
    // Bas du panneau, comme Photoshop : police, style et taille des cases
    auto* bottom = new QHBoxLayout;
    bottom->addWidget(family_, 3);
    bottom->addWidget(style_, 2);
    auto* smaller = new QToolButton;
    smaller->setIcon(icons::get(QStringLiteral("zoom-out")));
    smaller->setToolTip(tr("Réduire la taille d'affichage"));
    smaller->setAutoRaise(true);
    zoom_ = new QSlider(Qt::Horizontal);
    zoom_->setRange(16, 64);
    zoom_->setFixedWidth(90);
    zoom_->setValue(QSettings().value(QStringLiteral("glyphs/size"), 30).toInt());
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
        fill();
    });

    recentList_ = QSettings().value(QStringLiteral("glyphs/recent")).toStringList();
    connect(family_, &QFontComboBox::currentFontChanged, this, [this] {
        fillStyles();
        fill();
    });
    connect(style_, &QComboBox::activated, this, [this] { fill(); });
    connect(category_, &QComboBox::currentIndexChanged, this, [this] { fill(); });
    const auto choose = [this](QListWidgetItem* item) {
        if (item) emit glyphChosen(item->data(Qt::UserRole).toString());
    };
    connect(grid_, &QListWidget::itemDoubleClicked, this, choose);
    connect(recent_, &QListWidget::itemDoubleClicked, this, choose);
    fillStyles();
    fill();
}

void GlyphsPanel::setFontFamily(const QString& family, const QString& style)
{
    if (family.isEmpty()) return;
    if (family_->currentFont().family() != family) family_->setCurrentFont(QFont(family));
    if (!style.isEmpty() && style_->currentText() != style) {
        style_->setCurrentText(style);
        fill();
    }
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

QFont GlyphsPanel::cellFont() const
{
    QFont f = style_->currentText().isEmpty() ? QFont(family_->currentFont().family())
                                              : QFontDatabase::font(family_->currentFont().family(), style_->currentText(), 12);
    f.setPixelSize(std::max(8, zoom_->value() * 2 / 3));
    f.setStyleStrategy(QFont::NoFontMerging); // les caractères de la police seule
    return f;
}

void GlyphsPanel::addRecent(const QString& ch)
{
    recentList_.removeAll(ch);
    recentList_.prepend(ch);
    while (recentList_.size() > 20) recentList_.removeLast();
    QSettings().setValue(QStringLiteral("glyphs/recent"), recentList_);
    fillRecent();
}

namespace {

QListWidgetItem* glyphItem(QListWidget* list, char32_t u, const QFont& font, QSize cell)
{
    const QString ch = QString::fromUcs4(&u, 1);
    auto* it = new QListWidgetItem(ch, list);
    it->setData(Qt::UserRole, ch);
    it->setFont(font);
    it->setTextAlignment(Qt::AlignCenter);
    it->setSizeHint(cell);
    it->setToolTip(QStringLiteral("U+%1").arg(uint(u), 4, 16, QLatin1Char('0')).toUpper());
    return it;
}

} // namespace

void GlyphsPanel::fillRecent()
{
    const QFont font = cellFont();
    const QSize cell(zoom_->value(), zoom_->value());
    // Un double-clic sur un récent : la liste est refaite après la fin du signal
    QTimer::singleShot(0, this, [this, font, cell] {
        recent_->clear();
        for (const QString& s : recentList_) {
            const QList<uint> u = s.toUcs4();
            if (!u.isEmpty()) glyphItem(recent_, u.front(), font, cell);
        }
    });
}

void GlyphsPanel::fill()
{
    const QFont font = cellFont();
    const QSize cell(zoom_->value(), zoom_->value());
    const QRawFont raw = QRawFont::fromFont(font);
    fillRecent();
    grid_->setUpdatesEnabled(false);
    grid_->clear();
    const int category = category_->currentIndex();
    // Caractères de la police : le plan multilingue de base et les pictogrammes
    for (char32_t u = 0x20; u <= 0x1FAFF; ++u) {
        if (u == 0xFFFF) u = 0x1F000;
        if ((u >= 0xD800 && u <= 0xDFFF) || u == 0x7F || (u >= 0x80 && u < 0xA0)) continue;
        if (!inCategory(u, category) || !raw.supportsCharacter(u)) continue;
        glyphItem(grid_, u, font, cell);
    }
    grid_->setUpdatesEnabled(true);
}
