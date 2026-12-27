#include "measurementlogpanel.h"

#include "icons.h"
#include "measurementlogstore.h"

#include <QCheckBox>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QSignalBlocker>
#include <QStandardPaths>

#include <QHBoxLayout>
#include <QHeaderView>
#include <QLocale>
#include <QPushButton>
#include <QTableWidget>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

// Valeur d'une cellule : nombres à 4 décimales au plus, à la française ; textes tels quels
QString cellText(const img::MeasureValue& v)
{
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
    : MeasurementLogPanel(log, QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath(QStringLiteral("measurements.json")), parent)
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
        if (const auto ids = selectedIds(); !ids.empty()) emit deleteRequested(ids);
    });
    connect(table_, &QTableWidget::itemSelectionChanged, this, &MeasurementLogPanel::updateButtons);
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

void MeasurementLogPanel::refresh()
{
    const std::vector<img::DataPoint> cols = log_->columns();
    table_->clear();
    table_->setColumnCount(static_cast<int>(cols.size()));
    table_->setRowCount(static_cast<int>(log_->rows.size()));
    QStringList headers;
    for (img::DataPoint p : cols) headers << QString::fromStdString(img::dataPointName(p));
    table_->setHorizontalHeaderLabels(headers);
    for (int r = 0; r < static_cast<int>(log_->rows.size()); ++r) {
        const img::LogRow& row = log_->rows[static_cast<size_t>(r)];
        for (int c = 0; c < static_cast<int>(cols.size()); ++c) {
            const auto it = row.values.find(cols[static_cast<size_t>(c)]);
            auto* item = new QTableWidgetItem(it == row.values.end() ? QString() : cellText(it->second));
            item->setData(Qt::UserRole, QVariant::fromValue<qulonglong>(row.id));
            table_->setItem(r, c, item);
        }
    }
    table_->resizeColumnsToContents();
    // La dernière mesure reste visible
    if (table_->rowCount() > 0) table_->scrollToBottom();
    updateButtons();
    saveJournal();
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
