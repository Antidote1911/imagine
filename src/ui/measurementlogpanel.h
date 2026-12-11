// Panneau Journal des mesures, comme dans Photoshop : « Enregistrer les mesures » et les boutons Sélectionner
// toutes les mesures, Désélectionner toutes les mesures, Exporter les mesures sélectionnées, Supprimer les
// mesures sélectionnées, au-dessus du tableau des mesures (une colonne par point de données enregistré).
#pragma once

#include "core/measure.h"

#include <QWidget>

class QTableWidget;
class QToolButton;
class QPushButton;

class MeasurementLogPanel : public QWidget {
    Q_OBJECT
public:
    explicit MeasurementLogPanel(img::MeasurementLog* log, QWidget* parent = nullptr);
    void refresh(); // le tableau d'après le journal
    std::vector<uint64_t> selectedIds() const;
    QTableWidget* table() const { return table_; }

signals:
    void recordRequested();
    void exportRequested(const std::vector<uint64_t>& ids); // ids vide : toutes les lignes
    void deleteRequested(const std::vector<uint64_t>& ids);

private:
    void updateButtons();

    img::MeasurementLog* log_;
    QTableWidget* table_ = nullptr;
    QPushButton* record_ = nullptr;
    QToolButton *selectAll_ = nullptr, *deselectAll_ = nullptr, *export_ = nullptr, *delete_ = nullptr;
};
