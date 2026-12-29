#include "batchdialog.h"
#include "startfolder.h"

#include <QCheckBox>
#include <QMessageBox>
#include <QComboBox>
#include <QDate>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QFileDialog>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QVBoxLayout>

QStringList BatchDialog::namingLabels()
{
    return {tr("Nom du document"),
            tr("nom du document"),
            tr("NOM DU DOCUMENT"),
            tr("N° de série à 1 chiffre"),
            tr("N° de série à 2 chiffres"),
            tr("N° de série à 3 chiffres"),
            tr("N° de série à 4 chiffres"),
            tr("Lettre de série (a, b, c...)"),
            tr("Lettre de série (A, B, C...)"),
            tr("jjmmaa (date)"),
            tr("mmjj (date)"),
            tr("mmjjaa (date)"),
            tr("aammjj (date)"),
            tr("aaaammjj (date)"),
            tr("aajjmm (date)"),
            tr("jjmm (date)"),
            tr("extension"),
            tr("EXTENSION"),
            tr("Aucun")};
}

BatchDialog::BatchDialog(QWidget* parent, const std::vector<img::ActionSet>& sets, bool hasOpenFiles, bool droplet)
    : QDialog(parent), sets_(sets), droplet_(droplet)
{
    setObjectName(droplet ? QStringLiteral("dropletDialog") : QStringLiteral("batchDialog"));
    setWindowTitle(droplet ? tr("Créer un droplet") : tr("Traitement par lots"));
    QSettings st;
    st.beginGroup(droplet ? QStringLiteral("droplet") : QStringLiteral("batch"));
    auto* outer = new QHBoxLayout(this);
    auto* left = new QVBoxLayout;
    outer->addLayout(left, 1);
    if (droplet) {
        // Enregistrer le droplet dans : aucun fichier à l'ouverture (PhotoCraft #13710)
        auto* where = new QGroupBox(tr("Enregistrer le droplet dans"));
        auto* wg = new QGridLayout(where);
        auto* choose = new QPushButton(tr("Choisir…"));
        choose->setObjectName(QStringLiteral("dropletChoose"));
        dropletLabel_ = new QLabel;
        dropletLabel_->setObjectName(QStringLiteral("dropletPath"));
        dropletLabel_->setWordWrap(true);
        wg->addWidget(choose, 0, 0);
        wg->addWidget(dropletLabel_, 0, 1);
        wg->setColumnStretch(1, 1);
        left->addWidget(where);
        connect(choose, &QPushButton::clicked, this, [this] {
            QString f = QFileDialog::getSaveFileName(this, tr("Enregistrer"), dropletPath_.isEmpty() ? tr("Sans titre.imaginedroplet") : dropletPath_,
                                                     tr("Droplet d'Imagine (*.imaginedroplet)"));
            if (f.isEmpty()) return;
            const QString chosen = f;
            if (!f.endsWith(QLatin1String(".imaginedroplet"), Qt::CaseInsensitive)) f += QStringLiteral(".imaginedroplet");
            if (!mayReplace(this, chosen, f)) return;
            setDropletPath(f);
        });
    }

    // Exécuter
    auto* play = new QGroupBox(tr("Exécuter"));
    auto* pg = new QGridLayout(play);
    set_ = new QComboBox;
    set_->setObjectName(QStringLiteral("batchSet"));
    for (const img::ActionSet& s : sets) set_->addItem(QString::fromStdString(s.name));
    action_ = new QComboBox;
    action_->setObjectName(QStringLiteral("batchAction"));
    pg->addWidget(new QLabel(tr("Ensemble :")), 0, 0);
    pg->addWidget(set_, 0, 1);
    pg->addWidget(new QLabel(tr("Action :")), 1, 0);
    pg->addWidget(action_, 1, 1);
    pg->setColumnStretch(1, 1);
    left->addWidget(play);
    set_->setCurrentIndex(std::clamp(st.value(QStringLiteral("set"), 0).toInt(), 0, std::max(0, set_->count() - 1)));
    fillActions();
    action_->setCurrentIndex(std::clamp(st.value(QStringLiteral("action"), 0).toInt(), 0, std::max(0, action_->count() - 1)));
    connect(set_, &QComboBox::currentIndexChanged, this, [this] {
        fillActions();
        updateState();
    });

    const auto chooser = [this](QGridLayout* g, int row, QLabel*& label, QWidget*& button, const char* name) {
        auto* b = new QPushButton(tr("Choisir…"));
        b->setObjectName(QLatin1String(name));
        label = new QLabel;
        label->setWordWrap(true);
        g->addWidget(b, row, 0);
        g->addWidget(label, row, 1);
        button = b;
        return b;
    };

    // Source
    auto* source = new QGroupBox(tr("Source"));
    auto* sg = new QGridLayout(source);
    source_ = new QComboBox;
    source_->setObjectName(QStringLiteral("batchSource"));
    source_->addItems({tr("Dossier"), tr("Importer"), tr("Fichiers ouverts"), tr("Bridge")});
    // Importer (acquisition) et Bridge : Imagine n'a ni modules d'acquisition ni Adobe Bridge
    for (int i : {1, 3})
        if (auto* model = qobject_cast<QStandardItemModel*>(source_->model())) model->item(i)->setEnabled(false);
    sg->addWidget(source_, 0, 0, 1, 2);
    inputDir_ = st.value(QStringLiteral("inputDir")).toString();
    connect(chooser(sg, 1, inputLabel_, chooseInput_, "batchChooseInput"), &QPushButton::clicked, this, [this] {
        const QString d = QFileDialog::getExistingDirectory(this, tr("Choisir un dossier source"), inputDir_);
        if (d.isEmpty()) return;
        inputDir_ = d;
        updateState();
    });
    overrideOpen_ = new QCheckBox(tr("Priorité sur les instructions « Ouvrir » des actions"));
    overrideOpen_->setObjectName(QStringLiteral("batchOverrideOpen"));
    subfolders_ = new QCheckBox(tr("Inclure tous les sous-dossiers"));
    subfolders_->setObjectName(QStringLiteral("batchSubfolders"));
    suppressOpen_ = new QCheckBox(tr("Supprimer les boîtes de dialogue d'options d'ouverture de fichiers"));
    suppressProfile_ = new QCheckBox(tr("Supprimer les avertissements de profil colorimétrique"));
    int row = 2;
    for (QCheckBox* c : {overrideOpen_, subfolders_, suppressOpen_, suppressProfile_}) sg->addWidget(c, row++, 0, 1, 2);
    sg->setColumnStretch(1, 1);
    left->addWidget(source);
    if (droplet) {
        // Pas de source : les cases passent sous Exécuter, comme dans la boîte de Photoshop
        int prow = 2;
        for (QCheckBox* c : {overrideOpen_, subfolders_, suppressOpen_, suppressProfile_}) pg->addWidget(c, prow++, 0, 1, 2);
        source->hide();
        overrideOpen_->setChecked(st.value(QStringLiteral("overrideOpen"), false).toBool());
    }
    source_->setCurrentIndex(hasOpenFiles && st.value(QStringLiteral("source"), 0).toInt() == 2 ? 2 : 0);
    if (droplet) subfolders_->setChecked(st.value(QStringLiteral("subfolders"), false).toBool());
    else // les cases du traitement par lots s'ouvrent toutes vides ; la première explique ce qu'elle change (PhotoCraft #13668)
        connect(overrideOpen_, &QCheckBox::clicked, this, [this](bool on) {
            const QString key = QStringLiteral("dialogs/batchOverrideOpenSkip");
            if (!on || QSettings().value(key).toBool()) return;
            QMessageBox message(QMessageBox::Information, tr("Traitement par lots"),
                                tr("Avec cette option, seules les étapes « Ouvrir » de l'action ouvrent les fichiers du dossier source. Sans étape « Ouvrir », aucun fichier n'est ouvert."),
                                QMessageBox::Ok, this);
            message.setObjectName(QStringLiteral("batchOverrideOpenMessage"));
            auto* skip = new QCheckBox(tr("Ne plus afficher"));
            message.setCheckBox(skip);
            message.exec();
            if (skip->isChecked()) QSettings().setValue(key, true);
        });
    connect(source_, &QComboBox::currentIndexChanged, this, [this](int i) {
        if (i != 0) { // une autre source oublie le dossier et ses options
            inputDir_.clear();
            for (QCheckBox* c : {overrideOpen_, subfolders_, suppressOpen_, suppressProfile_}) c->setChecked(false);
        }
        updateState();
    });
    if (!hasOpenFiles)
        if (auto* model = qobject_cast<QStandardItemModel*>(source_->model())) model->item(2)->setEnabled(false);

    // Destination
    auto* dest = new QGroupBox(tr("Destination"));
    auto* dg = new QGridLayout(dest);
    destination_ = new QComboBox;
    destination_->setObjectName(QStringLiteral("batchDestination"));
    destination_->addItems({tr("Sans"), tr("Enregistrer et fermer"), tr("Dossier")});
    destination_->setCurrentIndex(std::clamp(st.value(QStringLiteral("destination"), 0).toInt(), 0, 2));
    dg->addWidget(destination_, 0, 0, 1, 2);
    if (!droplet) outputDir_ = st.value(QStringLiteral("outputDir")).toString(); // un droplet demande son dossier (PhotoCraft #15872)
    connect(chooser(dg, 1, outputLabel_, chooseOutput_, "batchChooseOutput"), &QPushButton::clicked, this, [this] {
        QString start = outputDir_;
        if (droplet_ && !QFileInfo(start).isDir()) {
            start = QFileInfo(outputDir_).absolutePath();
            if (outputDir_.isEmpty() || !QFileInfo(start).isDir()) start = lastFolder();
        }
        const QString d = QFileDialog::getExistingDirectory(this, droplet_ ? tr("Choisissez un dossier pour la sortie du droplet…") : tr("Choisir un dossier de destination"), start);
        if (d.isEmpty()) return;
        outputDir_ = d;
        updateState();
    });
    overrideSave_ = new QCheckBox(tr("Priorité sur les instructions « Enregistrer sous » des actions"));
    overrideSave_->setObjectName(QStringLiteral("batchOverrideSave"));
    dg->addWidget(overrideSave_, 2, 0, 1, 2);
    connect(destination_, &QComboBox::currentIndexChanged, this, &BatchDialog::updateState);

    // Dénomination des fichiers : six listes modifiables (un texte saisi entre tel quel dans le nom)
    auto* naming = new QGroupBox(tr("Dénomination des fichiers"));
    naming_ = naming;
    auto* ng = new QGridLayout(naming);
    example_ = new QLabel;
    example_->setObjectName(QStringLiteral("batchExample"));
    ng->addWidget(example_, 0, 0, 1, 2);
    const QStringList labels = namingLabels();
    const QStringList saved = st.value(QStringLiteral("naming")).toStringList();
    for (int k = 0; k < 6; ++k) {
        auto* c = new QComboBox;
        c->setObjectName(QStringLiteral("batchName%1").arg(k));
        c->setEditable(true);
        c->addItems(labels);
        c->addItem(QString()); // vide : rien
        QString value = k < saved.size() ? saved[k] : k == 0 ? labels[0] : k == 1 ? labels[16] : QString();
        c->setCurrentText(value);
        ng->addWidget(c, 1 + k / 2, k % 2);
        parts_.push_back(c);
        connect(c, &QComboBox::currentTextChanged, this, &BatchDialog::updateExample);
    }
    auto* serialRow = new QHBoxLayout;
    serial_ = new QSpinBox;
    serial_->setObjectName(QStringLiteral("batchSerial"));
    serial_->setRange(1, 99999);
    serial_->setValue(st.value(QStringLiteral("serial"), 1).toInt());
    serialRow->addWidget(new QLabel(tr("N° de série de départ :")));
    serialRow->addWidget(serial_);
    serialRow->addStretch();
    ng->addLayout(serialRow, 4, 0, 1, 2);
    auto* compat = new QHBoxLayout;
    compat->addWidget(new QLabel(tr("Compatibilité :")));
    windows_ = new QCheckBox(tr("Windows"));
    mac_ = new QCheckBox(tr("Mac OS"));
    unix_ = new QCheckBox(tr("Unix"));
    windows_->setChecked(st.value(QStringLiteral("windows"), true).toBool());
    mac_->setChecked(st.value(QStringLiteral("mac"), false).toBool());
    unix_->setChecked(st.value(QStringLiteral("unix"), false).toBool());
    for (QCheckBox* c : {windows_, mac_, unix_}) compat->addWidget(c);
    compat->addStretch();
    ng->addLayout(compat, 5, 0, 1, 2);
    dg->addWidget(naming, 3, 0, 1, 2);
    dg->setColumnStretch(1, 1);
    connect(serial_, &QSpinBox::valueChanged, this, &BatchDialog::updateExample);
    left->addWidget(dest);

    // Erreurs
    auto* errors = new QGroupBox(tr("Erreurs"));
    auto* eg = new QGridLayout(errors);
    errors_ = new QComboBox;
    errors_->setObjectName(QStringLiteral("batchErrors"));
    errors_->addItems({tr("Arrêter pour les erreurs"), tr("Consigner les erreurs dans un fichier")});
    errors_->setCurrentIndex(st.value(QStringLiteral("errors"), 0).toInt() == 1 ? 1 : 0);
    eg->addWidget(errors_, 0, 0, 1, 2);
    logFile_ = st.value(QStringLiteral("logFile")).toString();
    auto* saveLog = new QPushButton(tr("Enregistrer sous…"));
    saveLog->setObjectName(QStringLiteral("batchChooseLog"));
    chooseLog_ = saveLog;
    logLabel_ = new QLabel;
    eg->addWidget(saveLog, 1, 0);
    eg->addWidget(logLabel_, 1, 1);
    eg->setColumnStretch(1, 1);
    connect(saveLog, &QPushButton::clicked, this, [this] {
        const QString f = QFileDialog::getSaveFileName(this, tr("Enregistrer sous"), logFile_.isEmpty() ? QStringLiteral("Erreurs.txt") : logFile_,
                                                       tr("Texte (*.txt)"));
        if (f.isEmpty()) return;
        logFile_ = f;
        updateState();
    });
    connect(errors_, &QComboBox::currentIndexChanged, this, &BatchDialog::updateState);
    left->addWidget(errors);

    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, Qt::Vertical);
    outer->addWidget(box, 0, Qt::AlignTop);
    connect(box, &QDialogButtonBox::accepted, this, [this, box] {
        Q_UNUSED(box);
        const BatchSettings s = settings();
        // Un dossier qui manque se dit ; la boîte reste ouverte avec ses choix (PhotoCraft #13669)
        const bool noSource = !droplet_ && s.source == BatchSettings::Source::Folder && s.inputDir.trimmed().isEmpty();
        if (noSource || (!droplet_ && s.destination == BatchSettings::Destination::Folder && s.outputDir.trimmed().isEmpty())) {
            QMessageBox::warning(this, tr("Traitement par lots"), noSource ? tr("Vous devez choisir un dossier source.") : tr("Vous devez choisir un dossier de destination."));
            return;
        }
        QSettings st;
        st.beginGroup(droplet_ ? QStringLiteral("droplet") : QStringLiteral("batch"));
        if (droplet_) {
            st.setValue(QStringLiteral("overrideOpen"), s.overrideOpen);
            st.setValue(QStringLiteral("subfolders"), s.subfolders);
        }
        st.setValue(QStringLiteral("set"), s.set);
        st.setValue(QStringLiteral("action"), s.action);
        st.setValue(QStringLiteral("source"), static_cast<int>(s.source));
        st.setValue(QStringLiteral("inputDir"), s.inputDir);
        st.setValue(QStringLiteral("destination"), static_cast<int>(s.destination));
        // Le dossier de destination du traitement par lots est retenu après un traitement réussi (runBatch)
        QStringList names;
        for (QComboBox* c : parts_) names << c->currentText();
        st.setValue(QStringLiteral("naming"), names);
        st.setValue(QStringLiteral("serial"), s.startSerial);
        st.setValue(QStringLiteral("windows"), s.compat.windows);
        st.setValue(QStringLiteral("mac"), s.compat.mac);
        st.setValue(QStringLiteral("unix"), s.compat.unixLike);
        st.setValue(QStringLiteral("errors"), s.logErrors ? 1 : 0);
        st.setValue(QStringLiteral("logFile"), s.logFile);
        accept();
    });
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    for (QCheckBox* c : {windows_, mac_, unix_}) connect(c, &QCheckBox::toggled, this, &BatchDialog::updateExample);
    updateState();
}

