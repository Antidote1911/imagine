#include "saveformats.h"
#include "core/document.h"
#include "core/heiffile.h"
#include "core/imagefile.h"
#include "core/mockup.h"
#include "core/psd/psd.h"
#include "imageio.h"
#include "orafile.h"

#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QGridLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSettings>
#include <QVBoxLayout>

#include <algorithm>
#include <memory>

namespace saveformats {

namespace {

struct Entry {
    const char* id;
    const char* filter;
};

// L'ordre de la liste Enregistrer sous d'Imagine
const Entry kFormats[] = {{"imagine", "Imagine (*.imagine)"},
                          {"psd", QT_TRANSLATE_NOOP("SaveFormats", "Photoshop (*.psd)")},
                          {"psb", QT_TRANSLATE_NOOP("SaveFormats", "Format de document volumineux (*.psb)")},
                          {"png", "PNG (*.png)"},
                          {"jpg", "JPEG (*.jpg *.jpeg)"},
                          {"webp", "WebP (*.webp)"},
                          {"avif", "AVIF (*.avif)"},
                          {"jp2", "JPEG 2000 (*.jp2)"},
                          {"jxl", "JPEG XL (*.jxl)"},
                          {"tif", "TIFF (*.tif *.tiff)"},
                          {"bmp", "BMP (*.bmp)"},
                          {"gif", "GIF (*.gif)"},
                          {"exr", "OpenEXR (*.exr)"},
                          {"hdr", "Radiance HDR (*.hdr)"},
                          // Les petits formats de PhotoCraft (SAVE_FILTERS), par nom
                          {"iff", "Amiga IFF (*.iff)"},
                          {"cin", "Cineon (*.cin)"},
                          {"dds", "DDS (*.dds)"},
                          {"dpx", "DPX (*.dpx)"},
                          {"fits", "FITS (*.fits *.fit)"},
                          {"ico", "ICO (*.ico)"}, // 256 × 256 pixels au plus (PhotoCraft #4357)
                          {"pnm", "Netpbm (*.pnm)"},
                          {"tga", "Targa (*.tga)"},
                          {"pdf", "PDF (*.pdf)"},
                          {"ora", "OpenRaster (*.ora)"}};

QString tr(const char* text) { return QCoreApplication::translate("SaveFormats", text); }

} // namespace

QStringList ids()
{
    QStringList out;
    for (const Entry& e : kFormats)
        if (QLatin1String(e.id) != QLatin1String("avif") || img::canEncodeAvif()) out << QLatin1String(e.id);
    return out;
}

QString filter(const QString& id)
{
    if (id == QLatin1String("avif") && !img::canEncodeAvif()) return {};
    for (const Entry& e : kFormats)
        if (id == QLatin1String(e.id)) return tr(e.filter);
    return {};
}

QString name(const QString& id)
{
    const QString f = filter(id);
    return f.left(f.indexOf(QLatin1String(" (*."))).trimmed();
}

bool required(const QString& id) { return id == QLatin1String("psd") || id == QLatin1String("psb"); }

Orders defaults() { return {ids(), {}}; }

Orders normalized(Orders orders)
{
    QStringList seen;
    const auto keep = [&seen](QStringList& list, bool disabled) {
        QStringList out;
        for (const QString& id : list)
            if (!filter(id).isEmpty() && !seen.contains(id) && !(disabled && required(id))) {
                seen << id;
                out << id;
            }
        list = out;
    };
    keep(orders.enabled, false);
    keep(orders.disabled, true);
    for (const QString& id : ids())
        if (!seen.contains(id)) orders.enabled << id; // formats ajoutés depuis l'enregistrement, ou requis
    return orders;
}

Orders load()
{
    const QSettings s;
    if (!s.contains(QStringLiteral("files/saveFormats/enabled"))) return defaults();
    return normalized({s.value(QStringLiteral("files/saveFormats/enabled")).toStringList(), s.value(QStringLiteral("files/saveFormats/disabled")).toStringList()});
}

void save(const Orders& orders)
{
    QSettings s;
    if (orders == defaults()) {
        s.remove(QStringLiteral("files/saveFormats"));
        return;
    }
    s.setValue(QStringLiteral("files/saveFormats/enabled"), orders.enabled);
    s.setValue(QStringLiteral("files/saveFormats/disabled"), orders.disabled);
}

namespace {

// Les formats à plat qui gardent un document d'un seul calque simple : les listes mesurées par PhotoCraft (flat_keeps), avec les
// nôtres, AVIF et JPEG 2000. Vide : mode et profondeur non mesurés, tous restent
QStringList flatKeeping(const img::PixelFormat& f)
{
    using M = img::ColorMode;
    using S = img::SampleType;
    const auto list = [](const char* names) { return QString::fromLatin1(names).split(QLatin1Char(' ')); };
    if (f.mode == M::Rgb && f.sample == S::U8) return list("avif bmp dds fits gif ico iff jp2 jpg jxl pdf png pnm tga tif webp");
    if (f.mode == M::Rgb && f.sample == S::U16) return list("cin dpx fits iff jp2 jxl pdf png pnm tif");
    if (f.mode == M::Rgb) return list("exr fits hdr jxl pnm tif");
    if (f.mode == M::Bitmap) return list("bmp gif iff pdf png pnm tif");
    if (f.mode == M::Indexed) return list("bmp gif iff pdf png tga tif");
    if (f.sample != S::U8) return {};
    if (f.mode == M::Cmyk) return list("jpg pdf tif");
    if (f.mode == M::Lab) return list("pdf tif");
    if (f.mode == M::Grayscale) return list("bmp fits gif iff jp2 jpg jxl pdf png pnm tga tif");
    return {};
}

// Un calque de pixels seul, sans rien qu'une image aplatie perdrait
bool flat(const img::Document& doc)
{
    if (doc.layerCount() != 1) return false;
    const img::Layer& l = doc.layer(0);
    return l.hasPixels() && !l.group && !l.text && !l.smart && !l.video && l.visible && l.opacity == 255 && l.fillOpacity == 255 && !l.mask && !l.vmask &&
           (!l.style || l.style->items.empty()) && l.blend == img::BlendMode::Normal && l.advanced.isDefault() && !l.clipped;
}

} // namespace

QStringList keeping(const img::Document& doc, const QStringList& ids)
{
    const img::PixelFormat f = doc.color.format;
    const bool psd = !img::hasMockups(doc) && !img::psdFlattensNested(doc) && !img::holdsVideo(doc) && !img::contentsHoldVideo(doc);
    const bool unmeasured = f.mode == img::ColorMode::Multichannel || f.mode == img::ColorMode::Duotone;
    QStringList types;
    bool every = unmeasured;
    if (!unmeasured && !flat(doc)) {
        types << QStringLiteral("pdf");
        if (psd && imageio::tiffCanKeepLayers(doc)) types << QStringLiteral("tif");
    } else if (!unmeasured) {
        types = flatKeeping(f);
        every = types.isEmpty();
        const auto only = [&types](const char* names) {
            const QStringList kept = QString::fromLatin1(names).split(QLatin1Char(' '));
            types.removeIf([&](const QString& id) { return !kept.contains(id); });
        };
        if (doc.width() > 256 || doc.height() > 256) types.removeAll(QStringLiteral("ico"));
        if (f.mode == img::ColorMode::Rgb && f.sample == img::SampleType::U8) { // le reste n'est mesuré qu'ici
            if (std::ranges::any_of(doc.channels, [](const img::AlphaChannel& c) { return !c.spot && !c.quickMask; })) only("bmp iff pdf tga tif");
            if (!doc.layer(0).background) {
                if (types.contains(QStringLiteral("jpg")) && img::documentOpaque(doc)) only("avif dds fits ico iff jp2 jpg jxl pdf png tif webp");
                else only("avif dds ico iff jp2 jxl pdf png tif webp");
            }
        }
    }
    QStringList out;
    for (const QString& id : ids) {
        const bool kept = id == QLatin1String("imagine") ? true : required(id) ? psd : id == QLatin1String("ora") ? orafile::losses(doc).isEmpty() :
                          id == QLatin1String("ico") && (doc.width() > 256 || doc.height() > 256) ? unmeasured : every || types.contains(id);
        if (kept) out << id;
    }
    return out;
}

bool copyTakes(const img::PixelFormat& f, const QString& suffix)
{
    using M = img::ColorMode;
    using S = img::SampleType;
    const bool eight = f.sample == S::U8, deep = f.mode == M::Rgb && f.sample == S::F32;
    if (!deep && !(eight && (f.mode == M::Rgb || f.mode == M::Cmyk))) return true;
    QString id = suffix;
    for (const QString& known : ids())
        if (filter(known).contains(QStringLiteral("*.%1)").arg(suffix)) || filter(known).contains(QStringLiteral("*.%1 ").arg(suffix))) id = known;
    if (id == QLatin1String("imagine") || required(id)) return true;
    const auto among = [&id](const char* names) { return QString::fromLatin1(names).split(QLatin1Char(' ')).contains(id); };
    if (deep) return among("exr fits hdr pnm tif"); // JPEG XL n'écrit pas les nombres à virgule
    return f.mode == M::Cmyk ? among("jpg pdf tif") : !among("cin exr hdr");
}

QStringList dialogFilters(QString& suffix, QString* selected, const img::Document* whole, const img::PixelFormat* copy)
{
    Orders orders = load();
    if (copy) orders.enabled.removeIf([copy](const QString& id) { return !copyTakes(*copy, id); });
    if (whole) orders.enabled = keeping(*whole, orders.enabled);
    QString id;
    for (const QString& f : ids())
        if (filter(f).contains(QStringLiteral("*.%1)").arg(suffix)) || filter(f).contains(QStringLiteral("*.%1 ").arg(suffix))) id = f;
    // Un type absent de la liste devient psd, ou le premier de la liste si elle n'a pas de psd (PhotoCraft #29163)
    if (!id.isEmpty() && !orders.enabled.contains(id)) {
        if (orders.enabled.isEmpty()) orders.enabled << id;
        else suffix = id = orders.enabled.contains(QStringLiteral("psd")) ? QStringLiteral("psd") : orders.enabled.first();
    }
    QStringList out;
    for (const QString& f : orders.enabled) out << filter(f);
    if (selected) *selected = id.isEmpty() ? out.value(0) : filter(id);
    return out;
}

QStringList openFilters(const QStringList& patterns)
{
    static const std::pair<const char*, const char*> kinds[] = {
        {"Photoshop", "psd psdt"},
        {QT_TRANSLATE_NOOP("SaveFormats", "Format de document volumineux"), "psb"},
        {"Imagine", "imagine"},
        {"Affinity", "af afdesign afphoto afpub"},
        {"Amiga IFF", "iff lbm ilbm"},
        {"AVIF", "avif"},
        {"BMP", "bmp dib"},
        {"DDS", "dds"},
        {"DICOM", "dcm dicom dc3 dic"},
        {QT_TRANSLATE_NOOP("SaveFormats", "DPX et Cineon"), "dpx cin"},
        {"EPS", "eps"},
        {"FITS", "fits fit fts"},
        {"GIF", "gif"},
        {"GIMP", "xcf xcf.gz xcfgz"},
        {"HEIF", "heic heif"},
        {"ICO", "ico cur"},
        {"JPEG", "jpg jpeg jfif"},
        {"JPEG 2000", "jp2 j2k j2c jpc"},
        {"JPEG XL", "jxl"},
        {"Krita", "kra krz"},
        {"OpenEXR", "exr"},
        {"OpenRaster", "ora"},
        {"Paint.NET", "pdn"},
        {"PCX", "pcx"},
        {"PDF", "pdf ai"},
        {"PNG", "png"},
        {"Netpbm", "pbm pgm ppm pnm pam pfm"},
        {"QOI", "qoi"},
        {"Radiance HDR", "hdr"},
        {QT_TRANSLATE_NOOP("SaveFormats", "Images RAW"), "dng nef nrw cr2 cr3 crw arw sr2 srf raf rw2 orf pef 3fr fff iiq rwl srw kdc dcr erf mef mrw mos x3f raw"},
        {"SVG", "svg svgz"},
        {"Targa", "tga icb vda vst"},
        {"TIFF", "tif tiff"},
        {"WebP", "webp"},
        {"XBM", "xbm"},
        {"XPM", "xpm"},
        {QT_TRANSLATE_NOOP("SaveFormats", "Pinceaux"), "abr"},
        {QT_TRANSLATE_NOOP("SaveFormats", "Dégradés"), "grd"},
        {QT_TRANSLATE_NOOP("SaveFormats", "Styles"), "asl"},
        {QT_TRANSLATE_NOOP("SaveFormats", "Motifs"), "pat"},
        {QT_TRANSLATE_NOOP("SaveFormats", "Formes personnalisées"), "csh"},
        {QT_TRANSLATE_NOOP("SaveFormats", "Nuancier"), "aco act ase acb"},
        {QT_TRANSLATE_NOOP("SaveFormats", "Actions"), "atn"},
        {QT_TRANSLATE_NOOP("SaveFormats", "Raccourcis clavier"), "kys psp"},
    };
    QStringList out;
    for (const auto& [name, suffixes] : kinds) {
        QStringList kept;
        for (const QString& s : QString::fromLatin1(suffixes).split(QLatin1Char(' ')))
            for (const QString& p : {QStringLiteral("*.") + s, QStringLiteral("*.") + s.toUpper()})
                if (patterns.contains(p)) kept << p;
        if (!kept.isEmpty()) out << QStringLiteral("%1 (%2)").arg(tr(name), kept.join(QLatin1Char(' ')));
    }
    return out;
}

QString withPickedType(const QString& path, const QString& proposed, const QString& offered, const QString& picked)
{
    const qsizetype from = picked.indexOf(QStringLiteral("(*."));
    if (from < 0) return path;
    const QStringList types = picked.sliced(from + 1).chopped(1).split(QLatin1Char(' '));
    const QString own = QFileInfo(path).suffix(), first = types.first().sliced(2);
    if (own.isEmpty()) return path + QLatin1Char('.') + first;
    // Une extension tapée à la main l'emporte sur le type
    if (picked == offered || own.compare(proposed, Qt::CaseInsensitive) != 0 || types.contains(QStringLiteral("*.") + own, Qt::CaseInsensitive)) return path;
    return path.chopped(own.size()) + (own == own.toUpper() ? first.toUpper() : first);
}

bool ask(QWidget* parent)
{
    QDialog dlg(parent);
    dlg.setObjectName(QStringLiteral("saveFormatsDialog"));
    dlg.setWindowTitle(tr(QT_TRANSLATE_NOOP("SaveFormats", "Personnaliser les formats de fichier de la boîte Enregistrer")));
    const auto list = [](const char* objectName) {
        auto* l = new QListWidget;
        l->setObjectName(QLatin1String(objectName));
        l->setDragDropMode(QAbstractItemView::DragDrop);
        l->setDefaultDropAction(Qt::MoveAction);
        l->setMinimumSize(240, 300);
        return l;
    };
    QListWidget* on = list("saveFormatsEnabled");
    QListWidget* off = list("saveFormatsDisabled");
    auto filling = std::make_shared<bool>(false); // pas de nouvelle remise en ordre pendant le remplissage
    const auto fill = [on, off, filling](const Orders& o) {
        *filling = true;
        on->clear();
        off->clear();
        const auto add = [](QListWidget* l, const QString& id) {
            auto* item = new QListWidgetItem(name(id), l);
            item->setData(Qt::UserRole, id);
            if (required(id)) item->setToolTip(tr(QT_TRANSLATE_NOOP("SaveFormats", "Ce format ne peut pas être désactivé")));
        };
        for (const QString& id : o.enabled) add(on, id);
        for (const QString& id : o.disabled) add(off, id);
        *filling = false;
    };
    const auto current = [on, off] {
        Orders o;
        for (int k = 0; k < on->count(); ++k) o.enabled << on->item(k)->data(Qt::UserRole).toString();
        for (int k = 0; k < off->count(); ++k) o.disabled << off->item(k)->data(Qt::UserRole).toString();
        return normalized(o); // un format requis glissé dans les désactivés revient aux activés
    };
    fill(load());
    // Un dépôt : la liste est remise en ordre (un format requis ne reste pas désactivé)
    QDialog* self = &dlg;
    for (QListWidget* l : {on, off})
        QObject::connect(l->model(), &QAbstractItemModel::rowsInserted, self, [=] {
            if (*filling) return;
            QMetaObject::invokeMethod(self, [=] { fill(current()); }, Qt::QueuedConnection);
        });

    auto* up = new QPushButton(tr(QT_TRANSLATE_NOOP("SaveFormats", "Monter")));
    up->setObjectName(QStringLiteral("saveFormatsUp"));
    auto* down = new QPushButton(tr(QT_TRANSLATE_NOOP("SaveFormats", "Descendre")));
    down->setObjectName(QStringLiteral("saveFormatsDown"));
    auto* across = new QPushButton(tr(QT_TRANSLATE_NOOP("SaveFormats", "Désactiver le format")));
    across->setObjectName(QStringLiteral("saveFormatsAcross"));
    // Les boutons agissent sur la ligne choisie, dans l'une ou l'autre liste
    const auto chosen = [on, off]() -> std::pair<QListWidget*, int> {
        if (off->hasFocus() || (off->currentRow() >= 0 && !on->hasFocus() && on->currentRow() < 0)) return {off, off->currentRow()};
        return {on, on->currentRow()};
    };
    const auto refresh = [=] {
        const auto [l, row] = chosen();
        up->setEnabled(row > 0);
        down->setEnabled(row >= 0 && row + 1 < l->count());
        across->setText(l == off ? tr(QT_TRANSLATE_NOOP("SaveFormats", "Activer le format")) : tr(QT_TRANSLATE_NOOP("SaveFormats", "Désactiver le format")));
        across->setEnabled(row >= 0 && !(l == on && required(l->item(row)->data(Qt::UserRole).toString())));
    };
    QObject::connect(on, &QListWidget::currentRowChanged, &dlg, [=](int row) {
        if (row >= 0) off->setCurrentRow(-1);
        refresh();
    });
    QObject::connect(off, &QListWidget::currentRowChanged, &dlg, [=](int row) {
        if (row >= 0) on->setCurrentRow(-1);
        refresh();
    });
    const auto move = [=](int delta) {
        const auto [l, row] = chosen();
        if (row < 0 || row + delta < 0 || row + delta >= l->count()) return;
        *filling = true;
        QListWidgetItem* item = l->takeItem(row);
        l->insertItem(row + delta, item);
        *filling = false;
        l->setCurrentRow(row + delta);
        l->scrollToItem(item);
    };
    QObject::connect(up, &QPushButton::clicked, &dlg, [=] { move(-1); });
    QObject::connect(down, &QPushButton::clicked, &dlg, [=] { move(+1); });
    QObject::connect(across, &QPushButton::clicked, &dlg, [=] {
        const auto [l, row] = chosen();
        if (row < 0) return;
        QListWidget* to = l == on ? off : on;
        *filling = true; // le bouton range lui-même la ligne
        QListWidgetItem* item = l->takeItem(row);
        to->addItem(item);
        *filling = false;
        to->setCurrentItem(item);
        to->scrollToItem(item);
        refresh();
    });
    refresh();

    auto* grid = new QGridLayout;
    grid->addWidget(new QLabel(tr(QT_TRANSLATE_NOOP("SaveFormats", "Options de format de fichier de la boîte Enregistrer"))), 0, 0);
    grid->addWidget(new QLabel(tr(QT_TRANSLATE_NOOP("SaveFormats", "Formats de fichier désactivés"))), 0, 1);
    grid->addWidget(on, 1, 0);
    grid->addWidget(off, 1, 1);
    auto* note = new QLabel(tr(QT_TRANSLATE_NOOP("SaveFormats", "Certains formats de fichier ne peuvent pas être désactivés")));
    note->setEnabled(false);
    grid->addWidget(note, 2, 0, 1, 2);
    auto* moves = new QHBoxLayout;
    moves->addWidget(up);
    moves->addWidget(down);
    moves->addWidget(across);
    moves->addStretch();
    auto* help = new QLabel(tr(QT_TRANSLATE_NOOP("SaveFormats", "Glissez-déposez les formats de fichier pour personnaliser les listes. Seules les boîtes Enregistrer sous et Enregistrer une copie les suivent.")));
    help->setWordWrap(true);

    auto* buttons = new QDialogButtonBox;
    buttons->addButton(tr(QT_TRANSLATE_NOOP("SaveFormats", "Terminé")), QDialogButtonBox::AcceptRole)->setObjectName(QStringLiteral("saveFormatsDone"));
    buttons->addButton(QDialogButtonBox::Cancel)->setText(tr(QT_TRANSLATE_NOOP("SaveFormats", "Annuler")));
    QPushButton* restore = buttons->addButton(tr(QT_TRANSLATE_NOOP("SaveFormats", "Rétablir les valeurs par défaut")), QDialogButtonBox::ResetRole);
    restore->setObjectName(QStringLiteral("saveFormatsDefaults"));
    QPushButton* clear = buttons->addButton(tr(QT_TRANSLATE_NOOP("SaveFormats", "Effacer les formats")), QDialogButtonBox::ResetRole);
    clear->setObjectName(QStringLiteral("saveFormatsClear"));
    QObject::connect(restore, &QPushButton::clicked, &dlg, [=] {
        fill(defaults());
        refresh();
    });
    // Effacer : tous les formats qui peuvent l'être passent dans les désactivés
    QObject::connect(clear, &QPushButton::clicked, &dlg, [=] {
        Orders o = current();
        QStringList kept;
        for (const QString& id : o.enabled) (required(id) ? kept : o.disabled) << id;
        o.enabled = kept;
        fill(o);
        refresh();
    });
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    auto* v = new QVBoxLayout(&dlg);
    v->addLayout(grid);
    v->addLayout(moves);
    v->addWidget(help);
    v->addWidget(buttons);
    if (dlg.exec() != QDialog::Accepted) return false;
    save(current());
    return true;
}

} // namespace saveformats
