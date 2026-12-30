#include "homescreen.h"
#include "appfolders.h"

#include "core/colormanage.h"
#include "core/psd/psd.h"
#include "i18n.h"
#include "icons.h"
#include "imageio.h"
#include "session.h"

#include <QBuffer>
#include <QCollator>
#include <QComboBox>
#include <QDataStream>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QHeaderView>
#include <QImageReader>
#include <QKeyEvent>
#include <QLabel>
#include <QListView>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPromise>
#include <QSaveFile>
#include <QScrollArea>
#include <QSet>
#include <QSettings>
#include <QShortcut>
#include <QStandardItemModel>
#include <QStandardPaths>
#include <QStyledItemDelegate>
#include <QThreadPool>
#include <QToolButton>
#include <QTreeView>
#include <QVBoxLayout>

#include <algorithm>

namespace {
enum Role { Path = Qt::UserRole + 1, Order, NameOrder, Created };
constexpr int kCardWidth = 196, kPicture = 120, kSide = imageio::kPreviewSide;
constexpr qint64 kMaxFile = 64LL << 20;

// La vue en grille et le tableau ont les mêmes lignes, même quand les vignettes arrivent après un tri.
class Cards : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem& o, const QModelIndex&) const override
    {
        return {kCardWidth, kPicture + 2 * o.fontMetrics.height() + 38};
    }

    static QRect removeRect(const QRect& r) { return {r.right() - 34, r.top() + 10, 24, 24}; }

    void paint(QPainter* p, const QStyleOptionViewItem& o, const QModelIndex& idx) const override
    {
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        const bool hot = o.state & QStyle::State_MouseOver;
        const bool focus = o.state & (QStyle::State_Selected | QStyle::State_HasFocus);
        const QRect card = o.rect.adjusted(1, 1, -5, -5);
        p->setPen(focus ? QPen(QColor(55, 142, 240), 1.5) : Qt::NoPen);
        p->setBrush(hot ? QColor(65, 65, 65) : QColor(51, 51, 51));
        p->drawRoundedRect(card, 6, 6);
        const QRect picture(card.left() + 5, card.top() + 5, card.width() - 10, kPicture);
        p->setPen(Qt::NoPen);
        p->setBrush(QColor(31, 31, 31));
        p->drawRoundedRect(picture, 4, 4);
        const QPixmap pm = idx.data(Qt::DecorationRole).value<QPixmap>();
        if (pm.isNull()) {
            icons::get(QStringLiteral("file")).paint(p, picture, Qt::AlignCenter);
        } else {
            const QSize size = pm.size().scaled(picture.size(), Qt::KeepAspectRatio).boundedTo(pm.size());
            QRect to({}, size);
            to.moveCenter(picture.center());
            p->setRenderHint(QPainter::SmoothPixmapTransform);
            p->drawPixmap(to, pm);
        }
        const QString type = idx.siblingAtColumn(1).data().toString();
        if (!type.isEmpty()) {
            QFont f = o.font;
            f.setPixelSize(11);
            f.setWeight(QFont::DemiBold);
            p->setFont(f);
            const int width = std::min(p->fontMetrics().horizontalAdvance(type) + 12, picture.width() - 12);
            const QRect badge(picture.left() + 6, picture.bottom() - 25, width, 19);
            p->setBrush(QColor(20, 20, 20, 213));
            p->drawRoundedRect(badge, 3, 3);
            p->setPen(Qt::white);
            p->drawText(badge, Qt::AlignCenter, p->fontMetrics().elidedText(type, Qt::ElideRight, width - 6));
        }
        if (hot || focus) {
            const QRect close = removeRect(o.rect);
            p->setPen(Qt::NoPen);
            p->setBrush(QColor(20, 20, 20, 218));
            p->drawEllipse(close);
            icons::get(QStringLiteral("x")).paint(p, close.adjusted(5, 5, -5, -5));
        }
        p->setFont(o.font);
        p->setPen(QColor(238, 238, 238));
        const QRect name(card.left() + 11, picture.bottom() + 9, card.width() - 22, o.fontMetrics.height());
        p->drawText(name, Qt::AlignVCenter, o.fontMetrics.elidedText(idx.data().toString(), Qt::ElideMiddle, name.width()));
        p->setPen(QColor(180, 180, 180));
        p->drawText(name.translated(0, name.height() + 3), Qt::AlignVCenter, idx.siblingAtColumn(2).data().toString());
        p->restore();
    }
};