void BatchDialog::fillActions()
{
    action_->clear();
    const int s = set_->currentIndex();
    if (s >= 0 && s < static_cast<int>(sets_.size()))
        for (const img::Action& a : sets_[static_cast<size_t>(s)].actions) action_->addItem(QString::fromStdString(a.name));
}

void BatchDialog::apply(const img::atn::BatchStep& step)
{
    for (size_t s = 0; s < sets_.size(); ++s) {
        if (!step.set.empty() && sets_[s].name != step.set) continue;
        const auto a = std::ranges::find(sets_[s].actions, step.action, &img::Action::name);
        if (a == sets_[s].actions.end()) continue;
        set_->setCurrentIndex(static_cast<int>(s));
        action_->setCurrentIndex(static_cast<int>(a - sets_[s].actions.begin()));
        break;
    }
    source_->setCurrentIndex(0);
    inputDir_ = QString::fromStdString(step.input), outputDir_ = QString::fromStdString(step.output);
    overrideOpen_->setChecked(step.overrideOpen), subfolders_->setChecked(step.subfolders);
    suppressOpen_->setChecked(step.quietOpen), suppressProfile_->setChecked(step.quietProfiles);
    destination_->setCurrentIndex(static_cast<int>(step.to));
    overrideSave_->setChecked(step.overrideSave);
    const QStringList labels = namingLabels();
    for (size_t k = 0; k < parts_.size(); ++k) {
        const bool given = k < step.naming.size() && step.naming[k].kind != img::BatchName::None;
        parts_[k]->setCurrentText(!given ? QString() : step.naming[k].kind == img::BatchName::Text ? QString::fromStdString(step.naming[k].text) : labels[static_cast<int>(step.naming[k].kind)]);
    }
    serial_->setValue(step.startSerial);
    windows_->setChecked(step.compat.windows), mac_->setChecked(step.compat.mac), unix_->setChecked(step.compat.unixLike);
    errors_->setCurrentIndex(0);
    updateState();
}

