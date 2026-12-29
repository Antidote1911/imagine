#include "measurementlogpanel.h"
#include "appfolders.h"

#include "icons.h"
#include "measurementlogstore.h"

#include <QCheckBox>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QSettings>
#include <QSignalBlocker>
#include <QStandardPaths>

#include <QHBoxLayout>
#include <QHeaderView>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QToolButton>
#include <QVBoxLayout>

#include <utility>

namespace {

// Valeur d'une cellule : nombres à 4 décimales au plus, à la française ; textes tels quels
// ; un histogramme, une coche : ses niveaux restent dans le journal (PhotoCraft)
QString cellText(const img::MeasureValue& v)
{
    if (const auto* channels = std::get_if<std::vector<std::vector<uint64_t>>>(&v)) return channels->empty() ? QString() : QStringLiteral("✓");
    if (const double* d = std::get_if<double>(&v)) {
        QString s = QLocale().toString(*d, 'f', 4);
        const QChar point = QLocale().decimalPoint().at(0);
        if (s.contains(point)) {
            while (s.endsWith(QLatin1Char('0'))) s.chop(1);
            if (s.endsWith(point)) s.chop(1);
        }
        return s;
    }
    return QString::fromStdString(img::formatMeasure(v));
}

QToolButton* toolButton(const char* icon, const QString& tip, const char* name)
{
    auto* b = new QToolButton;
    b->setIcon(icons::get(QLatin1String(icon)));
    b->setToolTip(tip);
    b->setAutoRaise(true);
    b->setObjectName(QLatin1String(name));
    return b;
}

} // namespace

MeasurementLogPanel::MeasurementLogPanel(img::MeasurementLog* log, QWidget* parent)
    : MeasurementLogPanel(log, QDir(appfolders::writable(QStandardPaths::AppDataLocation)).filePath(QStringLiteral("measurements.json")), parent)
{
}

MeasurementLogPanel::MeasurementLogPanel(img::MeasurementLog* log, const QString& storage, QWidget* parent)
    : QWidget(parent), storage_(storage), log_(log)
{
    setObjectName(QStringLiteral("measurementLogPanel"));
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(4, 4, 4, 4);
    v->setSpacing(4);
    auto* top = new QHBoxLayout;
    top->addWidget(record_ = new QPushButton(tr("Enregistrer les mesures")));
    record_->setObjectName(QStringLiteral("measurementLogRecord"));
    record_->setEnabled(false); // jusqu'à setCanRecord
    top->addStretch(1);
    top->addWidget(keep_ = new QCheckBox(tr("Conserver le journal")));
    keep_->setObjectName(QStringLiteral("measurementLogKeep"));
    keep_->setToolTip(tr("Retrouver les mesures et les noms de documents au prochain lancement. Décocher efface la copie locale et garde les mesures à l’écran."));
    top->addWidget(selectAll_ = toolButton("check-check", tr("Sélectionner toutes les mesures"), "measurementLogSelectAll"));
    top->addWidget(deselectAll_ = toolButton("x", tr("Désélectionner toutes les mesures"), "measurementLogDeselectAll"));
    top->addWidget(export_ = toolButton("download", tr("Exporter les mesures sélectionnées"), "measurementLogExport"));
    top->addWidget(delete_ = toolButton("trash-2", tr("Supprimer les mesures sélectionnées"), "measurementLogDelete"));
    v->addLayout(top);
    v->addWidget(warning_ = new QLabel);
    warning_->setWordWrap(true);
    warning_->hide();
    table_ = new QTableWidget;
    table_->setObjectName(QStringLiteral("measurementLogTable"));
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->verticalHeader()->setVisible(false);
    table_->horizontalHeader()->setStretchLastSection(true);
    v->addWidget(table_, 1);

    connect(record_, &QPushButton::clicked, this, &MeasurementLogPanel::recordRequested);
    connect(selectAll_, &QToolButton::clicked, table_, &QTableWidget::selectAll);
    connect(deselectAll_, &QToolButton::clicked, table_, &QTableWidget::clearSelection);
    // Comme Photoshop : sans ligne sélectionnée, l'export porte sur tout le journal
    connect(export_, &QToolButton::clicked, this, [this] { emit exportRequested(selectedIds()); });
    connect(delete_, &QToolButton::clicked, this, [this] {
        if (const auto ids = selectedIds(); !ids.empty() && askDelete()) emit deleteRequested(ids);
    });
    // Le menu d'une ligne la choisit seule et ne vaut que pour elle ; sa suppression ne pose pas la question
    table_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(table_, &QWidget::customContextMenuRequested, this, [this](const QPoint& at) {
        const QTableWidgetItem* item = table_->itemAt(at);
        if (!item) return;
        const std::vector<uint64_t> row{item->data(Qt::UserRole).toULongLong()};
        table_->selectRow(item->row());
        QMenu menu(this);
        menu.setObjectName(QStringLiteral("measurementLogMenu"));
        const QAction* save = menu.addAction(tr("Exporter…"));
        const QAction* remove = menu.addAction(tr("Supprimer"));
        const QAction* chosen = menu.exec(table_->viewport()->mapToGlobal(at));
        if (!chosen) return;
        if (chosen == save) emit exportRequested(row);
        else if (chosen == remove) emit deleteRequested(row);
    });
    connect(table_, &QTableWidget::itemSelectionChanged, this, &MeasurementLogPanel::updateButtons);
    connect(table_->horizontalHeader(), &QHeaderView::sectionResized, this, [this](int column, int, int width) {
        const auto cols = log_->columns();
        // La dernière colonne s'étire d'elle-même
        if (!fitting_ && column >= 0 && column + 1 < static_cast<int>(cols.size())) widths_[cols[static_cast<size_t>(column)]] = width;
    });
    const bool saved = QFile::exists(storage_);
    if (saved && !measurementlog::read(storage_, *log_)) {
        // Ne pas remplacer un journal illisible ou créé par une version plus récente.
        keep_->setEnabled(false);
        warning_->setText(tr("Impossible de lire le journal. Le fichier est conservé dans %1.").arg(storage_));
        warning_->show();
    }
    refresh();
    keep_->setChecked(saved && keep_->isEnabled());
    connect(keep_, &QCheckBox::toggled, this, [this](bool on) {
        if (on) {
            saveJournal();
            return;
        }
        if (QFile::exists(storage_) && !QFile::remove(storage_)) {
            const QSignalBlocker guard(keep_);
            keep_->setChecked(true);
            warning_->setText(tr("Impossible de supprimer la copie locale du journal dans %1.").arg(storage_));
            warning_->show();
        } else warning_->hide();
    });
}

