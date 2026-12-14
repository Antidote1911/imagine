#include "batchdialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDate>
#include <QDialogButtonBox>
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

BatchDialog::BatchDialog(QWidget* parent, const std::vector<img::ActionSet>& sets, bool hasOpenFiles) : QDialog(parent), sets_(sets)
{
    setObjectName(QStringLiteral("batchDialog"));
    setWindowTitle(tr("Traitement par lots"));
    QSettings st;
    st.beginGroup(QStringLiteral("batch"));
    auto* outer = new QHBoxLayout(this);
    auto* left = new QVBoxLayout;
    outer->addLayout(left, 1);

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
    source_->setCurrentIndex(hasOpenFiles && st.value(QStringLiteral("source"), 0).toInt() == 2 ? 2 : 0);
    subfolders_->setChecked(st.value(QStringLiteral("subfolders"), false).toBool());
    connect(source_, &QComboBox::currentIndexChanged, this, &BatchDialog::updateState);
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
    outputDir_ = st.value(QStringLiteral("outputDir")).toString();
    connect(chooser(dg, 1, outputLabel_, chooseOutput_, "batchChooseOutput"), &QPushButton::clicked, this, [this] {
        const QString d = QFileDialog::getExistingDirectory(this, tr("Choisir un dossier de destination"), outputDir_);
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
        QSettings st;
        st.beginGroup(QStringLiteral("batch"));
        st.setValue(QStringLiteral("set"), s.set);
        st.setValue(QStringLiteral("action"), s.action);
        st.setValue(QStringLiteral("source"), static_cast<int>(s.source));
        st.setValue(QStringLiteral("inputDir"), s.inputDir);
        st.setValue(QStringLiteral("subfolders"), s.subfolders);
        st.setValue(QStringLiteral("destination"), static_cast<int>(s.destination));
        st.setValue(QStringLiteral("outputDir"), s.outputDir);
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

void BatchDialog::updateState()
{
    const bool folder = source_->currentIndex() == 0;
    chooseInput_->setEnabled(folder);
    inputLabel_->setText(folder ? inputDir_ : QString());
    overrideOpen_->setEnabled(folder);
    subfolders_->setEnabled(folder);
    const bool toFolder = destination_->currentIndex() == 2;
    chooseOutput_->setEnabled(toFolder);
    outputLabel_->setText(toFolder ? outputDir_ : QString());
    overrideSave_->setEnabled(destination_->currentIndex() != 0);
    naming_->setEnabled(toFolder);
    const bool log = errors_->currentIndex() == 1;
    chooseLog_->setEnabled(log);
    logLabel_->setText(log ? logFile_ : QString());
    // OK : une action, un dossier source s'il le faut, un dossier de destination s'il le faut, un journal s'il le faut
    if (auto* box = findChild<QDialogButtonBox*>())
        box->button(QDialogButtonBox::Ok)->setEnabled(action_->count() > 0 && (!folder || !inputDir_.isEmpty()) && (!toFolder || !outputDir_.isEmpty()) &&
                                                      (!log || !logFile_.isEmpty()));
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
    s.source = static_cast<BatchSettings::Source>(std::max(0, source_->currentIndex()));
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