void BatchDialog::setDropletPath(const QString& path)
{
    dropletPath_ = path;
    updateState();
}

void BatchDialog::updateState()
{
    const bool folder = !droplet_ && source_->currentIndex() == 0;
    // Un dossier se montre avec le séparateur final, comme dans Photoshop
    const auto folderLabel = [](const QString& path) {
        const QString shown = QDir::toNativeSeparators(path);
        return shown.isEmpty() || shown.endsWith(QDir::separator()) ? shown : shown + QDir::separator();
    };
    chooseInput_->setEnabled(folder);
    inputLabel_->setText(folder ? folderLabel(inputDir_) : QString());
    for (QCheckBox* c : {overrideOpen_, subfolders_, suppressOpen_, suppressProfile_}) c->setVisible(folder || droplet_);
    if (dropletLabel_) dropletLabel_->setText(dropletPath_);
    const bool toFolder = destination_->currentIndex() == 2;
    chooseOutput_->setEnabled(toFolder);
    outputLabel_->setText(!toFolder ? QString() : droplet_ ? folderLabel(outputDir_) : QDir::toNativeSeparators(outputDir_));
    overrideSave_->setEnabled(destination_->currentIndex() != 0);
    naming_->setEnabled(toFolder);
    const bool log = errors_->currentIndex() == 1;
    chooseLog_->setEnabled(log);
    logLabel_->setText(log ? logFile_ : QString());
    // OK : une action et un journal s'il le faut ; un droplet attend aussi ses dossiers, que le traitement par lots réclame à OK
    if (auto* box = findChild<QDialogButtonBox*>())
        box->button(QDialogButtonBox::Ok)->setEnabled(action_->count() > 0 && (!droplet_ || !toFolder || !outputDir_.isEmpty()) &&
                                                      (!log || !logFile_.isEmpty()) && (!droplet_ || !dropletPath_.isEmpty()));
    updateExample();
}