// Une vignette de la grille reste disponible à sa résolution d'origine dans le modèle.
// Dans la liste, Qt prendrait sa taille en pixels pour la hauteur de toutes les lignes.
class Rows : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem& o, const QModelIndex& idx) const override
    {
        return {QStyledItemDelegate::sizeHint(o, idx).width(), std::max(52, o.fontMetrics.height() + 16)};
    }

    void initStyleOption(QStyleOptionViewItem* o, const QModelIndex& idx) const override
    {
        QStyledItemDelegate::initStyleOption(o, idx);
        o->decorationSize = idx.column() == 4 ? QSize(16, 16) : QSize(48, 36);
    }
};

QImage readPicture(QIODevice& device)
{
    if (QImageReader::imageFormat(&device).startsWith("svg")) {
        const QByteArray bytes = device.readAll();
        QString why;
        return imageio::svgTrap(bytes).isEmpty() ? imageio::svgImage(bytes, why, [](QSize own) { return std::max(own.width(), own.height()) > kSide ? own.scaled(kSide, kSide, Qt::KeepAspectRatio).expandedTo({1, 1}) : QSize(); }, {}, 20) : QImage();
    }
    QImageReader reader(&device);
    reader.setAutoTransform(true);
    const QSize size = reader.size();
    if (size.isEmpty() || size.width() > 16384 || size.height() > 16384) return {};
    if (qint64(size.width()) * size.height() > 16777216 && !reader.supportsOption(QImageIOHandler::ScaledSize)) return {};
    if (std::max(size.width(), size.height()) > kSide) reader.setScaledSize(size.scaled(kSide, kSide, Qt::KeepAspectRatio).expandedTo({1, 1}));
    return reader.read();
}

// Dans un PSD ou PSB, chercher le JPEG des ressources 1036/1033 sans charger les calques.
QImage psdJpeg(QFile& file)
{
    QDataStream in(&file);
    if (!file.seek(26)) return {};
    quint32 colorBytes = 0, resources = 0;
    in >> colorBytes;
    if (colorBytes > (16u << 20) || !file.seek(30LL + colorBytes)) return {};
    in >> resources;
    const qint64 end = file.pos() + resources;
    if (end > file.size() || resources > 32 * 1024 * 1024) return {};
    while (file.pos() + 12 <= end && file.read(4) == "8BIM") {
        quint16 id;
        quint8 name;
        quint32 length;
        in >> id >> name;
        if (!file.seek(file.pos() + (name | 1))) return {}; // nom Pascal, complété à une taille paire
        in >> length;
        if (in.status() != QDataStream::Ok || file.pos() + length > end) return {};
        const qint64 next = file.pos() + length + (length & 1);
        if ((id == 1036 || id == 1033) && length > 28 && length < 4 * 1024 * 1024) {
            QBuffer jpeg;
            jpeg.setData(file.read(length).mid(28));
            jpeg.open(QIODevice::ReadOnly);
            if (QImage image = readPicture(jpeg); !image.isNull()) return image;
        }
        if (!file.seek(next)) return {};
    }
    return {};
}

std::span<const uint8_t> bytesOf(const QByteArray& data)
{
    return {reinterpret_cast<const uint8_t*>(data.constData()), static_cast<size_t>(data.size())};
}

QImage psdPreview(QFile& file, const QByteArray& header)
{
    if (!img::isPsd(bytesOf(header))) return {};
    if (QImage image = psdJpeg(file); !image.isNull()) return image;
    const qint64 size = file.size();
    if (!img::psdPreviewFits(bytesOf(header), size) || !file.seek(0)) return {};
    const QByteArray data = file.read(size);
    if (data.size() != size) return {};
    const auto doc = img::readPsdPreview(bytesOf(data));
    return doc ? imageio::filePreview(*doc) : QImage();
}

