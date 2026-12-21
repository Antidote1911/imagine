#include "saveformats.h"
#include "core/heiffile.h"

#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSettings>
#include <QVBoxLayout>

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

QStringList dialogFilters(QString& suffix, QString* selected)
{
    const Orders orders = load();
    QString id;
    for (const QString& f : ids())
        if (filter(f).contains(QStringLiteral("*.%1)").arg(suffix)) || filter(f).contains(QStringLiteral("*.%1 ").arg(suffix))) id = f;
    if (!id.isEmpty() && orders.disabled.contains(id)) {
        suffix = QStringLiteral("psd");
        id = suffix;
    }
    QStringList out;
    for (const QString& f : orders.enabled) out << filter(f);
    if (selected) *selected = id.isEmpty() ? out.value(0) : filter(id);
    return out;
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