void BatchDialog::updateExample()
{
    const BatchSettings s = settings();
    const QDate today = QDate::currentDate();
    example_->setText(tr("Exemple : %1")
                          .arg(QString::fromStdString(img::batchFileName(s.naming, tr("MonFichier").toStdString(), ".gif", s.startSerial,
                                                                         {today.year(), today.month(), today.day()}, s.compat))));
}

BatchSettings BatchDialog::settings() const
{
    BatchSettings s;
    s.set = set_->currentIndex();
    s.action = action_->currentIndex();
    s.source = droplet_ ? BatchSettings::Source::Files : static_cast<BatchSettings::Source>(std::max(0, source_->currentIndex()));
    s.dropletPath = dropletPath_;
    s.inputDir = inputDir_;
    s.overrideOpen = overrideOpen_->isChecked();
    s.subfolders = subfolders_->isChecked();
    s.suppressOpenDialogs = suppressOpen_->isChecked();
    s.suppressProfileWarnings = suppressProfile_->isChecked();
    s.destination = static_cast<BatchSettings::Destination>(std::max(0, destination_->currentIndex()));
    s.outputDir = outputDir_;
    s.overrideSave = overrideSave_->isChecked();
    s.naming.clear();
    const QStringList labels = namingLabels();
    for (QComboBox* c : parts_) {
        const QString t = c->currentText();
        if (t.isEmpty()) continue;
        const int k = labels.indexOf(t);
        if (k >= 0) s.naming.push_back({static_cast<img::BatchName>(k), {}});
        else s.naming.push_back({img::BatchName::Text, t.toStdString()});
    }
    s.startSerial = serial_->value();
    s.compat = {windows_->isChecked(), mac_->isChecked(), unix_->isChecked()};
    s.logErrors = errors_->currentIndex() == 1;
    s.logFile = logFile_;
    return s;
}

