#include "preferences.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QStackedWidget>
#include <QVBoxLayout>

namespace {

QString tr(const char* text)
{
    return QCoreApplication::translate("Preferences", text);
}

// Pages de Photoshop : identifiant de la commande de menu, titre
struct Page {
    const char* id;
    const char* title;
};
constexpr Page kPages[] = {
    {"edit.preferences.general", QT_TRANSLATE_NOOP("Preferences", "Général")},
    {"edit.preferences.integrations", QT_TRANSLATE_NOOP("Preferences", "Intégrations IA")},
    {"edit.preferences.interface", QT_TRANSLATE_NOOP("Preferences", "Interface")},
    {"edit.preferences.workspace", QT_TRANSLATE_NOOP("Preferences", "Espace de travail")},
    {"edit.preferences.tools", QT_TRANSLATE_NOOP("Preferences", "Outils")},
    {"edit.preferences.historyLog", QT_TRANSLATE_NOOP("Preferences", "Journal de l'historique")},
    {"edit.preferences.fileHandling", QT_TRANSLATE_NOOP("Preferences", "Gestion des fichiers")},
    {"edit.preferences.export", QT_TRANSLATE_NOOP("Preferences", "Exportation")},
    {"edit.preferences.performance", QT_TRANSLATE_NOOP("Preferences", "Performances")},
    {"edit.preferences.scratchDisks", QT_TRANSLATE_NOOP("Preferences", "Disques de travail")},
    {"edit.preferences.cursors", QT_TRANSLATE_NOOP("Preferences", "Curseurs")},
    {"edit.preferences.transparencyAndGamut", QT_TRANSLATE_NOOP("Preferences", "Transparence et couleurs non imprimables")},
    {"edit.preferences.unitsAndRulers", QT_TRANSLATE_NOOP("Preferences", "Unités et règles")},
    {"edit.preferences.guidesGridAndSlices", QT_TRANSLATE_NOOP("Preferences", "Repères, grille et tranches")},
    {"edit.preferences.plugIns", QT_TRANSLATE_NOOP("Preferences", "Modules externes")},
    {"edit.preferences.type", QT_TRANSLATE_NOOP("Preferences", "Texte")},
    {"edit.preferences.enhancedControls", QT_TRANSLATE_NOOP("Preferences", "Commandes améliorées")},
};

QCheckBox* check(const QString& text, bool on, bool enabled = true)
{
    auto* c = new QCheckBox(text);
    c->setChecked(on);
    c->setEnabled(enabled);
    return c;
}

QComboBox* greyedCombo(const QStringList& items)
{
    auto* c = new QComboBox;
    c->addItems(items);
    c->setEnabled(false);
    return c;
}

QSpinBox* spin(int min, int max, int value)
{
    auto* s = new QSpinBox;
    s->setRange(min, max);
    s->setValue(value);
    return s;
}

QWidget* page(std::initializer_list<QWidget*> parts)
{
    auto* w = new QWidget;
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(0, 0, 0, 0);
    for (QWidget* p : parts) v->addWidget(p);
    v->addStretch();
    return w;
}

QGroupBox* group(const QString& title, QLayout* content)
{
    auto* g = new QGroupBox(title);
    g->setLayout(content);
    return g;
}

// Page dont aucun réglage n'est encore fait
QWidget* notYet()
{
    auto* l = new QLabel(tr("Les réglages de cette page ne sont pas encore disponibles."));
    l->setEnabled(false);
    return page({l});
}

} // namespace

Preferences Preferences::load()
{
    QSettings s;
    Preferences p;
    p.resetOnQuit = s.value(QStringLiteral("prefs/resetOnQuit"), p.resetOnQuit).toBool();
    p.showTooltips = s.value(QStringLiteral("prefs/showTooltips"), p.showTooltips).toBool();
    p.wheelZooms = s.value(QStringLiteral("prefs/wheelZooms"), p.wheelZooms).toBool();
    p.recentFiles = std::clamp(s.value(QStringLiteral("prefs/recentFiles"), p.recentFiles).toInt(), 0, 100);
    p.historyStates = std::clamp(s.value(QStringLiteral("prefs/historyStates"), p.historyStates).toInt(), 1, 1000);
    p.useGpu = s.value(QStringLiteral("prefs/useGpu"), p.useGpu).toBool();
    return p;
}

