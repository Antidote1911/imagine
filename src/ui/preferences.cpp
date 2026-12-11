#include "preferences.h"
#include "colorpicker.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QDoubleSpinBox>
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
#include <QRadioButton>
#include <QSettings>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStandardItemModel>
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
    p.quickFormat = std::clamp(s.value(QStringLiteral("prefs/quickFormat"), p.quickFormat).toInt(), 0, 2);
    p.quickTransparency = s.value(QStringLiteral("prefs/quickTransparency"), p.quickTransparency).toBool();
    p.quickSmaller = s.value(QStringLiteral("prefs/quickSmaller"), p.quickSmaller).toBool();
    p.quickQuality = std::clamp(s.value(QStringLiteral("prefs/quickQuality"), p.quickQuality).toInt(), 1, 100);
    p.quickAskLocation = s.value(QStringLiteral("prefs/quickAskLocation"), p.quickAskLocation).toBool();
    p.quickCopyright = s.value(QStringLiteral("prefs/quickCopyright"), p.quickCopyright).toBool();
    p.quickSrgb = s.value(QStringLiteral("prefs/quickSrgb"), p.quickSrgb).toBool();
    p.useGpu = s.value(QStringLiteral("prefs/useGpu"), p.useGpu).toBool();
    p.guideColor = s.value(QStringLiteral("prefs/guideColor"), p.guideColor).value<QColor>();
    p.guideStyle = std::clamp(s.value(QStringLiteral("prefs/guideStyle"), p.guideStyle).toInt(), 0, 1);
    p.gridColor = s.value(QStringLiteral("prefs/gridColor"), p.gridColor).value<QColor>();
    p.gridStyle = std::clamp(s.value(QStringLiteral("prefs/gridStyle"), p.gridStyle).toInt(), 0, 2);
    p.gridEvery = std::clamp(s.value(QStringLiteral("prefs/gridEvery"), p.gridEvery).toDouble(), 0.001, 100000.0);
    p.gridUnit = std::clamp(s.value(QStringLiteral("prefs/gridUnit"), p.gridUnit).toInt(), 0, 6);
    p.subdivisions = std::clamp(s.value(QStringLiteral("prefs/subdivisions"), p.subdivisions).toInt(), 1, 100);
    p.sliceColor = s.value(QStringLiteral("prefs/sliceColor"), p.sliceColor).value<QColor>();
    p.smartGuideColor = s.value(QStringLiteral("prefs/smartGuideColor"), p.smartGuideColor).value<QColor>();
    p.showSliceNumbers = s.value(QStringLiteral("prefs/showSliceNumbers"), p.showSliceNumbers).toBool();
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
    s.setValue(QStringLiteral("prefs/quickFormat"), quickFormat);
    s.setValue(QStringLiteral("prefs/quickTransparency"), quickTransparency);
    s.setValue(QStringLiteral("prefs/quickSmaller"), quickSmaller);
    s.setValue(QStringLiteral("prefs/quickQuality"), quickQuality);
    s.setValue(QStringLiteral("prefs/quickAskLocation"), quickAskLocation);
    s.setValue(QStringLiteral("prefs/quickCopyright"), quickCopyright);
    s.setValue(QStringLiteral("prefs/quickSrgb"), quickSrgb);
    s.setValue(QStringLiteral("prefs/useGpu"), useGpu);
    s.setValue(QStringLiteral("prefs/guideColor"), guideColor);
    s.setValue(QStringLiteral("prefs/guideStyle"), guideStyle);
    s.setValue(QStringLiteral("prefs/gridColor"), gridColor);
    s.setValue(QStringLiteral("prefs/gridStyle"), gridStyle);
    s.setValue(QStringLiteral("prefs/gridEvery"), gridEvery);
    s.setValue(QStringLiteral("prefs/gridUnit"), gridUnit);
    s.setValue(QStringLiteral("prefs/subdivisions"), subdivisions);
    s.setValue(QStringLiteral("prefs/sliceColor"), sliceColor);
    s.setValue(QStringLiteral("prefs/smartGuideColor"), smartGuideColor);
    s.setValue(QStringLiteral("prefs/showSliceNumbers"), showSliceNumbers);
}