// Bloc THMB juste après HEAD. La taille du fichier et le nombre de calques n'interviennent pas ici.
QImage nativePng(QFile& file, QDataStream& in, quint64 headSize)
{
    if (headSize < 24 || headSize > quint64(file.size() - 24) || !file.seek(24 + headSize) || file.read(4) != "THMB") return {};
    quint64 size = 0;
    in >> size;
    if (in.status() != QDataStream::Ok || !size || size > (1u << 20) || size > quint64(file.size() - file.pos())) return {};
    const QByteArray data = file.read(size);
    if (!data.startsWith("\x89PNG\r\n\x1a\n")) return {};
    QBuffer png;
    png.setData(data);
    png.open(QIODevice::ReadOnly);
    QImageReader reader(&png, "PNG");
    const QSize dimensions = reader.size();
    if (dimensions.isEmpty() || dimensions.width() > kSide || dimensions.height() > kSide) return {};
    return reader.read();
}

QImage diskPreview(const QFileInfo& info)
{
    QFile file(info.filePath());
    if (!info.isFile() || !file.open(QIODevice::ReadOnly)) return {};
    const QByteArray header = file.peek(36);
    if (header.startsWith("8BPS")) return psdPreview(file, header);
    if (!header.startsWith(QByteArrayView("IMAGINE\0", 8))) return info.size() <= kMaxFile ? readPicture(file) : QImage();

    if (header.size() < 36 || header.mid(12, 4) != "HEAD" || !file.seek(16)) return {};
    QDataStream in(&file);
    in.setByteOrder(QDataStream::LittleEndian);
    quint64 headSize;
    quint32 width, height, layers;
    in >> headSize >> width >> height >> layers;
    if (in.status() != QDataStream::Ok || !width || !height) return {};
    if (QImage image = nativePng(file, in, headSize); !image.isNull()) return image;

    // Ancien document ou vignette absente ou illisible. Limiter le coût de la fusion à l'accueil.
    const quint64 pixels = quint64(width) * height;
    if (info.size() > kMaxFile || pixels > 16777216 || pixels * layers > 33554432) return {};
    img::Document doc;
    QString error;
    if (!Session::readNative(info.filePath(), doc, error)) return {};
    return imageio::filePreview(doc);
}

// Vignettes gardées d'un démarrage à l'autre, pour ne pas décoder toutes les photos à chaque fois : un petit fichier par
// chemin, avec la date et la taille du fichier dont elle vient (PhotoCraft #33476)
constexpr quint32 kStoredMark = 0x494d4756;

QString storedFolder() { return appfolders::writable(QStandardPaths::CacheLocation) + QStringLiteral("/recents"); }

QString storedName(const QString& path)
{
    quint64 hash = 0xcbf29ce484222325; // FNV-1a
    for (const char c : path.toUtf8()) hash = (hash ^ static_cast<uchar>(c)) * 0x100000001b3;
    return QString::number(hash, 16).rightJustified(16, QLatin1Char('0'));
}

QImage storedPreview(const QFileInfo& info)
{
    QFile file(storedFolder() + QLatin1Char('/') + storedName(info.filePath()));
    if (!file.open(QIODevice::ReadOnly) || file.size() > (1 << 20)) return {};
    QDataStream in(&file);
    quint32 mark = 0;
    QString path;
    qint64 time = 0, size = 0;
    QByteArray png;
    in >> mark;
    if (mark != kStoredMark) return {};
    in >> path >> time >> size >> png;
    if (in.status() != QDataStream::Ok || path != info.filePath() || time != info.lastModified().toMSecsSinceEpoch() || size != info.size()) return {};
    QBuffer data(&png);
    data.open(QIODevice::ReadOnly);
    QImageReader reader(&data, "PNG");
    const QSize side = reader.size();
    return side.isEmpty() || side.width() > kSide || side.height() > kSide ? QImage() : reader.read();
}