// ---------------------------------------------------------------- droplets

namespace {
const char* destinationKeys[] = {"none", "saveAndClose", "folder"};

QString shellQuote(const QString& s)
{
    QString out = s;
    out.replace(QLatin1Char('\\'), QStringLiteral("\\\\")).replace(QLatin1Char('"'), QStringLiteral("\\\""));
    return QLatin1Char('"') + out + QLatin1Char('"');
}

#if !defined(Q_OS_WIN) && !defined(Q_OS_MACOS)
// Une valeur d'une entrée de bureau, sur sa ligne
QString desktopValue(QString s)
{
    return s.replace(QLatin1Char('\\'), QStringLiteral("\\\\")).replace(QLatin1Char('\n'), QStringLiteral("\\n")).replace(QLatin1Char('\r'), QStringLiteral("\\r"))
        .replace(QLatin1Char('\t'), QStringLiteral("\\t"));
}

// Un mot de sa ligne Exec : entre guillemets, « " ` $ \ » précédés d'une barre oblique et « % » doublé (PhotoCraft #25039)
QString execWord(const QString& s)
{
    QString out;
    for (const QChar c : s) {
        if (QStringLiteral("\"`$\\").contains(c)) out += QLatin1Char('\\');
        out += c;
        if (c == QLatin1Char('%')) out += c;
    }
    return desktopValue(QLatin1Char('"') + out + QLatin1Char('"'));
}

// La ligne Exec d'un lanceur : l'AppImage en cours, dont le programme est dans un dossier qui part avec elle, ou le Flatpak, dont
// le chemin ne dit rien au gestionnaire de fichiers ; sinon le programme lui-même (PhotoCraft #25039)
QString execLine(const QString& program, const QString& droplet)
{
    const QString last = QStringLiteral(" --droplet ") + execWord(droplet) + QStringLiteral(" %F");
    if (const QString id = qEnvironmentVariable("FLATPAK_ID"); !id.isEmpty())
        return QStringLiteral("flatpak run --file-forwarding ") + execWord(id) + QStringLiteral(" --droplet ") + execWord(droplet) + QStringLiteral(" @@ %F @@");
    const QFileInfo image(qEnvironmentVariable("APPIMAGE"));
    return execWord(image.isFile() && image.isExecutable() ? image.absoluteFilePath() : program) + last;
}
#endif
} // namespace

