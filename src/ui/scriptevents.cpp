#include "scriptevents.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QSettings>
#include <QVBoxLayout>
#include <algorithm>

const std::vector<std::pair<QString, QString>>& scriptEventList()
{
    static const std::vector<std::pair<QString, QString>> list{
        {QStringLiteral("startApplication"), QObject::tr("Démarrer l'application")},
        {QStringLiteral("newDocument"), QObject::tr("Nouveau document")},
        {QStringLiteral("openDocument"), QObject::tr("Ouvrir un document")},
        {QStringLiteral("saveDocument"), QObject::tr("Enregistrer le document")},
        {QStringLiteral("closeDocument"), QObject::tr("Fermer le document")},
        {QStringLiteral("print"), QObject::tr("Imprimer le document")},
        {QStringLiteral("export"), QObject::tr("Exporter le document")},
        {QStringLiteral("everything"), QObject::tr("Tout")},
    };
    return list;
}

namespace {
QString eventLabel(const QString& id)
{
    for (const auto& [e, label] : scriptEventList())
        if (e == id) return label;
    return id;
}
} // namespace

ScriptEvents ScriptEvents::load()
{
    const QSettings st;
    ScriptEvents out;
    out.enabled = st.value(QStringLiteral("scriptEvents/enabled"), false).toBool();
    const QJsonArray list = QJsonDocument::fromJson(st.value(QStringLiteral("scriptEvents/bindings")).toByteArray()).array();
    for (const QJsonValue& v : list) {
        const QJsonObject o = v.toObject();
        ScriptBinding b{o.value(QStringLiteral("event")).toString(), o.value(QStringLiteral("script")).toString(), o.value(QStringLiteral("set")).toString(),
                        o.value(QStringLiteral("action")).toString(), o.value(QStringLiteral("name")).toString()};
        if (!b.event.isEmpty() && (!b.script.isEmpty() || !b.action.isEmpty())) out.bindings.push_back(std::move(b));
    }
    return out;
}

void ScriptEvents::save() const
{
    QJsonArray list;
    for (const ScriptBinding& b : bindings)
        list.append(QJsonObject{{QStringLiteral("event"), b.event},
                                {QStringLiteral("script"), b.script},
                                {QStringLiteral("set"), b.set},
                                {QStringLiteral("action"), b.action},
                                {QStringLiteral("name"), b.name}});
    QSettings st;
    st.setValue(QStringLiteral("scriptEvents/enabled"), enabled);
    st.setValue(QStringLiteral("scriptEvents/bindings"), QJsonDocument(list).toJson(QJsonDocument::Compact));
}

bool ScriptEvents::contains(const ScriptBinding& binding) const
{
    // Un script se compare par le fichier qu'il désigne, quelle que soit l'écriture du chemin
    const auto file = [](const QString& path) {
        const QFileInfo info(path);
        return info.exists() ? info.canonicalFilePath() : QDir::cleanPath(info.absoluteFilePath());
    };
    return std::ranges::any_of(bindings, [&](const ScriptBinding& b) {
        if (b.event != binding.event || b.script.isEmpty() != binding.script.isEmpty()) return false;
        return b.script.isEmpty() ? b.set == binding.set && b.action == binding.action : file(b.script) == file(binding.script);
    });
}

std::vector<ScriptBinding> ScriptEvents::forEvent(const QString& event) const
{
    std::vector<ScriptBinding> out;
    if (!enabled) return out;
    for (const ScriptBinding& b : bindings)
        if (b.event == event || b.event == QLatin1String("everything")) out.push_back(b);
    return out;
}

