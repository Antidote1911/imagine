// Fichier › Automatisation › Traitement par lots… : exécute une action du panneau Actions sur les fichiers d'un dossier
// ou sur les documents ouverts, comme Photoshop (Exécuter, Source, Destination, Dénomination des fichiers, Erreurs).
#pragma once

#include "core/psd/atn.h"

#include <QDialog>
#include <QString>
#include <QStringList>

#include <optional>
#include <vector>

class QCheckBox;
class QComboBox;
class QLabel;
class QSpinBox;

struct BatchSettings {
    int set = 0, action = 0;
    // Files : les fichiers (ou dossiers) déposés sur un droplet
    enum class Source { Folder, Import, OpenFiles, Bridge, Files } source = Source::Folder;
    QStringList files;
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
    // Fichier › Automatisation › Créer un droplet… : où l'enregistrer, et l'action qu'il garde (lue à la place de set et
    // action du panneau)
    QString dropletPath;
    std::optional<img::Action> droplet;
    std::vector<img::ActionSet> dropletLibrary; // les actions qu'il appelle
};

// Ce que le traitement a fait de chaque fichier (imagine-cli droplet), par chemin source
struct BatchReport {
    QStringList done;
    std::vector<std::pair<QString, QString>> failed; // fichier, raison
    bool logged = true;                              // faux : le fichier d'erreurs n'a pas pu être écrit
};

// Le fichier d'un droplet (JSON : l'action et les réglages du traitement) et son lanceur à côté (.desktop sous Linux,
// .command sous macOS, raccourci .lnk sous Windows), qui lance « imagine --droplet fichier » sur les fichiers déposés.
// Rend faux avec la raison ; launcher reçoit le chemin du lanceur écrit.
// library : les actions que celle-ci appelle, gardées avec elle.
bool writeDroplet(const BatchSettings& settings, const img::Action& action, const QString& program, QString& launcher, QString& error,
                  const std::vector<img::ActionSet>& library = {});
// Un raccourci de Windows (format MS-SHLLINK) qui lance target avec ces arguments ; vide si l'un d'eux est trop long
QByteArray shellLink(const QString& target, const QString& arguments);
// anyFolder : un droplet « Dossier » sans dossier est rendu tel quel, son appelant en choisit un
std::optional<BatchSettings> readDroplet(const QString& path, QString& error, bool anyFolder = false);

class BatchDialog : public QDialog {
    Q_OBJECT
public:
    // sets : les ensembles du panneau Actions ; hasOpenFiles : des documents sont ouverts ; droplet : la boîte « Créer un
    // droplet » (Enregistrer le droplet dans, pas de source : les fichiers déposés)
    BatchDialog(QWidget* parent, const std::vector<img::ActionSet>& sets, bool hasOpenFiles, bool droplet = false);
    BatchSettings settings() const;
    void apply(const img::atn::BatchStep& step); // les réglages d'une étape, montrés pendant la lecture
    void setDropletPath(const QString& path); // tests : sans la boîte de fichier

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
    QString inputDir_, outputDir_, logFile_, dropletPath_;
    bool droplet_ = false;
    QLabel* dropletLabel_ = nullptr;
};