// Sans image, celle d'avant part aussi. Ce qui ne peut pas être écrit sera décodé de nouveau.
void storePreview(const QFileInfo& info, const QImage& image)
{
    constexpr QFile::Permissions mine = QFile::ReadOwner | QFile::WriteOwner;
    const QString folder = storedFolder(), name = folder + QLatin1Char('/') + storedName(info.filePath());
    if (image.isNull()) {
        QFile::remove(name);
        return;
    }
    if (!QDir().mkpath(folder)) return;
    QFile::setPermissions(folder, mine | QFile::ExeOwner);
    QByteArray png;
    QBuffer data(&png);
    data.open(QIODevice::WriteOnly);
    if (!image.save(&data, "PNG")) return;
    QSaveFile file(name);
    if (!file.open(QIODevice::WriteOnly)) return;
    file.setPermissions(mine);
    QDataStream out(&file);
    out << kStoredMark << info.filePath() << info.lastModified().toMSecsSinceEpoch() << info.size() << png;
    if (out.status() == QDataStream::Ok) file.commit();
}

struct Preview {
    QImage image;
    qint64 size = -1;
    QDateTime created;
};

QString lastOpened(qint64 when)
{
    if (!when) return QStringLiteral("—");
    const qint64 seconds = QDateTime::currentSecsSinceEpoch() - when;
    if (seconds < 60) return HomeScreen::tr("À l'instant");
    if (seconds < 3600) return HomeScreen::tr("Il y a %1 min").arg(seconds / 60);
    if (seconds < 86400) return HomeScreen::tr("Il y a %1 h").arg(seconds / 3600);
    return QLocale().toString(QDateTime::fromSecsSinceEpoch(when).date(), QLocale::ShortFormat);
}

QFrame* divider()
{
    auto* line = new QFrame;
    line->setFixedHeight(1);
    line->setStyleSheet(QStringLiteral("background: #474747;"));
    return line;
}

// Comme un bouton Ouvrir, avec une grande cible centrale qui se réduit avec la fenêtre.
class DropButton : public QToolButton {
public:
    QSize sizeHint() const override { return {540, 200}; }
    QSize minimumSizeHint() const override { return {280, 130}; }
};

QToolButton* button(const char* name, const char* icon, const QString& text)
{
    auto* b = new QToolButton;
    b->setObjectName(QLatin1String(name));
    b->setIcon(icons::get(QLatin1String(icon)));
    b->setIconSize({18, 18});
    b->setText(text);
    b->setAccessibleName(text);
    b->setCursor(Qt::PointingHandCursor);
    b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    return b;
}
} // namespace