QByteArray shellLink(const QString& target, const QString& arguments)
{
    constexpr qsizetype kTarget = 260;
    if (target.isEmpty() || target.size() >= kTarget || arguments.size() > 0xffff) return {};
    QByteArray out;
    const auto put = [&](uint32_t v, int bytes) {
        for (int i = 0; i < bytes; ++i) out += static_cast<char>(v >> (8 * i));
    };
    // En-tête : sa taille, son identifiant, les options (arguments, Unicode, cible dans un bloc d'environnement), puis des zéros autour
    // de l'affichage normal
    put(0x4c, 4);
    out += QByteArray::fromHex("0114020000000000c000000000000046");
    put(0x20 | 0x80 | 0x200, 4);
    out += QByteArray(4 + 3 * 8 + 4 + 4, '\0');
    put(1, 4);
    out += QByteArray(2 + 2 + 4 + 4, '\0');
    put(static_cast<uint32_t>(arguments.size()), 2);
    for (const QChar c : arguments) put(c.unicode(), 2);
    // La cible : 260 octets ASCII, que l'Explorateur ne lit pas, puis 260 unités UTF-16
    put(0x314, 4);
    put(0xa0000001, 4);
    for (qsizetype i = 0; i < kTarget; ++i) put(i >= target.size() ? 0 : target[i].unicode() < 128 ? target[i].unicode() : '?', 1);
    for (qsizetype i = 0; i < kTarget; ++i) put(i < target.size() ? target[i].unicode() : 0, 2);
    put(0, 4);
    return out;
}

