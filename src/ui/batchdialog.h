// Fichier › Automatisation › Traitement par lots… : exécute une action du panneau Actions sur les fichiers d'un dossier
// ou sur les documents ouverts, comme Photoshop (Exécuter, Source, Destination, Dénomination des fichiers, Erreurs).
#pragma once

#include "core/actions.h"

#include <QDialog>
#include <QString>

#include <vector>

class QCheckBox;
class QComboBox;
class QLabel;
class QSpinBox;

struct BatchSettings {
    int set = 0, action = 0;
    enum class Source { Folder, Import, OpenFiles, Bridge } source = Source::Folder;
    QString inputDir;
    bool overrideOpen = false, subfolders = false, suppressOpenDialogs = false, suppressProfileWarnings = false;
    enum class Destination { None, SaveAndClose, Folder } destination = Destination::None;
    QString outputDir;
    bool overrideSave = false;
    std::vector<img::BatchNamePart> naming{{img::BatchName::DocName, {}}, {img::BatchName::Extension, {}}};
    int startSerial = 1;
    img::BatchCompat compat;
    bool logErrors = false; // sinon : arrêter pour les erreurs
    QString logFile;
};

class BatchDialog : public QDialog {
    Q_OBJECT
public:
    // sets : les ensembles du panneau Actions ; hasOpenFiles : des documents sont ouverts
    BatchDialog(QWidget* parent, const std::vector<img::ActionSet>& sets, bool hasOpenFiles);
    BatchSettings settings() const;

    // Les libellés des listes de la dénomination, dans l'ordre de BatchName (sans Text)
    static QStringList namingLabels();

private:
    void fillActions();
    void updateState();
    void updateExample();

    const std::vector<img::ActionSet>& sets_;
    QComboBox *set_ = nullptr, *action_ = nullptr, *source_ = nullptr, *destination_ = nullptr, *errors_ = nullptr;
    QCheckBox *overrideOpen_ = nullptr, *subfolders_ = nullptr, *suppressOpen_ = nullptr, *suppressProfile_ = nullptr, *overrideSave_ = nullptr;
    QCheckBox *windows_ = nullptr, *mac_ = nullptr, *unix_ = nullptr;
    QLabel *inputLabel_ = nullptr, *outputLabel_ = nullptr, *logLabel_ = nullptr, *example_ = nullptr;
    QWidget *chooseInput_ = nullptr, *chooseOutput_ = nullptr, *chooseLog_ = nullptr, *naming_ = nullptr;
    std::vector<QComboBox*> parts_;
    QSpinBox* serial_ = nullptr;
    QString inputDir_, outputDir_, logFile_;
};