HomeScreen::HomeScreen(QWidget* parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("homeScreen"));
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_StyledBackground);
    setStyleSheet(QStringLiteral(
        "#homeScreen { background: #282828; }"
        "QLabel { color: #dedede; }"
        "QToolButton { background: transparent; color: #c8c8c8; border: 1px solid transparent; border-radius: 5px; padding: 8px; }"
        "QToolButton:hover { background: #3b3b3b; color: white; }"
        "QToolButton:focus { border: 1px solid #65adff; }"
        "QToolButton:checked { background: #414141; color: white; }"
        "#homeNew, #homeOpen { padding: 9px; font-weight: 600; color: white; }"
        "#homeNew { background: #126bd1; } #homeNew:hover { background: #217de5; }"
        "#homeOpen { border: 1px solid #868686; } #homeOpen:focus { border-color: #65adff; }"
        "#homeLink { border-left: 3px solid #378ef0; background: #383838; color: white; }"
        "#homeDrop { background: #303030; border: 1px dashed #737373; border-radius: 10px; }"
        "#homeDrop:hover, #homeDrop:focus { border-color: #65adff; background: #303944; color: white; }"
        "#homeGrid, #homeList { background: transparent; color: #dedede; border: none; outline: none; }"
        "#homeList::item { padding: 5px; border-bottom: 1px solid #3a3a3a; }"
        "#homeList::item:hover, #homeList::item:selected { background: #414141; }"
        "QHeaderView::section { color: #bdbdbd; background: #323232; border: none; padding: 8px; }"));

    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(40, 44, 40, 40);
    layout->setSpacing(44);
    auto* side = new QWidget;
    auto* rail = new QVBoxLayout(side);
    rail->setContentsMargins(0, 4, 0, 0);
    rail->setSpacing(10);
    auto* create = button("homeNew", "file-plus", tr("Nouveau…"));
    auto* open = button("homeOpen", "folder-open", tr("Ouvrir…"));
    connect(create, &QToolButton::clicked, this, &HomeScreen::newRequested);
    connect(open, &QToolButton::clicked, this, &HomeScreen::openRequested);
    rail->addWidget(create);
    rail->addWidget(open);
    rail->addSpacing(8);
    rail->addWidget(divider());
    rail->addSpacing(8);
    home_ = button("homeLink", "house", tr("Accueil"));
    rail->addWidget(home_);
    const QString site = QStringLiteral("https://antidote1911.github.io/imagine/") + (i18n::english() ? QString() : QStringLiteral("fr/"));
    const auto link = [this, rail](const char* name, const char* icon, const QString& text, const QString& url) {
        auto* b = button(name, icon, text);
        b->setToolTip(url);
        connect(b, &QToolButton::clicked, this, [url] { QDesktopServices::openUrl(QUrl(url)); });
        rail->addWidget(b);
    };
    link("homeLearn", "sparkles", tr("Apprendre"), site + QStringLiteral("features.html"));
    rail->addStretch();
    rail->addWidget(divider());
    link("homeWebsite", "globe", tr("Site web"), site);
    link("homeGithub", "code-xml", QStringLiteral("GitHub"), QStringLiteral("https://github.com/Antidote1911/imagine"));
    auto* navigation = new QScrollArea;
    navigation->setFrameShape(QFrame::NoFrame);
    navigation->setWidgetResizable(true);
    navigation->setWidget(side);
    navigation->setFixedWidth(180);
    navigation->setStyleSheet(QStringLiteral("QScrollArea, QScrollArea > QWidget > QWidget { background: transparent; }"));
    layout->addWidget(navigation);

    auto* body = new QVBoxLayout;
    layout->addLayout(body, 1);
    body->setSpacing(16);
    auto* heading = new QHBoxLayout;
    auto* logo = new QLabel;
    logo->setPixmap(QIcon(QStringLiteral(":/app/imagine-128.png")).pixmap(46, 46));
    heading->addWidget(logo);
    auto* title = new QLabel(QStringLiteral("Imagine"));
    title->setStyleSheet(QStringLiteral("color: #f2f2f2; font-size: 26px; font-weight: 600;"));
    heading->addWidget(title);
    heading->addStretch();
    auto* back = button("homeBack", "arrow-left", tr("Retour à l'éditeur"));
    back->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    back->setToolTip(tr("Retour à l'éditeur (Échap)"));
    connect(back, &QToolButton::clicked, this, &HomeScreen::returnRequested);
    connect(new QShortcut(QKeySequence(Qt::Key_Escape), this), &QShortcut::activated, this, &HomeScreen::returnRequested);
    connect(home_, &QToolButton::clicked, this, &HomeScreen::returnRequested);
    heading->addWidget(back);
    body->addLayout(heading);
    body->addWidget(divider());

    controls_ = new QWidget;
    auto* controls = new QHBoxLayout(controls_);
    controls->setContentsMargins(0, 0, 0, 0);
    auto* recent = new QLabel(tr("Fichiers récents"));
    recent->setStyleSheet(QStringLiteral("font-size: 18px; font-weight: 600;"));
    controls->addWidget(recent);
    controls->addStretch();
    gridButton_ = button("homeGridButton", "layout-grid", tr("Grille"));
    listButton_ = button("homeListButton", "list", tr("Liste"));
    for (auto* b : {gridButton_, listButton_}) {
        b->setToolButtonStyle(Qt::ToolButtonIconOnly);
        b->setToolTip(b->text());
        b->setFixedSize(32, 32);
        b->setCheckable(true);
        controls->addWidget(b);
        connect(b, &QToolButton::clicked, this, [this, b] {
            setListMode(b == listButton_);
            QSettings().setValue(QStringLiteral("home/list"), b == listButton_);
        });
    }
    controls->addSpacing(10);
    sort_ = new QComboBox;
    sort_->setObjectName(QStringLiteral("homeSort"));
    sort_->setAccessibleName(tr("Trier par"));
    sort_->setToolTip(sort_->accessibleName());
    sort_->addItems({tr("Dernière ouverture"), tr("Nom"), tr("Date de création")});
    sort_->setCurrentIndex(std::clamp(QSettings().value(QStringLiteral("home/sort")).toInt(), 0, 2));
    connect(sort_, &QComboBox::currentIndexChanged, this, [this](int sort) {
        QSettings().setValue(QStringLiteral("home/sort"), sort);
        sortRecent();
    });
    controls->addWidget(sort_);
    body->addWidget(controls_);

    drop_ = new DropButton;
    drop_->setObjectName(QStringLiteral("homeDrop"));
    drop_->setCursor(Qt::PointingHandCursor);
    auto* hint = new QVBoxLayout(drop_);
    hint->setSpacing(6);
    hint->addStretch();
    auto* image = new QLabel;
    image->setPixmap(icons::pixmap(QStringLiteral("image"), 40, QColor(172, 190, 211)));
    auto* prompt = new QLabel(tr("Déposez une image ici"));
    prompt->setStyleSheet(QStringLiteral("font-size: 17px; font-weight: 600; color: #efefef;"));
    auto* browse = new QLabel(tr("ou cliquez pour choisir un fichier"));
    browse->setStyleSheet(QStringLiteral("color: #bdbdbd;"));
    drop_->setAccessibleName(prompt->text() + QLatin1Char(' ') + browse->text());
    for (QLabel* label : {image, prompt, browse}) {
        label->setAttribute(Qt::WA_TransparentForMouseEvents);
        hint->addWidget(label, 0, Qt::AlignCenter);
    }
    hint->addStretch();
    connect(drop_, &QToolButton::clicked, this, &HomeScreen::openRequested);
    body->addWidget(drop_, 1, Qt::AlignCenter);

    files_ = new QStandardItemModel(this);
    files_->setHorizontalHeaderLabels({tr("Nom"), tr("Type"), tr("Dernière ouverture"), tr("Taille"), QString()});
    grid_ = new QListView;
    grid_->setObjectName(QStringLiteral("homeGrid"));
    grid_->setViewMode(QListView::IconMode);
    grid_->setMovement(QListView::Static);
    grid_->setResizeMode(QListView::Adjust);
    grid_->setUniformItemSizes(true);
    grid_->setItemDelegate(new Cards(grid_));
    list_ = new QTreeView;
    list_->setObjectName(QStringLiteral("homeList"));
    list_->setRootIsDecorated(false);
    list_->setUniformRowHeights(true);
    list_->setItemDelegate(new Rows(list_));
    for (QAbstractItemView* view : {static_cast<QAbstractItemView*>(grid_), static_cast<QAbstractItemView*>(list_)}) {
        view->setModel(files_);
        view->setAccessibleName(recent->text());
        view->setEditTriggers(QAbstractItemView::NoEditTriggers);
        view->setSelectionMode(QAbstractItemView::SingleSelection);
        view->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        view->setMouseTracking(true);
        view->setContextMenuPolicy(Qt::CustomContextMenu);
        view->installEventFilter(this);
        view->viewport()->installEventFilter(this);
        connect(view, &QAbstractItemView::customContextMenuRequested, this, [this, view](QPoint pos) { recentMenu(view, pos); });
        connect(view, &QAbstractItemView::clicked, this, [this](const QModelIndex& idx) {
            const QString path = idx.siblingAtColumn(0).data(Path).toString();
            if (idx.column() == 4) emit removeRecent(path);
            else emit openRecent(path);
        });
        body->addWidget(view, 1);
    }
    list_->header()->setStretchLastSection(false);
    list_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    list_->header()->setSectionResizeMode(4, QHeaderView::Fixed);
    list_->setColumnWidth(1, 100);
    list_->setColumnWidth(2, 190);
    list_->setColumnWidth(3, 110);
    list_->setColumnWidth(4, 42);
    setListMode(QSettings().value(QStringLiteral("home/list")).toBool());
}