bool writeDroplet(const BatchSettings& s, const img::Action& action, const QString& program, QString& launcher, QString& error, const std::vector<img::ActionSet>& library)
{
    QString path = s.dropletPath;
    if (path.isEmpty()) {
        error = QObject::tr("Choisissez où enregistrer le droplet.");
        return false;
    }
    // L'action, au format des actions d'Imagine (un ensemble d'une action), puis les ensembles de celles qu'elle appelle
    std::vector<img::ActionSet> sets{{action.name, {action}}};
    sets.insert(sets.end(), library.begin(), library.end());
    const QJsonDocument actions = QJsonDocument::fromJson(QByteArray::fromStdString(img::actionsToJson(sets)));
    QJsonObject options{{QStringLiteral("overrideOpen"), s.overrideOpen},
                        {QStringLiteral("includeSubfolders"), s.subfolders},
                        {QStringLiteral("suppressOpenOptions"), s.suppressOpenDialogs},
                        {QStringLiteral("suppressWarnings"), s.suppressProfileWarnings},
                        {QStringLiteral("destination"), QLatin1String(destinationKeys[static_cast<int>(s.destination)])},
                        {QStringLiteral("overrideSaveAs"), s.overrideSave},
                        {QStringLiteral("startSerial"), s.startSerial},
                        {QStringLiteral("compatibility"), QJsonArray{s.compat.windows, s.compat.mac, s.compat.unixLike}},
                        {QStringLiteral("errors"), s.logErrors ? QStringLiteral("log") : QStringLiteral("stop")}};
    // Le dossier de destination ne sert qu'à un droplet « Dossier » ; le journal, qu'à « Consigner »
    if (s.destination == BatchSettings::Destination::Folder) options.insert(QStringLiteral("output"), s.outputDir);
    if (s.logErrors) options.insert(QStringLiteral("errorLog"), s.logFile);
    QJsonArray naming;
    for (const img::BatchNamePart& p : s.naming)
        naming.append(QJsonObject{{QStringLiteral("kind"), static_cast<int>(p.kind)}, {QStringLiteral("text"), QString::fromStdString(p.text)}});
    options.insert(QStringLiteral("naming"), naming);
    const QJsonObject root{{QStringLiteral("imagineDroplet"), 1},
                           {QStringLiteral("name"), QString::fromStdString(action.name)},
                           {QStringLiteral("actions"), actions.object()},
                           {QStringLiteral("options"), options}};
    QSaveFile out(path);
    const QByteArray bytes = QJsonDocument(root).toJson(QJsonDocument::Indented);
    if (!out.open(QIODevice::WriteOnly) || out.write(bytes) != bytes.size() || !out.commit()) {
        error = out.errorString();
        return false;
    }
    // Le lanceur : y déposer des fichiers lance Imagine sur eux
    const QString absolute = QFileInfo(path).absoluteFilePath();
    [[maybe_unused]] const QString stem = absolute.chopped(QFileInfo(absolute).suffix().size() + 1);
    QByteArray text;
#if defined(Q_OS_WIN)
    // Un raccourci reçoit les fichiers déposés tels quels ; dans un .cmd, « a&calc&b.png » lançait calc (PhotoCraft #13718)
    launcher = absolute + QStringLiteral(".lnk");
    text = shellLink(QDir::toNativeSeparators(program), QStringLiteral("--droplet \"%1\"").arg(QDir::toNativeSeparators(absolute)));
    if (text.isEmpty()) {
        error = QObject::tr("Le droplet est enregistré, mais son lanceur n'a pas pu être écrit : %1").arg(QObject::tr("le chemin est trop long pour un raccourci."));
        launcher.clear();
        return true;
    }
#elif defined(Q_OS_MACOS)
    launcher = stem + QStringLiteral(".command");
    text = QStringLiteral("#!/bin/sh\n# Droplet d'Imagine : exécute l'action sur les fichiers déposés.\nexec %1 --droplet %2 \"$@\"\n").arg(shellQuote(program), shellQuote(absolute)).toUtf8();
#else
    launcher = stem + QStringLiteral(".desktop");
    text = QStringLiteral("[Desktop Entry]\nType=Application\nName=%1\nComment=Droplet d'Imagine : exécute l'action sur les fichiers déposés.\n"
                          "Exec=%2\nIcon=imagine\nTerminal=false\n")
               .arg(desktopValue(QFileInfo(absolute).completeBaseName()), execLine(program, absolute))
               .toUtf8();
#endif
    QFile shim(launcher);
    if (!shim.open(QIODevice::WriteOnly | QIODevice::Truncate) || shim.write(text) != text.size()) {
        error = QObject::tr("Le droplet est enregistré, mais son lanceur n'a pas pu être écrit : %1").arg(shim.errorString());
        launcher.clear();
        return true;
    }
    shim.close();
    shim.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner); // pour soi seul (PhotoCraft #8870)
    return true;
}

