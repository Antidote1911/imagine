// Panneau Journal des mesures, comme dans Photoshop : « Enregistrer les mesures » et les boutons Sélectionner
// toutes les mesures, Désélectionner toutes les mesures, Exporter les mesures sélectionnées, Supprimer les
// mesures sélectionnées, au-dessus du tableau des mesures (une colonne par point de données enregistré).
#pragma once

#include "core/measure.h"

#include <QWidget>

#include <map>

class QCheckBox;
class QLabel;
class QTableWidget;
class QToolButton;
class QPushButton;

class MeasurementLogPanel : public QWidget {
    Q_OBJECT
public:
    explicit MeasurementLogPanel(img::MeasurementLog* log, QWidget* parent = nullptr);
    MeasurementLogPanel(img::MeasurementLog* log, const QString& storage, QWidget* parent = nullptr);
    void refresh(); // le tableau d'après le journal
    void resetWidths(); // le panneau se ferme : les largeurs de départ au retour
    void setCanRecord(bool on); // le bouton Enregistrer les mesures
    void selectFrom(int row); // cette ligne et les suivantes, seules choisies
    std::vector<uint64_t> selectedIds() const;
    QTableWidget* table() const { return table_; }
    static QString columnTip(img::DataPoint p); // la bulle de son en-tête

signals:
    void recordRequested();
    void exportRequested(const std::vector<uint64_t>& ids); // ids vide : toutes les lignes
    void deleteRequested(const std::vector<uint64_t>& ids);

private:
    bool askDelete();
    void updateButtons();
    void saveJournal();
    void fitColumns(); // au contenu, sauf les colonnes que l'utilisateur a tirées

    QString storage_;
    QCheckBox* keep_ = nullptr;
    QLabel* warning_ = nullptr;

    img::MeasurementLog* log_;
    QTableWidget* table_ = nullptr;
    std::map<img::DataPoint, int> widths_; // colonnes tirées à la main
    bool fitting_ = false;
    QPushButton* record_ = nullptr;
    QToolButton *selectAll_ = nullptr, *deselectAll_ = nullptr, *export_ = nullptr, *delete_ = nullptr;
};