void HomeScreen::setHasDocument(bool hasDocument)
{
    home_->setEnabled(hasDocument);
    home_->setCursor(hasDocument ? Qt::PointingHandCursor : Qt::ArrowCursor);
    home_->setToolTip(hasDocument ? tr("Retour à l'éditeur (Échap)") : QString());
}

void HomeScreen::setListMode(bool list)
{
    listButton_->setChecked(list);
    gridButton_->setChecked(!list);
    const bool empty = files_->rowCount() == 0;
    drop_->setVisible(empty);
    controls_->setVisible(!empty);
    grid_->setVisible(!empty && !list);
    list_->setVisible(!empty && list);
}

void HomeScreen::sortRecent()
{
    const int sort = sort_->currentIndex();
    files_->setSortRole(sort == 1 ? NameOrder : sort == 2 ? Created : Order);
    files_->sort(0, sort == 2 ? Qt::DescendingOrder : Qt::AscendingOrder);
}

void HomeScreen::keepStored(const QStringList& paths)
{
    QDir folder(storedFolder());
    if (!folder.exists()) return;
    QSet<QString> names;
    for (const QString& path : paths) names.insert(storedName(path));
    for (const QString& name : folder.entryList(QDir::Files | QDir::Hidden))
        if (!names.contains(name)) folder.remove(name);
}