ScriptEventsDialog::ScriptEventsDialog(QWidget* parent, const std::vector<img::ActionSet>& sets)
    : QDialog(parent), sets_(sets), events_(ScriptEvents::load())
{
    setObjectName(QStringLiteral("scriptEventsDialog"));
    setWindowTitle(tr("Gestionnaire d'événements de script"));
    auto* layout = new QVBoxLayout(this);
    enabled_ = new QCheckBox(tr("Activer les événements pour exécuter les scripts/actions :"));
    enabled_->setObjectName(QStringLiteral("scriptEventsEnabled"));
    enabled_->setChecked(events_.enabled);
    layout->addWidget(enabled_);
    auto* body = new QHBoxLayout;
    layout->addLayout(body);
    auto* left = new QVBoxLayout;
    body->addLayout(left, 1);
    list_ = new QListWidget;
    list_->setObjectName(QStringLiteral("scriptEventsList"));
    list_->setMinimumSize(360, 140);
    left->addWidget(list_);
    auto* form = new QFormLayout;
    left->addLayout(form);
    event_ = new QComboBox;
    event_->setObjectName(QStringLiteral("scriptEvent"));
    for (const auto& [id, label] : scriptEventList()) event_->addItem(label, id);
    form->addRow(tr("Événement d'Imagine :"), event_);
    useScript_ = new QRadioButton(tr("Script :"));
    useScript_->setObjectName(QStringLiteral("scriptEventUseScript"));
    useScript_->setChecked(true);
    script_ = new QComboBox;
    script_->setObjectName(QStringLiteral("scriptEventScript"));
    form->addRow(useScript_, script_);
    setScript({});
    useAction_ = new QRadioButton(tr("Action :"));
    useAction_->setObjectName(QStringLiteral("scriptEventUseAction"));
    auto* actionRow = new QHBoxLayout;
    set_ = new QComboBox;
    set_->setObjectName(QStringLiteral("scriptEventSet"));
    action_ = new QComboBox;
    action_->setObjectName(QStringLiteral("scriptEventAction"));
    for (const img::ActionSet& s : sets_) set_->addItem(QString::fromStdString(s.name));
    actionRow->addWidget(set_, 1);
    actionRow->addWidget(action_, 1);
    form->addRow(useAction_, actionRow);
    auto* side = new QVBoxLayout;
    body->addLayout(side);
    auto* done = new QPushButton(tr("Terminé"));
    done->setObjectName(QStringLiteral("scriptEventsDone"));
    done->setDefault(true);
    auto* remove = new QPushButton(tr("Supprimer"));
    remove->setObjectName(QStringLiteral("scriptEventsRemove"));
    auto* removeAll = new QPushButton(tr("Tout supprimer"));
    removeAll->setObjectName(QStringLiteral("scriptEventsRemoveAll"));
    auto* addButton = new QPushButton(tr("Ajouter"));
    addButton->setObjectName(QStringLiteral("scriptEventsAdd"));
    side->addWidget(done);
    side->addWidget(remove);
    side->addWidget(removeAll);
    side->addStretch(1);
    side->addWidget(addButton);
    auto* hint = new QLabel(tr("Les scripts sont des fichiers JSON ou des listes de commandes, comme pour Fichier › Scripts › Parcourir…"));
    hint->setWordWrap(true);
    layout->addWidget(hint);

    connect(set_, &QComboBox::currentIndexChanged, this, [this] { refreshActions(); });
    connect(useScript_, &QRadioButton::toggled, this, [this] { refreshState(); });
    connect(enabled_, &QCheckBox::toggled, this, [this](bool on) {
        events_.enabled = on;
        events_.save();
        refreshState();
    });
    connect(list_, &QListWidget::currentRowChanged, this, [this] { refreshState(); });
    connect(script_, &QComboBox::activated, this, [this](int row) {
        if (row == script_->count() - 1) browseScript();
    });
    connect(addButton, &QPushButton::clicked, this, [this] { add(); });
    connect(remove, &QPushButton::clicked, this, [this] { removeSelected(); });
    connect(removeAll, &QPushButton::clicked, this, [this] { this->removeAll(); });
    connect(done, &QPushButton::clicked, this, &QDialog::accept);
    refreshActions();
    refreshList();
}