std::optional<BatchSettings> readDroplet(const QString& path, QString& error, bool anyFolder)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        error = f.errorString();
        return std::nullopt;
    }
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    if (!root.contains(QStringLiteral("imagineDroplet"))) {
        error = QObject::tr("« %1 » n'est pas un droplet d'Imagine.").arg(QFileInfo(path).fileName());
        return std::nullopt;
    }
    const auto sets = img::actionsFromJson(QJsonDocument(root.value(QStringLiteral("actions")).toObject()).toJson(QJsonDocument::Compact).toStdString());
    if (!sets || sets->empty() || sets->front().actions.empty()) {
        error = QObject::tr("L'action du droplet est illisible.");
        return std::nullopt;
    }
    BatchSettings s;
    s.dropletPath = path;
    s.droplet = sets->front().actions.front();
    s.dropletLibrary.assign(sets->begin() + 1, sets->end());
    s.source = BatchSettings::Source::Files;
    const QJsonObject o = root.value(QStringLiteral("options")).toObject();
    s.overrideOpen = o.value(QStringLiteral("overrideOpen")).toBool();
    s.subfolders = o.value(QStringLiteral("includeSubfolders")).toBool();
    s.suppressOpenDialogs = o.value(QStringLiteral("suppressOpenOptions")).toBool();
    s.suppressProfileWarnings = o.value(QStringLiteral("suppressWarnings")).toBool();
    const QString dest = o.value(QStringLiteral("destination")).toString(QStringLiteral("folder"));
    for (int i = 0; i < 3; ++i)
        if (dest == QLatin1String(destinationKeys[i])) s.destination = static_cast<BatchSettings::Destination>(i);
    s.outputDir = o.value(QStringLiteral("output")).toString();
    s.overrideSave = o.value(QStringLiteral("overrideSaveAs")).toBool();
    s.startSerial = std::max(1, o.value(QStringLiteral("startSerial")).toInt(1));
    if (const QJsonArray c = o.value(QStringLiteral("compatibility")).toArray(); c.size() == 3) s.compat = {c[0].toBool(), c[1].toBool(), c[2].toBool()};
    if (o.contains(QStringLiteral("naming"))) {
        s.naming.clear();
        for (const QJsonValue& v : o.value(QStringLiteral("naming")).toArray()) {
            const int kind = v.toObject().value(QStringLiteral("kind")).toInt(static_cast<int>(img::BatchName::None));
            if (kind < 0 || kind > static_cast<int>(img::BatchName::Text)) continue;
            s.naming.push_back({static_cast<img::BatchName>(kind), v.toObject().value(QStringLiteral("text")).toString().toStdString()});
        }
    }
    s.logErrors = o.value(QStringLiteral("errors")).toString() == QLatin1String("log");
    s.logFile = o.value(QStringLiteral("errorLog")).toString();
    // Un droplet « Dossier » sans dossier ne peut rien enregistrer
    if (!anyFolder && s.destination == BatchSettings::Destination::Folder && s.outputDir.isEmpty()) {
        error = QObject::tr("Le droplet n'a pas de dossier de destination.");
        return std::nullopt;
    }
    return s;
}