void Preferences::save() const
{
    QSettings s;
    s.setValue(QStringLiteral("prefs/resetOnQuit"), resetOnQuit);
    s.setValue(QStringLiteral("prefs/showTooltips"), showTooltips);
    s.setValue(QStringLiteral("prefs/wheelZooms"), wheelZooms);
    s.setValue(QStringLiteral("prefs/recentFiles"), recentFiles);
    s.setValue(QStringLiteral("prefs/historyStates"), historyStates);
    s.setValue(QStringLiteral("prefs/useGpu"), useGpu);
}

QStringList preferencePageIds()
{
    QStringList ids;
    for (const Page& p : kPages) ids << QLatin1String(p.id);
    return ids;
}

bool askPreferences(QWidget* parent, Preferences& prefs, int start)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(tr("Préférences"));
    dlg.resize(880, 520);
    auto* list = new QListWidget;
    list->setFixedWidth(300);
    auto* stack = new QStackedWidget;

    // Général
    bool reset = prefs.resetOnQuit;
    auto* resetButton = new QPushButton(tr("Réinitialiser les préférences à la fermeture"));
    QObject::connect(resetButton, &QPushButton::clicked, &dlg, [&] {
        if (QMessageBox::question(&dlg, tr("Préférences"), tr("Les préférences seront réinitialisées à la fermeture d'Imagine. Continuer ?")) ==
            QMessageBox::Yes)
            reset = true;
    });
    auto* general = new QFormLayout;
    general->addRow(tr("Sélecteur de couleurs :"), greyedCombo({tr("Adobe")}));
    general->addRow(tr("Sélecteur de couleurs HUD :"), greyedCombo({tr("Bande de teinte")}));
    general->addRow(tr("Interpolation de l'image :"), greyedCombo({tr("Bicubique automatique")}));
    auto* generalOptions = new QVBoxLayout;
    generalOptions->addWidget(check(tr("Mettre à jour automatiquement les documents ouverts"), false, false));
    generalOptions->addWidget(check(tr("Signal sonore à la fin"), false, false));
    generalOptions->addWidget(check(tr("Exporter le presse-papiers"), true, false));
    generalOptions->addWidget(check(tr("Utiliser Maj pour changer d'outil"), true, false));
    generalOptions->addWidget(check(tr("Redimensionner l'image lors du placement"), true, false));
    generalOptions->addWidget(resetButton);
    stack->addWidget(page({group(QString(), general), group(tr("Options"), generalOptions)}));

    stack->addWidget(notYet()); // Intégrations IA

    // Interface
    auto* look = new QFormLayout;
    look->addRow(tr("Thème de couleur :"), greyedCombo({tr("Sombre")}));
    look->addRow(tr("Langue de l'interface :"), greyedCombo({tr("Français")}));
    look->addRow(tr("Taille du texte de l'interface :"), greyedCombo({tr("Petite")}));
    stack->addWidget(page({group(tr("Apparence"), look)}));

    stack->addWidget(notYet()); // Espace de travail

    // Outils
    auto* tooltips = check(tr("Afficher les info-bulles"), prefs.showTooltips);
    auto* wheel = check(tr("Zoom avec la molette de défilement"), prefs.wheelZooms);
    auto* tools = new QVBoxLayout;
    tools->addWidget(tooltips);
    tools->addWidget(check(tr("Activer les gestes"), false, false));
    tools->addWidget(check(tr("Zoom animé"), true, false));
    tools->addWidget(check(tr("Le zoom redimensionne les fenêtres"), false, false));
    tools->addWidget(wheel);
    tools->addWidget(check(tr("Zoomer sur le point cliqué"), true, false));
    tools->addWidget(check(tr("Activer le zoom par glissement"), true, false));
    stack->addWidget(page({group(tr("Options"), tools)}));

    stack->addWidget(notYet()); // Journal de l'historique

    // Gestion des fichiers
    auto* recent = spin(0, 100, prefs.recentFiles);
    recent->setSuffix(tr(" fichiers"));
    auto* files = new QFormLayout;
    files->addRow(tr("Extension de fichier :"), greyedCombo({tr("Minuscules")}));
    files->addRow(tr("La liste des fichiers récents contient :"), recent);
    stack->addWidget(page({group(tr("Options d'enregistrement des fichiers"), files)}));

    stack->addWidget(notYet()); // Exportation

    // Performances
    auto* history = spin(1, 1000, prefs.historyStates);
    auto* cache = new QFormLayout;
    cache->addRow(tr("États d'historique :"), history);
    auto* gpu = check(tr("Utiliser le processeur graphique"), prefs.useGpu);
    auto* gpuBox = new QVBoxLayout;
    gpuBox->addWidget(gpu);
    auto* gpuNote = new QLabel(tr("Prend effet au prochain lancement d'Imagine."));
    gpuNote->setEnabled(false);
    gpuBox->addWidget(gpuNote);
    stack->addWidget(page({group(tr("Historique et cache"), cache), group(tr("Paramètres du processeur graphique"), gpuBox)}));

    stack->addWidget(notYet()); // Disques de travail

    // Curseurs
    auto* cursors = new QFormLayout;
    cursors->addRow(tr("Curseurs de peinture :"), greyedCombo({tr("Pointe normale")}));
    cursors->addRow(tr("Autres curseurs :"), greyedCombo({tr("Standard")}));
    stack->addWidget(page({group(QString(), cursors)}));

    // Transparence et couleurs non imprimables
    auto* grid = new QFormLayout;
    grid->addRow(tr("Taille de la grille :"), greyedCombo({tr("Moyenne")}));
    grid->addRow(tr("Couleurs de la grille :"), greyedCombo({tr("Clair")}));
    stack->addWidget(page({group(tr("Paramètres de transparence"), grid)}));

    // Unités et règles
    auto* units = new QFormLayout;
    units->addRow(tr("Règles :"), greyedCombo({tr("Pixels")}));
    units->addRow(tr("Texte :"), greyedCombo({tr("Points")}));
    stack->addWidget(page({group(tr("Unités"), units)}));

    for (int k = 13; k < static_cast<int>(std::size(kPages)); ++k) stack->addWidget(notYet());
    for (const Page& p : kPages) list->addItem(QCoreApplication::translate("Preferences", p.title));
    QObject::connect(list, &QListWidget::currentRowChanged, stack, &QStackedWidget::setCurrentIndex);
    list->setCurrentRow(std::clamp(start, 0, list->count() - 1));

    // Boutons de droite, comme dans Photoshop : OK, Annuler, Précédent, Suivant
    auto* buttons = new QDialogButtonBox(Qt::Vertical);
    buttons->addButton(QDialogButtonBox::Ok);
    buttons->addButton(QDialogButtonBox::Cancel)->setText(tr("Annuler"));
    QPushButton* previous = buttons->addButton(tr("Précédent"), QDialogButtonBox::ActionRole);
    QPushButton* next = buttons->addButton(tr("Suivant"), QDialogButtonBox::ActionRole);
    QObject::connect(previous, &QPushButton::clicked, list, [list] { list->setCurrentRow(std::max(0, list->currentRow() - 1)); });
    QObject::connect(next, &QPushButton::clicked, list, [list] { list->setCurrentRow(std::min(list->count() - 1, list->currentRow() + 1)); });
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    auto* row = new QHBoxLayout(&dlg);
    row->addWidget(list);
    row->addWidget(stack, 1);
    row->addWidget(buttons);
    if (dlg.exec() != QDialog::Accepted) return false;
    prefs.resetOnQuit = reset;
    prefs.showTooltips = tooltips->isChecked();
    prefs.wheelZooms = wheel->isChecked();
    prefs.recentFiles = recent->value();
    prefs.historyStates = history->value();
    prefs.useGpu = gpu->isChecked();
    return true;
}