// Supprimer ne s'annule pas : la corbeille demande d'abord (PhotoCraft)
bool MeasurementLogPanel::askDelete()
{
    const QString key = QStringLiteral("dialogs/deleteMeasurementsSkip");
    if (QSettings().value(key).toBool()) return true;
    QMessageBox box(QMessageBox::Question, tr("Journal des mesures"), tr("Supprimer les mesures sélectionnées ?"), QMessageBox::Yes | QMessageBox::No, this);
    box.setObjectName(QStringLiteral("deleteMeasurementsBox"));
    box.button(QMessageBox::Yes)->setText(tr("Oui"));
    box.button(QMessageBox::No)->setText(tr("Non"));
    auto* skip = new QCheckBox(tr("Ne plus afficher"));
    box.setCheckBox(skip);
    if (box.exec() != QMessageBox::Yes) return false;
    if (skip->isChecked()) QSettings().setValue(key, true);
    return true;
}

void MeasurementLogPanel::saveJournal()
{
    if (!keep_->isChecked()) return;
    if (measurementlog::write(storage_, *log_)) warning_->hide();
    else {
        const QSignalBlocker guard(keep_);
        keep_->setChecked(QFile::exists(storage_));
        warning_->setText(tr("Impossible d’enregistrer le journal dans %1. Les dernières mesures restent disponibles à l’écran.").arg(storage_));
        warning_->show();
    }
}

void MeasurementLogPanel::setCanRecord(bool on) { record_->setEnabled(on); }