void HomeScreen::setRecent(const QStringList& paths, const QVariantMap& opened, const QHash<QString, QImage>& previews)
{
    stopPreviews();
    files_->removeRows(0, files_->rowCount());
    QCollator collator;
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    collator.setNumericMode(true);
    QStringList names = paths;
    std::ranges::stable_sort(names, [&](const QString& a, const QString& b) {
        return collator.compare(QFileInfo(a).fileName(), QFileInfo(b).fileName()) < 0;
    });
    QList<QPersistentModelIndex> rows;
    for (const QString& path : paths) {
        const QFileInfo file(path);
        auto* name = new QStandardItem(file.completeBaseName().isEmpty() ? file.fileName() : file.completeBaseName());
        name->setData(path, Path);
        name->setData(files_->rowCount(), Order);
        name->setData(names.indexOf(path), NameOrder);
        name->setToolTip(QDir::toNativeSeparators(path));
        if (previews.contains(path)) name->setData(QPixmap::fromImage(previews.value(path)), Qt::DecorationRole);
        auto* remove = new QStandardItem(icons::get(QStringLiteral("x")), QString());
        remove->setToolTip(tr("Supprimer de la liste des fichiers récents"));
        remove->setAccessibleText(remove->toolTip());
        files_->appendRow({name, new QStandardItem(file.suffix().toUpper()), new QStandardItem(lastOpened(opened.value(path).toLongLong())),
                           new QStandardItem(QStringLiteral("—")), remove});
        rows.append(name->index());
    }
    setListMode(listButton_->isChecked());
    if (paths.isEmpty()) return;
    sortRecent();

    // Un seul décodage à la fois, sans accès à la fenêtre depuis le travailleur. Les lignes suivent le tri.
    auto* watcher = new QFutureWatcher<Preview>(this);
    previews_ = watcher;
    connect(watcher, &QFutureWatcher<Preview>::resultReadyAt, this, [this, watcher, rows](int i) {
        const auto result = watcher->resultAt(i);
        const QModelIndex idx = rows[i];
        if (!result.image.isNull()) files_->setData(idx, QPixmap::fromImage(result.image), Qt::DecorationRole);
        if (result.size >= 0) files_->setData(idx.siblingAtColumn(3), QLocale().formattedDataSize(result.size));
        files_->setData(idx, result.created, Created);
    });
    connect(watcher, &QFutureWatcher<Preview>::finished, this, [this, watcher] {
        if (sort_->currentIndex() == 2) sortRecent();
        previews_ = nullptr;
        watcher->deleteLater();
    });
    auto job = std::make_shared<QPromise<Preview>>();
    watcher->setFuture(job->future());
    QThreadPool::globalInstance()->start(img::withColorSettings([job, paths, previews] {
        job->start();
        for (const QString& path : paths) {
            if (job->isCanceled()) break;
            const QFileInfo file(path);
            Preview result;
            if (file.isFile()) {
                result.size = file.size();
                result.created = file.birthTime();
                if (!previews.contains(path) && (result.image = storedPreview(file)).isNull()) {
                    result.image = diskPreview(file);
                    storePreview(file, result.image);
                }
            }
            job->addResult(std::move(result));
        }
        job->finish();
    }));
}