void ScriptEventsDialog::setScript(const QString& path)
{
    scriptPath_ = path;
    script_->clear();
    if (!path.isEmpty()) {
        const QString name = QFileInfo(path).fileName();
        script_->addItem(name.isEmpty() ? path : name, path);
        script_->setItemData(0, path, Qt::ToolTipRole);
        script_->insertSeparator(1);
    }
    script_->addItem(tr("Parcourir…"));
    // Sans script, la liste reste vide : « Parcourir… » n'est jamais la valeur choisie
    script_->setCurrentIndex(path.isEmpty() ? -1 : 0);
}

void ScriptEventsDialog::browseScript()
{
    script_->setCurrentIndex(scriptPath_.isEmpty() ? -1 : 0); // une boîte annulée ne change rien
    // Dans le dossier du script choisi, sinon celui de Fichier › Scripts › Parcourir…
    const QFileInfo current(scriptPath_);
    const QString start = !scriptPath_.isEmpty() && current.dir().exists() ? current.absolutePath() : QSettings().value(QStringLiteral("scripts/lastDir")).toString();
    const QString path = QFileDialog::getOpenFileName(this, tr("Charger"), start, tr("Fichiers de script (*.json *.txt)"));
    if (path.isEmpty()) return;
    QSettings().setValue(QStringLiteral("scripts/lastDir"), QFileInfo(path).absolutePath());
    setScript(path);
}

void ScriptEventsDialog::refreshActions()
{
    action_->clear();
    const int s = set_->currentIndex();
    if (s >= 0 && s < static_cast<int>(sets_.size()))
        for (const img::Action& a : sets_[static_cast<size_t>(s)].actions) action_->addItem(QString::fromStdString(a.name));
    refreshState();
}

void ScriptEventsDialog::refreshList()
{
    list_->clear();
    for (const ScriptBinding& b : events_.bindings) list_->addItem(tr("%1 : %2").arg(eventLabel(b.event), b.name));
    refreshState();
}

void ScriptEventsDialog::refreshState()
{
    // Les réglages ne servent que les événements activés (comme Photoshop)
    const bool on = enabled_->isChecked();
    for (QWidget* w : std::initializer_list<QWidget*>{list_, event_, useScript_, useAction_}) w->setEnabled(on);
    script_->setEnabled(on && useScript_->isChecked());
    set_->setEnabled(on && useAction_->isChecked() && set_->count() > 0);
    action_->setEnabled(on && useAction_->isChecked() && action_->count() > 0);
    findChild<QPushButton*>(QStringLiteral("scriptEventsAdd"))->setEnabled(on);
    findChild<QPushButton*>(QStringLiteral("scriptEventsRemove"))->setEnabled(on && list_->currentRow() >= 0);
    findChild<QPushButton*>(QStringLiteral("scriptEventsRemoveAll"))->setEnabled(on && !events_.bindings.empty());
}

bool ScriptEventsDialog::add()
{
    ScriptBinding b;
    b.event = event_->currentData().toString();
    if (useScript_->isChecked()) {
        b.script = scriptPath_;
        if (b.script.isEmpty()) return false;
        b.name = QFileInfo(b.script).fileName();
    } else {
        if (action_->currentIndex() < 0) return false;
        b.set = set_->currentText();
        b.action = action_->currentText();
        b.name = tr("%1 (%2)").arg(b.action, b.set);
    }
    if (events_.contains(b)) {
        QMessageBox::warning(this, windowTitle(), tr("Cet événement lance déjà ce script ou cette action."));
        return false;
    }
    events_.bindings.push_back(std::move(b));
    // Ajouter active les événements, comme PhotoCraft
    events_.enabled = true;
    events_.save();
    refreshList();
    list_->setCurrentRow(list_->count() - 1);
    return true;
}

void ScriptEventsDialog::removeSelected()
{
    const int row = list_->currentRow();
    if (row < 0 || row >= static_cast<int>(events_.bindings.size())) return;
    events_.bindings.erase(events_.bindings.begin() + row);
    events_.save();
    refreshList();
}

void ScriptEventsDialog::removeAll()
{
    events_.bindings.clear();
    events_.save();
    refreshList();
}