// Ce que contient une colonne (PhotoCraft column_tip)
QString MeasurementLogPanel::columnTip(img::DataPoint p)
{
    using D = img::DataPoint;
    switch (p) {
    case D::Label: return tr("Étiquette – le nom de la mesure.");
    case D::DateTime: return tr("Date et heure – le moment de la mesure.");
    case D::Document: return tr("Document – le document mesuré.");
    case D::Source: return tr("Source – ce qui a été mesuré : une sélection, la règle ou le comptage.");
    case D::Scale: return tr("Échelle – l'échelle de mesure du document.");
    case D::ScaleUnits: return tr("Unités d'échelle – l'unité de l'échelle de mesure.");
    case D::ScaleFactor: return tr("Facteur d'échelle – les pixels par unité de l'échelle de mesure ; vide quand l'échelle n'est pas valable.");
    case D::Count: return tr("Nombre – combien d'éléments, de lignes de règle ou de repères de comptage visibles ont été mesurés.");
    case D::Area: return tr("Surface – la taille de l'élément, en unités d'échelle au carré.");
    case D::Perimeter: return tr("Périmètre – la longueur du contour de l'élément, en unités d'échelle.");
    case D::Circularity: return tr("Circularité – à quel point la forme de l'élément est proche d'un cercle.");
    case D::Height: return tr("Hauteur – la hauteur de l'élément, en unités d'échelle.");
    case D::Width: return tr("Largeur – la largeur de l'élément, en unités d'échelle.");
    case D::GrayMin: return tr("Valeur de gris (minimale) – le gris le plus foncé de l'élément.");
    case D::GrayMax: return tr("Valeur de gris (maximale) – le gris le plus clair de l'élément.");
    case D::GrayMean: return tr("Valeur de gris (moyenne) – le gris moyen de l'élément.");
    case D::GrayMedian: return tr("Valeur de gris (médiane) – le gris médian de l'élément.");
    case D::IntegratedDensity: return tr("Densité intégrée – la somme des valeurs de gris de l'élément.");
    case D::Histogram: return tr("Histogramme – la répartition des valeurs de gris de l'élément.");
    case D::Length: return tr("Longueur – la longueur de la ligne mesurée, ou la somme des deux lignes du rapporteur, en unités d'échelle.");
    case D::Angle: return tr("Angle – la direction de la ligne mesurée, ou l'angle entre les deux lignes du rapporteur, en degrés.");
    }
    return {};
}

void MeasurementLogPanel::refresh()
{
    const std::vector<img::DataPoint> cols = log_->columns();
    const bool fitting = std::exchange(fitting_, true);
    table_->clear();
    table_->setColumnCount(static_cast<int>(cols.size()));
    table_->setRowCount(static_cast<int>(log_->rows.size()));
    QStringList headers;
    for (img::DataPoint p : cols) headers << QString::fromStdString(img::dataPointName(p));
    table_->setHorizontalHeaderLabels(headers);
    for (int c = 0; c < static_cast<int>(cols.size()); ++c) table_->horizontalHeaderItem(c)->setToolTip(columnTip(cols[static_cast<size_t>(c)]));
    for (int r = 0; r < static_cast<int>(log_->rows.size()); ++r) {
        const img::LogRow& row = log_->rows[static_cast<size_t>(r)];
        for (int c = 0; c < static_cast<int>(cols.size()); ++c) {
            const auto it = row.values.find(cols[static_cast<size_t>(c)]);
            auto* item = new QTableWidgetItem(it == row.values.end() ? QString() : cellText(it->second));
            if (cols[static_cast<size_t>(c)] == img::DataPoint::Histogram && !item->text().isEmpty()) item->setToolTip(tr("Contient un histogramme"));
            item->setData(Qt::UserRole, QVariant::fromValue<qulonglong>(row.id));
            table_->setItem(r, c, item);
        }
    }
    fitColumns();
    fitting_ = fitting;
    // La dernière mesure reste visible
    if (table_->rowCount() > 0) table_->scrollToBottom();
    updateButtons();
    saveJournal();
}

// Une largeur tirée à la main reste tant que le panneau est ouvert (PhotoCraft #30817)
void MeasurementLogPanel::fitColumns()
{
    const bool fitting = std::exchange(fitting_, true);
    table_->resizeColumnsToContents();
    const auto cols = log_->columns();
    for (size_t c = 0; c < cols.size(); ++c)
        if (const auto it = widths_.find(cols[c]); it != widths_.end()) table_->setColumnWidth(static_cast<int>(c), it->second);
    fitting_ = fitting;
}

void MeasurementLogPanel::resetWidths()
{
    widths_.clear();
    fitColumns();
}

void MeasurementLogPanel::selectFrom(int row)
{
    if (row >= table_->rowCount() || table_->columnCount() == 0) return;
    table_->clearSelection();
    table_->setCurrentCell(row, 0, QItemSelectionModel::NoUpdate);
    table_->setRangeSelected({row, 0, table_->rowCount() - 1, table_->columnCount() - 1}, true);
}

std::vector<uint64_t> MeasurementLogPanel::selectedIds() const
{
    std::vector<uint64_t> ids;
    for (const QModelIndex& i : table_->selectionModel()->selectedRows())
        if (i.row() < static_cast<int>(log_->rows.size())) ids.push_back(log_->rows[static_cast<size_t>(i.row())].id);
    return ids;
}

void MeasurementLogPanel::updateButtons()
{
    const bool any = !log_->rows.empty(), chosen = !table_->selectionModel()->selectedRows().isEmpty();
    selectAll_->setEnabled(any);
    deselectAll_->setEnabled(chosen);
    export_->setEnabled(any);
    delete_->setEnabled(chosen);
}