void HomeScreen::stopPreviews()
{
    if (!previews_) return;
    previews_->cancel();
    delete previews_;
    previews_ = nullptr;
}

void HomeScreen::showEvent(QShowEvent* e)
{
    QWidget::showEvent(e);
    emit shown();
}

void HomeScreen::hideEvent(QHideEvent* e)
{
    stopPreviews();
    QWidget::hideEvent(e);
}

void HomeScreen::mouseDoubleClickEvent(QMouseEvent* e)
{
    if (e->button() == Qt::LeftButton) emit openRequested();
    else QWidget::mouseDoubleClickEvent(e);
}

bool HomeScreen::eventFilter(QObject* object, QEvent* e)
{
    auto* view = object == grid_ || object == grid_->viewport() ? static_cast<QAbstractItemView*>(grid_) : list_;
    if (e->type() == QEvent::ShortcutOverride || e->type() == QEvent::KeyPress) {
        auto* key = static_cast<QKeyEvent*>(e);
        const int k = key->key();
        if (key->modifiers() == Qt::NoModifier && (k == Qt::Key_Delete || k == Qt::Key_Return || k == Qt::Key_Enter || k == Qt::Key_Space)) {
            key->accept();
            if (e->type() == QEvent::KeyPress && view->currentIndex().isValid() && !key->isAutoRepeat()) {
                const QString path = view->currentIndex().siblingAtColumn(0).data(Path).toString();
                if (k == Qt::Key_Delete) emit removeRecent(path);
                else emit openRecent(path);
            }
            return true;
        }
    }
    if (object == grid_->viewport() && e->type() == QEvent::MouseButtonPress) {
        auto* m = static_cast<QMouseEvent*>(e);
        const auto idx = grid_->indexAt(m->pos());
        if (m->button() == Qt::LeftButton && idx.isValid() && Cards::removeRect(grid_->visualRect(idx)).contains(m->pos())) {
            emit removeRecent(idx.data(Path).toString());
            return true;
        }
    }
    return false;
}

void HomeScreen::recentMenu(QAbstractItemView* view, QPoint pos)
{
    const QModelIndex idx = view->indexAt(pos);
    if (!idx.isValid()) return;
    const QString path = idx.siblingAtColumn(0).data(Path).toString();
    QMenu menu(this);
    menu.addAction(tr("Ouvrir"), this, [this, path] { emit openRecent(path); });
    menu.addAction(tr("Afficher dans le dossier"), this, [path] { QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath())); });
    menu.addSeparator();
    menu.addAction(tr("Supprimer de la liste des fichiers récents"), this, [this, path] { emit removeRecent(path); });
    menu.addAction(tr("Effacer la liste des fichiers récents"), this, &HomeScreen::clearRecent);
    menu.exec(view->viewport()->mapToGlobal(pos));
}