double Preferences::gridPixels(double extent) const
{
    // Longueurs physiques à 72 ppi, comme un document de Photoshop à 72 ppi
    static const double perUnit[6] = {1, 72, 72 / 2.54, 72 / 25.4, 1, 12};
    const double px = gridUnit == 6 ? extent * gridEvery / 100 : gridEvery * perUnit[std::clamp(gridUnit, 0, 5)];
    return std::max(px, 0.5);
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

    // Exportation
    auto* quickFormat = new QComboBox;
    quickFormat->setObjectName(QStringLiteral("prefsQuickFormat"));
    quickFormat->addItems({QStringLiteral("PNG"), QStringLiteral("JPG"), QStringLiteral("GIF"), QStringLiteral("SVG")});
    if (auto* model = qobject_cast<QStandardItemModel*>(quickFormat->model())) model->item(3)->setEnabled(false);
    quickFormat->setCurrentIndex(prefs.quickFormat);
    auto* quickTransparency = check(tr("Transparence"), prefs.quickTransparency);
    auto* quickSmaller = check(tr("Fichier plus petit (8 bits)"), prefs.quickSmaller);
    auto* quickQuality = spin(1, 100, prefs.quickQuality);
    quickQuality->setObjectName(QStringLiteral("prefsQuickQuality"));
    auto* quickQualityLabel = new QLabel(tr("Qualité :"));
    auto* formatRow = new QHBoxLayout;
    formatRow->addWidget(new QLabel(tr("Format d'exportation rapide :")));
    formatRow->addWidget(quickFormat);
    formatRow->addWidget(quickTransparency);
    formatRow->addWidget(quickSmaller);
    formatRow->addWidget(quickQualityLabel);
    formatRow->addWidget(quickQuality);
    formatRow->addStretch();
    const auto formatShown = [=] {
        const int f = quickFormat->currentIndex();
        quickTransparency->setVisible(f == 0 || f == 2);
        quickSmaller->setVisible(f == 0);
        quickQualityLabel->setVisible(f == 1);
        quickQuality->setVisible(f == 1);
    };
    QObject::connect(quickFormat, &QComboBox::currentIndexChanged, &dlg, formatShown);
    formatShown();
    auto* askLocation = new QRadioButton(tr("Demander où exporter à chaque fois"));
    auto* assetsLocation = new QRadioButton(tr("Exporter les fichiers dans un dossier de ressources à côté du document actuel"));
    assetsLocation->setObjectName(QStringLiteral("prefsQuickAssets"));
    (prefs.quickAskLocation ? askLocation : assetsLocation)->setChecked(true);
    auto* locationGroup = new QButtonGroup(&dlg);
    locationGroup->addButton(askLocation);
    locationGroup->addButton(assetsLocation);
    auto* noMetadata = new QRadioButton(tr("Aucune"));
    auto* copyrightMetadata = new QRadioButton(tr("Copyright et coordonnées"));
    (prefs.quickCopyright ? copyrightMetadata : noMetadata)->setChecked(true);
    auto* metadataGroup = new QButtonGroup(&dlg);
    metadataGroup->addButton(noMetadata);
    metadataGroup->addButton(copyrightMetadata);
    auto* quickSrgb = check(tr("Convertir en sRVB"), prefs.quickSrgb);
    auto* quick = new QVBoxLayout;
    quick->addLayout(formatRow);
    quick->addWidget(new QLabel(tr("Emplacement d'exportation rapide :")));
    quick->addWidget(askLocation);
    quick->addWidget(assetsLocation);
    quick->addWidget(new QLabel(tr("Métadonnées d'exportation rapide :")));
    quick->addWidget(noMetadata);
    quick->addWidget(copyrightMetadata);
    quick->addWidget(new QLabel(tr("Espace colorimétrique d'exportation rapide :")));
    quick->addWidget(quickSrgb);
    auto* exportAs = new QVBoxLayout;
    exportAs->addWidget(check(tr("Utiliser l'ancienne fonction « Exporter sous »"), false, false));
    stack->addWidget(page({group(tr("Exportation rapide"), quick), group(tr("Exporter sous"), exportAs)}));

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

    // Repères, grille et tranches, dans la disposition de Photoshop
    struct Named {
        const char* name;
        QColor color;
    };
    static const Named named[] = {{QT_TRANSLATE_NOOP("Preferences", "Bleu clair"), QColor(74, 132, 255)},
                                  {QT_TRANSLATE_NOOP("Preferences", "Bleu"), QColor(0, 0, 255)},
                                  {QT_TRANSLATE_NOOP("Preferences", "Vert clair"), QColor(74, 255, 74)},
                                  {QT_TRANSLATE_NOOP("Preferences", "Vert"), QColor(0, 255, 0)},
                                  {QT_TRANSLATE_NOOP("Preferences", "Rouge"), QColor(255, 0, 0)},
                                  {QT_TRANSLATE_NOOP("Preferences", "Jaune"), QColor(255, 255, 0)},
                                  {QT_TRANSLATE_NOOP("Preferences", "Magenta"), QColor(255, 0, 255)},
                                  {QT_TRANSLATE_NOOP("Preferences", "Cyan"), QColor(74, 255, 255)},
                                  {QT_TRANSLATE_NOOP("Preferences", "Gris clair"), QColor(192, 192, 192)},
                                  {QT_TRANSLATE_NOOP("Preferences", "Noir"), QColor(0, 0, 0)}};
    // Liste de couleurs : les couleurs nommées de Photoshop, puis « Personnalisée… » (sélecteur de couleurs)
    const auto colorCombo = [&](QColor& target, const char* objName) {
        auto* c = new QComboBox;
        c->setObjectName(QLatin1String(objName));
        for (const Named& n : named) c->addItem(QCoreApplication::translate("Preferences", n.name), n.color);
        c->addItem(tr("Personnalisée…"));
        int found = -1;
        for (int i = 0; i < static_cast<int>(std::size(named)); ++i)
            if (named[i].color == target) found = i;
        if (found < 0) c->setItemData(c->count() - 1, target);
        c->setCurrentIndex(found >= 0 ? found : c->count() - 1);
        QObject::connect(c, &QComboBox::activated, &dlg, [c, &target, &dlg](int i) {
            if (i < c->count() - 1) {
                target = c->itemData(i).value<QColor>();
                return;
            }
            const QColor picked = ColorPickerDialog::getColor(target, &dlg, tr("Couleur"));
            if (picked.isValid()) target = picked;
            c->setItemData(i, target);
        });
        return c;
    };
    auto* guides = new QFormLayout;
    guides->addRow(tr("Couleur :"), colorCombo(prefs.guideColor, "guideColor"));
    auto* guideStyle = new QComboBox;
    guideStyle->addItems({tr("Lignes"), tr("Tirets")});
    guideStyle->setCurrentIndex(prefs.guideStyle);
    QObject::connect(guideStyle, &QComboBox::currentIndexChanged, &dlg, [&prefs](int i) { prefs.guideStyle = i; });
    guides->addRow(tr("Style :"), guideStyle);
    auto* artboard = new QFormLayout;
    artboard->addRow(tr("Couleur :"), greyedCombo({tr("Bleu clair")}));
    artboard->addRow(tr("Style :"), greyedCombo({tr("Lignes")}));
    auto* smart = new QFormLayout;
    smart->addRow(tr("Couleur :"), colorCombo(prefs.smartGuideColor, "smartGuideColor"));
    auto* grid2 = new QFormLayout;
    grid2->addRow(tr("Couleur :"), colorCombo(prefs.gridColor, "gridColor"));
    auto* gridStyle = new QComboBox;
    gridStyle->setObjectName(QStringLiteral("gridStyle"));
    gridStyle->addItems({tr("Lignes"), tr("Tirets"), tr("Points")});
    gridStyle->setCurrentIndex(prefs.gridStyle);
    QObject::connect(gridStyle, &QComboBox::currentIndexChanged, &dlg, [&prefs](int i) { prefs.gridStyle = i; });
    grid2->addRow(tr("Style :"), gridStyle);
    auto* everyRow = new QHBoxLayout;
    auto* every = new QDoubleSpinBox;
    every->setObjectName(QStringLiteral("gridEvery"));
    every->setRange(0.001, 100000);
    every->setDecimals(3);
    every->setValue(prefs.gridEvery);
    QObject::connect(every, &QDoubleSpinBox::valueChanged, &dlg, [&prefs](double v) { prefs.gridEvery = v; });
    auto* unit = new QComboBox;
    unit->setObjectName(QStringLiteral("gridUnit"));
    unit->addItems({tr("Pixels"), tr("Pouces"), tr("Centimètres"), tr("Millimètres"), tr("Points"), tr("Picas"), tr("Pourcentage")});
    unit->setCurrentIndex(prefs.gridUnit);
    QObject::connect(unit, &QComboBox::currentIndexChanged, &dlg, [&prefs](int i) { prefs.gridUnit = i; });
    everyRow->addWidget(every);
    everyRow->addWidget(unit);
    grid2->addRow(tr("Pas :"), everyRow);
    QSpinBox* subdivisions = spin(1, 100, prefs.subdivisions);
    subdivisions->setObjectName(QStringLiteral("gridSubdivisions"));
    QObject::connect(subdivisions, &QSpinBox::valueChanged, &dlg, [&prefs](int v) { prefs.subdivisions = v; });
    grid2->addRow(tr("Subdivisions :"), subdivisions);
    auto* slices = new QFormLayout;
    slices->addRow(tr("Couleur des lignes :"), colorCombo(prefs.sliceColor, "sliceColor"));
    QCheckBox* numbers = check(tr("Afficher les numéros des tranches"), prefs.showSliceNumbers);
    QObject::connect(numbers, &QCheckBox::toggled, &dlg, [&prefs](bool on) { prefs.showSliceNumbers = on; });
    slices->addRow(numbers);
    stack->addWidget(page({group(tr("Repères de la zone de travail"), guides), group(tr("Repères de plan de travail"), artboard),
                           group(tr("Repères commentés"), smart), group(tr("Grille"), grid2), group(tr("Tranches"), slices)}));

    for (int k = 14; k < static_cast<int>(std::size(kPages)); ++k) stack->addWidget(notYet());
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
    prefs.quickFormat = std::min(quickFormat->currentIndex(), 2);
    prefs.quickTransparency = quickTransparency->isChecked();
    prefs.quickSmaller = quickSmaller->isChecked();
    prefs.quickQuality = quickQuality->value();
    prefs.quickAskLocation = askLocation->isChecked();
    prefs.quickCopyright = copyrightMetadata->isChecked();
    prefs.quickSrgb = quickSrgb->isChecked();
    prefs.useGpu = gpu->isChecked();
    return true;
}
