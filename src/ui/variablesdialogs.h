// Image › Variables (Définir…, Ensembles de données…), Image › Appliquer l'ensemble de données…, Fichier › Importer ›
// Ensembles de données variables… et Fichier › Exporter › Ensembles de données sous forme de fichiers… : les boîtes
// des graphismes pilotés par les données (règles de PhotoCraft, disposition de Photoshop ; calculs dans core/variables.h)
#pragma once

#include "core/variables.h"

#include <QDialog>
#include <QMap>
#include <QStringList>

#include <functional>

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QLabel;
class QRadioButton;
class QStackedWidget;
class QTreeWidget;
class QWidget;
class Session;

namespace img {
class Document;
}

// Les deux pages de Variables : Définir et Ensembles de données. OK garde les variables et les ensembles dans le
// document ; Appliquer (page Ensembles de données) les garde et applique l'ensemble montré.
class VariablesDialog : public QDialog {
public:
    static QString tr(const char* text);
    enum class Page { Define, DataSets };
    // apply : applique l'ensemble index du document (après setVariables) ; faux s'il n'a pas pu l'être
    VariablesDialog(QWidget* parent, Session* session, Page page, std::function<bool(int index)> apply);

    const img::Variables& state() const { return state_; }
    Page page() const;
    void setPage(Page p);
    // Page Définir
    void selectLayer(int index);                           // index dans le document
    int shownLayer() const { return layer_; }
    void setKind(img::VarKind kind, bool on);              // cocher Visibilité, Remplacement de texte ou des pixels
    void setName(img::VarKind kind, const QString& name);  // le nom de la variable du calque montré
    // Page Ensembles de données
    int currentSet() const { return cur_; }
    void showSet(int index);
    void newSet();
    void deleteSet();
    void setSetName(const QString& name);
    void setValue(const QString& variable, bool visible);
    void setValue(const QString& variable, const QString& text);
    void applyShown(); // bouton Appliquer
    QString problem() const; // ce qui empêche OK (noms vides ou en double), vide sinon
    void accept() override;

private:
    void buildDefine(QWidget* page);
    void buildDataSets(QWidget* page);
    void refreshDefine();
    void refreshDataSets();
    void fillValues();
    img::VariableDef* defOf(img::VarKind kind);
    QString freshName() const;
    bool eventFilter(QObject* o, QEvent* e) override;
    void describe(const QString& text, int method = -1); // cadre Description de la page Définir ; vide : le texte général

    Session* session_;
    std::function<bool(int)> apply_;
    img::Variables state_;
    int layer_ = -1; // calque montré par la page Définir
    int cur_ = 0;    // ensemble montré par la page Ensembles de données
    bool syncing_ = false;

    QComboBox* pageCombo_ = nullptr;
    QStackedWidget* pages_ = nullptr;
    QLabel* problem_ = nullptr;
    QPushButton* ok_ = nullptr;
    // Définir
    QComboBox* layerCombo_ = nullptr;
    QCheckBox* kindBox_[3] = {};
    QLineEdit* kindName_[3] = {};
    QWidget* kindRow_[3] = {};
    QComboBox* method_ = nullptr;
    QButtonGroup* align_ = nullptr;
    QCheckBox* clip_ = nullptr;
    QWidget* pixelOptions_ = nullptr;
    QLabel *help_ = nullptr, *helpPicture_ = nullptr;
    QMap<QObject*, QString> helps_; // texte montré au survol
    // Ensembles de données
    QComboBox* setCombo_ = nullptr;
    QLineEdit* setName_ = nullptr;
    QPushButton* setDelete_ = nullptr;
    QComboBox* valueVar_ = nullptr;
    std::optional<std::pair<uint64_t, img::VarKind>> chosen_; // la variable choisie : son calque et son genre, pas son nom
    QStackedWidget* valueEdit_ = nullptr;
    QRadioButton* visible_ = nullptr;
    QRadioButton* invisible_ = nullptr;
    QLineEdit* valueText_ = nullptr;
    QLineEdit* valuePath_ = nullptr;
    QTreeWidget* table_ = nullptr;
    QWidget* setsPane_ = nullptr;
    QLabel* noVariables_ = nullptr;
};

// Image › Appliquer l'ensemble de données : la liste des ensembles, Appliquer, Annuler et Aperçu
class ApplyDataSetDialog : public QDialog {
public:
    static QString tr(const char* text);
    // preview : montre l'ensemble (true) ou retire l'aperçu (index −1) ; apply : l'applique (faux : refusé)
    ApplyDataSetDialog(QWidget* parent, const QStringList& names, int selected, std::function<void(int)> preview, std::function<bool(int)> apply);
    ~ApplyDataSetDialog() override;
    int selected() const;
    void select(int index);
    bool previewing() const;
    void setPreview(bool on);

private:
    void done(int r) override;
    void showPreview();
    QListWidget* list_ = nullptr;
    QCheckBox* preview_ = nullptr;
    std::function<void(int)> previewFn_;
    std::function<bool(int)> applyFn_;
    static bool rememberedPreview_;
};

// Fichier › Importer › Ensembles de données variables : le fichier, son codage et les deux options (gardés pour la
// fois suivante)
class ImportDataSetDialog : public QDialog {
public:
    static QString tr(const char* text);
    ImportDataSetDialog(QWidget* parent);
    QString path() const { return path_; }
    void setPath(const QString& path);
    img::DataEncoding encoding() const;
    void setEncoding(img::DataEncoding e);
    img::DataImportOptions options() const;
    void setOptions(bool firstColumnNames, bool replace);
    void accept() override;

private:
    QString path_;
    QLabel* pathLabel_ = nullptr;
    QComboBox* encoding_ = nullptr;
    QCheckBox* firstColumn_ = nullptr;
    QCheckBox* replace_ = nullptr;
    QPushButton* ok_ = nullptr;
};

// Le message d'un fichier refusé par l'importation
QString dataImportProblemText(const img::DataImportProblem& p);

// Fichier › Exporter › Ensembles de données sous forme de fichiers : destination, nom de fichier, extension et
// compatibilité (gardés pour la fois suivante)
class ExportDataSetsDialog : public QDialog {
public:
    static QString tr(const char* text);
    ExportDataSetsDialog(QWidget* parent);
    QString folder() const { return folder_; }
    void setFolder(const QString& dir);
    img::DataExportNaming naming() const;
    void setNaming(const QString& pattern, bool upperExtension, bool windows, bool mac, bool unix);
    void remember() const; // ces réglages, pour la prochaine fois

private:
    QString folder_;
    QLabel* folderLabel_ = nullptr;
    QLineEdit* pattern_ = nullptr;
    QComboBox* extension_ = nullptr;
    QCheckBox* windows_ = nullptr;
    QCheckBox* mac_ = nullptr;
    QCheckBox* unix_ = nullptr;
    QPushButton* ok_ = nullptr;
};
