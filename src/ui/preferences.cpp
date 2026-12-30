#include "preferences.h"
#include "glview.h"
#include "launchkeys.h"
#include "memoryusage.h"

#include "core/memory.h"
#include "scratchdisk.h"
#include "core/histogram.h"

#include "icons.h"
#include "theme.h"
#include "i18n.h"
#include "adjustdialogs.h"
#include "curveeditor.h"
#include "colorpicker.h"
#include "optionsbar.h"
#include "paintcursors.h"
#include "scaledslider.h"
#include "screenfit.h"
#include "scratchtable.h"

#include <QButtonGroup>
#include <QAbstractItemView>
#include <QTimer>
#include <QShortcut>
#include <QCompleter>
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QToolButton>
#include <QRadioButton>
#include <QSet>
#include <QSettings>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStandardItemModel>
#include <QVBoxLayout>

#include <atomic>
#include <cmath>
#include <tuple>

namespace {

// Taille des colonnes : bornes enregistrées, en points (PhotoCraft)
constexpr double kColumnWidthMin = 0.1, kColumnMax = 600;
std::atomic<double> currentPoints = 72; // Preferences::pointsPerInch()
std::atomic<double> currentColumn = 180, currentGutter = 12; // Preferences::columns()

void numberAlert(QWidget* field, const QString& text)
{
    QTimer::singleShot(0, field, [field, text] {
        if (!field->window()->isVisible()) return;
        auto* box = new QMessageBox(QMessageBox::Critical, QCoreApplication::translate("Preferences", "Préférences"), text, QMessageBox::Ok, field->window());
        box->setObjectName(QStringLiteral("prefsNumberAlert"));
        box->setAttribute(Qt::WA_DeleteOnClose);
        box->open();
    });
}

// Champ sans zéros de fin : 180, pas 180,000 (PhotoCraft #26003). Un nombre hors des bornes devient la plus proche, avec une
// alerte ; Entrée laisse alors les Préférences ouvertes (#26006)
class TrimmedSpin final : public QDoubleSpinBox {
public:
    using QDoubleSpinBox::QDoubleSpinBox;
    QString textFromValue(double v) const override
    {
        QString out = QDoubleSpinBox::textFromValue(v);
        const QString point = locale().decimalPoint();
        if (!out.contains(point)) return out;
        while (out.endsWith(locale().zeroDigit())) out.chop(1);
        if (out.endsWith(point)) out.chop(point.size());
        return out;
    }

protected:
    QValidator::State validate(QString& text, int& pos) const override
    {
        bool number = false;
        const double typed = locale().toDouble(text.trimmed(), &number);
        return number && (typed < minimum() || typed > maximum()) ? QValidator::Intermediate : QDoubleSpinBox::validate(text, pos);
    }
    void focusOutEvent(QFocusEvent* event) override
    {
        submit();
        QDoubleSpinBox::focusOutEvent(event);
    }
    void keyPressEvent(QKeyEvent* event) override
    {
        if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && !submit()) event->accept();
        else QDoubleSpinBox::keyPressEvent(event);
    }

private:
    // Faux quand une alerte s'ouvre
    bool submit()
    {
        bool number = false;
        const double typed = locale().toDouble(lineEdit()->text().trimmed(), &number);
        if (!lineEdit()->isModified() || !number || (typed >= minimum() && typed <= maximum())) return true;
        lineEdit()->setModified(false);
        const double kept = std::clamp(typed, minimum(), maximum());
        setValue(kept);
        lineEdit()->setText(textFromValue(kept));
        numberAlert(this, QCoreApplication::translate("Preferences", "Une valeur comprise entre %1 et %2 est requise. La valeur la plus proche a été insérée.")
                              .arg(textFromValue(minimum()), textFromValue(maximum())));
        return false;
    }
};

// Une longueur de Taille des colonnes dans une unité (1 pouces à 5 picas), arrondie comme la page la montre (#26005)
struct ColumnUnit {
    int unit;
    double points; // par pouce
    double perInch() const
    {
        const double k[] = {1, 2.54, 25.4, points, points / 12};
        return k[std::clamp(unit, 1, 5) - 1];
    }
    int decimals() const { return unit == 1 ? 3 : unit == 4 ? 1 : 2; }
    double toPoints(double v) const { return unit == 4 ? v : v / perInch() * points; }
    double shown(double pt) const
    {
        const double scale = std::pow(10., decimals());
        return std::round((unit == 4 ? pt : pt / points * perInch()) * scale) / scale;
    }
    // Largeur : Photoshop a ses propres bornes dans chaque unité, qui ne se convertissent pas l'une dans l'autre
    std::pair<double, double> widthRange() const
    {
        static const std::pair<double, double> own[] = {{0.001, 8}, {0.01, 20}, {0.01, 200}, {kColumnWidthMin, kColumnMax}, {0.01, 50}};
        return own[std::clamp(unit, 1, 5) - 1];
    }
    std::pair<double, double> range(bool width) const
    {
        std::pair r{shown(width ? kColumnWidthMin : 0), shown(kColumnMax)};
        if (width) r = {std::max(r.first, widthRange().first), std::min(r.second, widthRange().second)};
        return r;
    }
};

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
    {"edit.preferences.notifications", QT_TRANSLATE_NOOP("Preferences", "Notifications")},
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

// Un nombre entier : la frappe ne prend que des chiffres et un moins en tête, une touche refusée ne touche pas à la
// sélection. En quittant le champ, une valeur hors limites devient la plus proche et un champ sans nombre reprend la
// précédente, avec une alerte ; Entrée laisse alors les Préférences ouvertes (PhotoCraft #25911).
class WholeField final : public QSpinBox {
public:
    WholeField(int min, int max, int value)
    {
        setRange(min, max);
        setValue(value);
        setKeyboardTracking(false);
    }

protected:
    QValidator::State validate(QString& text, int& pos) const override
    {
        // Le texte collé perd aussi ce qui n'est pas un nombre
        QString kept;
        int at = 0;
        for (qsizetype i = 0; i < text.size(); ++i) {
            const QChar c = text[i];
            if (!(c >= QLatin1Char('0') && c <= QLatin1Char('9')) && !(c == QLatin1Char('-') && kept.isEmpty())) continue;
            kept += c;
            if (i < pos) ++at;
        }
        if (kept != text) {
            text = kept;
            pos = at;
        }
        bool ok = false;
        const int number = kept.toInt(&ok);
        return ok && number >= minimum() && number <= maximum() ? QValidator::Acceptable : QValidator::Intermediate;
    }
    void focusOutEvent(QFocusEvent* event) override
    {
        submit();
        QSpinBox::focusOutEvent(event);
    }
    void keyPressEvent(QKeyEvent* event) override
    {
        if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
            if (submit()) QSpinBox::keyPressEvent(event);
            else event->accept();
            return;
        }
        const QString typed = event->text();
        if (typed.size() == 1 && typed[0].isPrint() && !(event->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))) {
            const QLineEdit* edit = lineEdit();
            const int start = edit->hasSelectedText() ? edit->selectionStart() : edit->cursorPosition();
            const QString rest = edit->hasSelectedText() ? edit->text().mid(edit->selectionEnd()) : edit->text().mid(start);
            const bool digit = typed[0] >= QLatin1Char('0') && typed[0] <= QLatin1Char('9');
            if (!digit && !(typed[0] == QLatin1Char('-') && start == 0 && !rest.startsWith(QLatin1Char('-')))) {
                event->accept();
                return;
            }
        }
        QSpinBox::keyPressEvent(event);
    }

private:
    // Faux quand une alerte s'ouvre
    bool submit()
    {
        if (!lineEdit()->isModified()) return true;
        lineEdit()->setModified(false);
        bool number = false;
        const double typed = lineEdit()->text().toDouble(&number); // une longue suite de chiffres reste un nombre
        const int kept = number ? static_cast<int>(std::clamp(typed, double(minimum()), double(maximum()))) : value();
        setValue(kept);
        lineEdit()->setText(textFromValue(kept)); // setValue ne réécrit pas une valeur inchangée
        if (number && typed == kept) return true;
        const QString text = (number ? QCoreApplication::translate("Preferences", "Un entier compris entre %1 et %2 est requis. La valeur la plus proche a été insérée.")
                                     : QCoreApplication::translate("Preferences", "Saisie numérique incorrecte. Un entier compris entre %1 et %2 est requis. La dernière valeur valide a été rétablie."))
                                 .arg(minimum()).arg(maximum());
        numberAlert(this, text);
        return false;
    }
};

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
    auto* l = new QLabel(QCoreApplication::translate("Preferences", "Les réglages de cette page ne sont pas encore disponibles."));
    l->setObjectName(QStringLiteral("prefsNotYet"));
    l->setEnabled(false);
    return page({l});
}

// Recherche dans les préférences (PhotoCraft #18242) : les libellés des réglages de chaque page (lignes de
// formulaire, cases, boutons radio, groupes), sans les deux-points ni les raccourcis ; les longues explications et
// les pages pas encore faites n'en sont pas
struct SettingHit {
    QString label;
    int page = 0;
    QWidget* at = nullptr; // surligné quand le réglage est choisi
    QString help{};        // son infobulle, ou celle de la commande que le libellé nomme
};

std::vector<SettingHit> settingLabels(QStackedWidget* stack)
{
    std::vector<SettingHit> out;
    const auto add = [&out](QString text, int page, QWidget* at) {
        text.remove(QLatin1Char('&'));
        text = text.trimmed();
        while (text.endsWith(QLatin1Char(':'))) text = text.chopped(1).trimmed();
        if (text.isEmpty() || text.size() > 60) return;
        for (const SettingHit& h : out)
            if (h.page == page && h.label == text) return;
        QString help = at->toolTip();
        if (auto* form = qobject_cast<QFormLayout*>(at->parentWidget() ? at->parentWidget()->layout() : nullptr); help.isEmpty() && form) {
            int row = -1;
            QFormLayout::ItemRole role{};
            form->getWidgetPosition(at, &row, &role);
            if (auto* item = row >= 0 && role == QFormLayout::LabelRole ? form->itemAt(row, QFormLayout::FieldRole) : nullptr; item && item->widget()) help = item->widget()->toolTip();
        }
        out.push_back({text, page, at, help});
    };
    for (int k = 0; k < stack->count(); ++k) {
        QWidget* w = stack->widget(k);
        if (w->findChild<QLabel*>(QStringLiteral("prefsNotYet"))) continue;
        for (QWidget* c : w->findChildren<QWidget*>()) {
            if (auto* l = qobject_cast<QLabel*>(c); l && !l->wordWrap() && !l->text().contains(QLatin1Char('<'))) add(l->text(), k, l);
            else if (auto* b = qobject_cast<QAbstractButton*>(c); b && (qobject_cast<QCheckBox*>(b) || qobject_cast<QRadioButton*>(b))) add(b->text(), k, b);
            else if (auto* g = qobject_cast<QGroupBox*>(c)) add(g->title(), k, g);
        }
    }
    return out;
}

// Les réglages proposés pour text : au plus sept, ceux qui commencent par le texte d'abord, chaque part dans l'ordre
// alphabétique
std::vector<SettingHit> settingSuggestions(const std::vector<SettingHit>& all, const QString& text, size_t most = 7)
{
    std::vector<SettingHit> starts, inside;
    const QString t = text.trimmed();
    if (t.isEmpty()) return {};
    for (const SettingHit& h : all) {
        if (h.label.startsWith(t, Qt::CaseInsensitive)) starts.push_back(h);
        else if (h.label.contains(t, Qt::CaseInsensitive)) inside.push_back(h);
    }
    const auto order = [](const SettingHit& a, const SettingHit& b) { return QString::localeAwareCompare(a.label, b.label) < 0; };
    std::stable_sort(starts.begin(), starts.end(), order);
    std::stable_sort(inside.begin(), inside.end(), order);
    starts.insert(starts.end(), inside.begin(), inside.end());
    if (starts.size() > most) starts.resize(most);
    return starts;
}

} // namespace

int Preferences::nearestRecoveryMinutes(int minutes)
{
    int best = kRecoveryMinutes.front();
    for (const int m : kRecoveryMinutes)
        if (std::abs(m - qint64(minutes)) <= std::abs(best - qint64(minutes))) best = m;
    return best;
}

void Preferences::applyUiScale(int percent)
{
    // Un réglage donné au lancement l'emporte
    if (std::ranges::find(kUiScales, percent) == kUiScales.end() || percent == 0 || qEnvironmentVariableIsSet("QT_SCALE_FACTOR")) return;
    qputenv("QT_ENABLE_HIGHDPI_SCALING", "0"); // l'échelle de l'écran ne s'y ajoute pas
    qputenv("QT_SCALE_FACTOR", QByteArray::number(percent / 100.));
}

Preferences Preferences::load()
{
    QSettings s;
    Preferences p;
    p.dockFloatingWindows = s.value(QStringLiteral("prefs/dockFloatingWindows"), p.dockFloatingWindows).toBool();
    p.narrowOptions = s.value(QStringLiteral("prefs/narrowOptions"), p.narrowOptions).toBool();
    p.largeTabs = s.value(QStringLiteral("prefs/largeTabs"), p.largeTabs).toBool();
    p.doNotAppendCopy = s.value(QStringLiteral("prefs/doNotAppendCopy"), p.doNotAppendCopy).toBool();
    p.legacyNewDocument = s.value(QStringLiteral("prefs/legacyNewDocument"), p.legacyNewDocument).toBool();
    p.autoUpdateDocuments = s.value(QStringLiteral("prefs/autoUpdateDocuments"), p.autoUpdateDocuments).toBool();
    p.autoShowHome = s.value(QStringLiteral("prefs/autoShowHome"), p.autoShowHome).toBool();
    p.showHomeRecentFiles = s.value(QStringLiteral("prefs/showHomeRecentFiles"), p.showHomeRecentFiles).toBool();
    p.dynamicColorSliders = s.value(QStringLiteral("prefs/dynamicColorSliders"), p.dynamicColorSliders).toBool();
    p.systemTitleBar = s.value(QStringLiteral("prefs/systemTitleBar"), p.systemTitleBar).toBool();
    p.showFileNameInTitle = s.value(QStringLiteral("prefs/showFileNameInTitle"), p.showFileNameInTitle).toBool();
    p.showMenuColors = s.value(QStringLiteral("prefs/showMenuColors"), p.showMenuColors).toBool();
    p.channelsInColor = s.value(QStringLiteral("prefs/channelsInColor"), p.channelsInColor).toBool();
    p.outlineLayerDrags = s.value(QStringLiteral("prefs/outlineLayerDrags"), p.outlineLayerDrags).toBool();
    p.simplifiedLayerMenus = s.value(QStringLiteral("prefs/simplifiedLayerMenus"), p.simplifiedLayerMenus).toBool();
    p.autoShowHiddenPanels = s.value(QStringLiteral("prefs/autoShowHiddenPanels"), p.autoShowHiddenPanels).toBool();
    p.autoCollapseIconPanels = s.value(QStringLiteral("prefs/autoCollapseIconPanels"), p.autoCollapseIconPanels).toBool();
    p.shiftKeyForTools = s.value(QStringLiteral("prefs/shiftKeyForTools"), p.shiftKeyForTools).toBool();
    p.exportClipboard = s.value(QStringLiteral("prefs/exportClipboard"), p.exportClipboard).toBool();
    p.resizeImageDuringPlace = s.value(QStringLiteral("prefs/resizeImageDuringPlace"), p.resizeImageDuringPlace).toBool();
    p.alwaysCreateSmartObjectsWhenPlacing = s.value(QStringLiteral("prefs/alwaysCreateSmartObjectsWhenPlacing"), p.alwaysCreateSmartObjectsWhenPlacing).toBool();
    p.createNewLayerWhenBrushing = s.value(QStringLiteral("prefs/createNewLayerWhenBrushing"), p.createNewLayerWhenBrushing).toBool();
    p.hudColorPicker = std::clamp(s.value(QStringLiteral("prefs/hudColorPicker"), p.hudColorPicker).toInt(), 0, 6);
    p.imageInterpolation = s.value(QStringLiteral("prefs/imageInterpolation"), p.imageInterpolation).toInt();
    if (p.imageInterpolation < 0 || p.imageInterpolation >= static_cast<int>(kInterpolations.size())) p.imageInterpolation = 0; // « Conserver les détails » d'avant
    p.skipTransformWhenPlacing = s.value(QStringLiteral("prefs/skipTransformWhenPlacing"), p.skipTransformWhenPlacing).toBool();
    p.openAsTabs = s.value(QStringLiteral("prefs/openAsTabs"), p.openAsTabs).toBool();
    p.showTooltips = s.value(QStringLiteral("prefs/showTooltips"), p.showTooltips).toBool();
    p.quietMode = s.value(QStringLiteral("prefs/quietMode"), p.quietMode).toBool();
    p.richTooltips = s.value(QStringLiteral("prefs/richTooltips"), p.richTooltips).toBool();
    p.touchGestures = s.value(QStringLiteral("prefs/touchGestures"), p.touchGestures).toBool();
    p.trackpadPinch = s.value(QStringLiteral("prefs/trackpadPinch"), p.trackpadPinch).toBool();
    p.trackpadRotate = s.value(QStringLiteral("prefs/trackpadRotate"), p.trackpadRotate).toBool();
    p.springTools = s.value(QStringLiteral("prefs/springTools"), p.springTools).toBool();
    p.springTimingMs = std::clamp(s.value(QStringLiteral("prefs/springTimingMs"), p.springTimingMs).toInt(), 200, 2000);
    p.wheelZooms = s.value(QStringLiteral("prefs/wheelZooms"), p.wheelZooms).toBool();
    p.animatedZoom = s.value(QStringLiteral("prefs/animatedZoom"), p.animatedZoom).toBool();
    p.overscroll = s.value(QStringLiteral("prefs/overscroll"), p.overscroll).toBool();
    p.flickPanning = s.value(QStringLiteral("prefs/flickPanning"), p.flickPanning).toBool();
    p.zoomResizesWindows = s.value(QStringLiteral("prefs/zoomResizesWindows"), p.zoomResizesWindows).toBool();
    p.showReferencePoint = s.value(QStringLiteral("prefs/showReferencePoint"), p.showReferencePoint).toBool();
    p.toolGroupsOnHover = s.value(QStringLiteral("prefs/toolGroupsOnHover"), p.toolGroupsOnHover).toBool();
    p.transformationValues = std::clamp(s.value(QStringLiteral("prefs/transformationValues"), p.transformationValues).toInt(), 0, 4);
    p.bundleNudges = s.value(QStringLiteral("prefs/bundleNudges"), p.bundleNudges).toBool();
    p.nudgeBundlePauseMs = std::clamp(s.value(QStringLiteral("prefs/nudgeBundlePauseMs"), p.nudgeBundlePauseMs).toInt(), 100, 10000);
    p.arrowsRotateTip = s.value(QStringLiteral("prefs/arrowsRotateTip"), p.arrowsRotateTip).toBool();
    p.hudVariesHardness = s.value(QStringLiteral("prefs/hudVariesHardness"), p.hudVariesHardness).toBool();
    p.hudKeepsOpacity = s.value(QStringLiteral("prefs/hudKeepsOpacity"), p.hudKeepsOpacity).toBool();
    p.tabletPressure = s.value(QStringLiteral("prefs/tabletPressure"), p.tabletPressure).toBool();
    p.eraserTipFromBrush = s.value(QStringLiteral("prefs/eraserTipFromBrush"), p.eraserTipFromBrush).toBool();
    // Entrée, sortie, entrée, sortie… ; une liste abîmée donne la droite
    if (const QVariantList list = s.value(QStringLiteral("prefs/pressureCurve")).toList(); list.size() >= 4 && list.size() % 2 == 0) {
        std::vector<std::pair<float, float>> points;
        for (qsizetype i = 0; i < list.size(); i += 2) points.emplace_back(list[i].toFloat(), list[i + 1].toFloat());
        p.pressureCurve = img::ResponseCurve(points);
    }
    p.zoomClickedToCenter = s.value(QStringLiteral("prefs/zoomClickedToCenter"), p.zoomClickedToCenter).toBool();
    p.extraPluginsOn = s.value(QStringLiteral("prefs/extraPluginsOn"), p.extraPluginsOn).toBool();
    p.galleryMenus = s.value(QStringLiteral("prefs/galleryMenus"), p.galleryMenus).toBool();
    p.generatorEnabled = s.value(QStringLiteral("prefs/generatorEnabled"), p.generatorEnabled).toBool();
    p.historyLog = s.value(QStringLiteral("prefs/historyLog"), p.historyLog).toBool();
    p.historyLogTo = std::clamp(s.value(QStringLiteral("prefs/historyLogTo"), p.historyLogTo).toInt(), 0, 2);
    p.historyLogFile = s.value(QStringLiteral("prefs/historyLogFile"), p.historyLogFile).toString();
    p.historyLogDetail = std::clamp(s.value(QStringLiteral("prefs/historyLogDetail"), p.historyLogDetail).toInt(), 0, 2);
    p.extraPluginsFolder = s.value(QStringLiteral("prefs/extraPluginsFolder"), p.extraPluginsFolder).toString();
    p.pdfDpi = std::clamp(s.value(QStringLiteral("prefs/pdfDpi"), p.pdfDpi).toDouble(), 1.0, 2400.0);
    p.imagePreviews = std::clamp(s.value(QStringLiteral("prefs/imagePreviews"), p.imagePreviews).toInt(), 0, 2);
    p.ignoreRotation = s.value(QStringLiteral("prefs/ignoreRotation"), p.ignoreRotation).toBool();
    p.ignoreExifProfile = s.value(QStringLiteral("prefs/ignoreExifProfile"), p.ignoreExifProfile).toBool();
    p.autoRecovery = s.value(QStringLiteral("prefs/autoRecovery"), p.autoRecovery).toBool();
    p.recoveryMinutes = nearestRecoveryMinutes(s.value(QStringLiteral("prefs/recoveryMinutes"), p.recoveryMinutes).toInt());
    p.recoverOnLaunch = s.value(QStringLiteral("prefs/recoverOnLaunch"), p.recoverOnLaunch).toBool();
    p.lowercaseExtension = s.value(QStringLiteral("prefs/lowercaseExtension"), p.lowercaseExtension).toBool();
    p.backgroundSave = s.value(QStringLiteral("prefs/backgroundSave"), p.backgroundSave).toBool();
    p.maximizePsd = std::clamp(s.value(QStringLiteral("prefs/maximizePsd"), p.maximizePsd).toInt(), 0, 2);
    p.pdfFirstPage = std::max(0, s.value(QStringLiteral("prefs/pdfFirstPage"), p.pdfFirstPage).toInt());
    p.pdfLastPage = std::max(0, s.value(QStringLiteral("prefs/pdfLastPage"), p.pdfLastPage).toInt());
    p.checkerSize = std::clamp(s.value(QStringLiteral("prefs/checkerSize"), p.checkerSize).toInt(), 0, 3);
    p.checkerColors = std::clamp(s.value(QStringLiteral("prefs/checkerColors"), p.checkerColors).toInt(), 0, kCustomCheckerColors);
    p.checkerLight = s.value(QStringLiteral("prefs/checkerLight"), p.checkerLight).value<QColor>();
    p.checkerDark = s.value(QStringLiteral("prefs/checkerDark"), p.checkerDark).value<QColor>();
    p.showBrushLeash = s.value(QStringLiteral("prefs/showBrushLeash"), p.showBrushLeash).toBool();
    p.brushLeashColor = s.value(QStringLiteral("prefs/brushLeashColor"), p.brushLeashColor).value<QColor>();
    p.paintingCursor = std::clamp(s.value(QStringLiteral("prefs/paintingCursor"), p.paintingCursor).toInt(), 0, 3);
    p.brushTipOutline = std::clamp(s.value(QStringLiteral("prefs/brushTipOutline"), p.brushTipOutline).toInt(), 0, 3);
    p.showCrosshairInBrushTip = s.value(QStringLiteral("prefs/showCrosshairInBrushTip"), p.showCrosshairInBrushTip).toBool();
    p.showOnlyCrosshairWhilePainting = s.value(QStringLiteral("prefs/showOnlyCrosshairWhilePainting"), p.showOnlyCrosshairWhilePainting).toBool();
    p.noCursorWhilePainting = s.value(QStringLiteral("prefs/noCursorWhilePainting"), p.noCursorWhilePainting).toBool();
    p.brushResultPreview = s.value(QStringLiteral("prefs/brushResultPreview"), p.brushResultPreview).toBool();
    p.otherCursors = std::clamp(s.value(QStringLiteral("prefs/otherCursors"), p.otherCursors).toInt(), 0, 1);
    p.brushPreviewColor = s.value(QStringLiteral("prefs/brushPreviewColor"), p.brushPreviewColor).value<QColor>();
    p.gamutColor = s.value(QStringLiteral("prefs/gamutColor"), p.gamutColor).value<QColor>();
    p.gamutOpacity = std::clamp(s.value(QStringLiteral("prefs/gamutOpacity"), p.gamutOpacity).toInt(), 1, 100);
    p.recentFiles = std::clamp(s.value(QStringLiteral("prefs/recentFiles"), p.recentFiles).toInt(), 0, 100);
    p.exrAcesCg = s.value(QStringLiteral("prefs/exrAcesCg"), p.exrAcesCg).toBool();
    p.lutFolder = s.value(QStringLiteral("prefs/lutFolder"), p.lutFolder).toString();
    if (const QVariant v = s.value(QStringLiteral("prefs/scratchDisks")); v.isValid()) { // « 1|dossier » : coché ; « 0|dossier » : non
        p.scratchFolders.clear();
        for (const QString& f : v.toStringList())
            if (f.size() > 2 && f[1] == QLatin1Char('|')) p.scratchFolders.append({f.mid(2), f[0] == QLatin1Char('1')});
    }
    p.scratchLimitMb = std::max(0, s.value(QStringLiteral("prefs/scratchLimitMb"), p.scratchLimitMb).toInt());
    p.memoryPercent = std::clamp(s.value(QStringLiteral("prefs/memoryPercent"), p.memoryPercent).toInt(), 1, 100);
    p.historyStates = std::clamp(s.value(QStringLiteral("prefs/historyStates"), p.historyStates).toInt(), 1, 1000);
    p.cacheLevels = std::clamp(s.value(QStringLiteral("prefs/cacheLevels"), p.cacheLevels).toInt(), 1, img::kMaxHistogramLevel);
    if (const int size = s.value(QStringLiteral("prefs/cacheTileSize")).toInt(); std::ranges::find(kCacheTileSizes, size) != kCacheTileSizes.end()) p.cacheTileSize = size;
    p.quickFormat = std::clamp(s.value(QStringLiteral("prefs/quickFormat"), p.quickFormat).toInt(), 0, 5);
    p.quickTransparency = s.value(QStringLiteral("prefs/quickTransparency"), p.quickTransparency).toBool();
    p.quickSmaller = s.value(QStringLiteral("prefs/quickSmaller"), p.quickSmaller).toBool();
    p.quickQuality = std::clamp(s.value(QStringLiteral("prefs/quickQuality"), p.quickQuality).toInt(), 1, 100);
    p.quickWebpLossless = s.value(QStringLiteral("prefs/quickWebpLossless"), p.quickWebpLossless).toBool();
    p.quickWebpQuality = std::clamp(s.value(QStringLiteral("prefs/quickWebpQuality"), p.quickWebpQuality).toInt(), 1, 100);
    p.quickAskLocation = s.value(QStringLiteral("prefs/quickAskLocation"), p.quickAskLocation).toBool();
    p.quickCopyright = s.value(QStringLiteral("prefs/quickCopyright"), p.quickCopyright).toBool();
    p.quickSrgb = s.value(QStringLiteral("prefs/quickSrgb"), p.quickSrgb).toBool();
    p.useGpu = s.value(QStringLiteral("prefs/useGpu"), p.useGpu).toBool();
    p.lowLatency = s.value(QStringLiteral("prefs/lowLatency"), false).toBool();
    p.crashReports = s.value(QStringLiteral("prefs/crashReports"), false).toBool();
    p.language = i18n::savedLanguage();
    if (const int scale = s.value(QStringLiteral("prefs/uiScale"), 0).toInt(); std::ranges::find(kUiScales, scale) != kUiScales.end()) p.uiScale = scale;
    p.guideColor = s.value(QStringLiteral("prefs/guideColor"), p.guideColor).value<QColor>();
    p.guideStyle = std::clamp(s.value(QStringLiteral("prefs/guideStyle"), p.guideStyle).toInt(), 0, 1);
    p.artboardGuideColor = s.value(QStringLiteral("prefs/artboardGuideColor"), p.artboardGuideColor).value<QColor>();
    p.artboardGuideStyle = std::clamp(s.value(QStringLiteral("prefs/artboardGuideStyle"), p.artboardGuideStyle).toInt(), 0, 1);
    p.inactiveArtboardGuides = s.value(QStringLiteral("prefs/inactiveArtboardGuides"), p.inactiveArtboardGuides).toBool();
    p.gridColor = s.value(QStringLiteral("prefs/gridColor"), p.gridColor).value<QColor>();
    p.gridStyle = std::clamp(s.value(QStringLiteral("prefs/gridStyle"), p.gridStyle).toInt(), 0, 2);
    p.gridEvery = std::clamp(s.value(QStringLiteral("prefs/gridEvery"), p.gridEvery).toDouble(), 0.001, 100000.0);
    for (int i = 0; i < 4; ++i) {
        // La première garde la clé de la seule bordure d'avant
        p.canvasBorder[static_cast<size_t>(i)] = std::clamp(s.value(QStringLiteral("prefs/canvasBorder") + (i ? QString::number(i) : QString()), p.canvasBorder[static_cast<size_t>(i)]).toInt(), 0, 2);
        p.pasteboard[static_cast<size_t>(i)] = std::clamp(s.value(QStringLiteral("prefs/pasteboard%1").arg(i), p.pasteboard[static_cast<size_t>(i)]).toInt(), 0, 5);
        const QColor custom(s.value(QStringLiteral("prefs/pasteboardCustom%1").arg(i)).toString());
        if (custom.isValid()) p.pasteboardCustom[static_cast<size_t>(i)] = custom;
    }
    const auto resolution = [&](const QString& key, double fallback) {
        const double value = s.value(key, fallback).toDouble();
        return value >= 1 && value <= 10000 ? value : fallback;
    };
    const auto columnLength = [&](const QString& key, double fallback, double min) {
        bool ok = false;
        const double value = s.value(key, fallback).toDouble(&ok);
        return ok && std::isfinite(value) ? std::clamp(value, min, kColumnMax) : fallback;
    };
    p.columnWidth = columnLength(QStringLiteral("prefs/columnWidth"), p.columnWidth, kColumnWidthMin);
    p.columnGutter = columnLength(QStringLiteral("prefs/columnGutter"), p.columnGutter, 0);
    p.columnWidthUnit = std::clamp(s.value(QStringLiteral("prefs/columnWidthUnit"), p.columnWidthUnit).toInt(), 1, 5);
    p.columnGutterUnit = std::clamp(s.value(QStringLiteral("prefs/columnGutterUnit"), p.columnGutterUnit).toInt(), 1, 5);
    p.traditionalPoints = s.value(QStringLiteral("prefs/traditionalPoints"), p.traditionalPoints).toBool();
    currentPoints = p.traditionalPoints ? kTraditionalPoints : 72.0;
    currentColumn = p.columnWidth, currentGutter = p.columnGutter;
    p.printResolution = resolution(QStringLiteral("prefs/printResolution"), p.printResolution);
    p.screenResolution = resolution(QStringLiteral("prefs/screenResolution"), p.screenResolution);
    p.printResolutionPerCm = s.value(QStringLiteral("prefs/printResolutionPerCm"), false).toBool();
    p.screenResolutionPerCm = s.value(QStringLiteral("prefs/screenResolutionPerCm"), false).toBool();
    p.typeUnit = std::clamp(s.value(QStringLiteral("prefs/typeUnit"), p.typeUnit).toInt(), 0, 2);
    p.rulerUnit = std::clamp(s.value(QStringLiteral("prefs/rulerUnit"), p.rulerUnit).toInt(), 0, 6);
    p.gridUnit = std::clamp(s.value(QStringLiteral("prefs/gridUnit"), p.gridUnit).toInt(), 0, 6);
    p.subdivisions = std::clamp(s.value(QStringLiteral("prefs/subdivisions"), p.subdivisions).toInt(), 1, 100);
    p.sliceColor = s.value(QStringLiteral("prefs/sliceColor"), p.sliceColor).value<QColor>();
    p.smartGuideColor = s.value(QStringLiteral("prefs/smartGuideColor"), p.smartGuideColor).value<QColor>();
    p.showSliceNumbers = s.value(QStringLiteral("prefs/showSliceNumbers"), p.showSliceNumbers).toBool();
    p.hoverLineColor = s.value(QStringLiteral("prefs/hoverLineColor"), p.hoverLineColor).value<QColor>();
    if (const double w = s.value(QStringLiteral("prefs/hoverLineWidth"), p.hoverLineWidth).toDouble(); std::isfinite(w)) p.hoverLineWidth = std::clamp(w, 0.5, 3.0);
    p.hoverPanelColor = s.value(QStringLiteral("prefs/hoverPanelColor"), p.hoverPanelColor).value<QColor>();
    p.controlColor = std::clamp(s.value(QStringLiteral("prefs/controlColor"), p.controlColor).toInt(), 0, 13);
    p.textAutoSize = s.value(QStringLiteral("prefs/textAutoSize"), p.textAutoSize).toBool();
    p.textEscCommits = s.value(QStringLiteral("prefs/textEscCommits"), p.textEscCommits).toBool();
    p.textPlaceholder = s.value(QStringLiteral("prefs/textPlaceholder"), p.textPlaceholder).toBool();
    p.textAutoLists = s.value(QStringLiteral("prefs/textAutoLists"), p.textAutoLists).toBool();
    p.vectorsOnPixels = s.value(QStringLiteral("prefs/vectorsOnPixels"), p.vectorsOnPixels).toBool();
    p.recentFonts = std::clamp(s.value(QStringLiteral("prefs/recentFonts"), p.recentFonts).toInt(), 0, 100);
    p.textSpelling = s.value(QStringLiteral("prefs/textSpelling"), p.textSpelling).toBool();
    p.textAlternates = s.value(QStringLiteral("prefs/textAlternates"), p.textAlternates).toBool();
    p.stored = p.values();
    return p;
}

QVariantMap Preferences::values() const
{
    const QSettings s;
    QVariantMap out;
    out.insert(QStringLiteral("prefs/dockFloatingWindows"), dockFloatingWindows);
    out.insert(QStringLiteral("prefs/narrowOptions"), narrowOptions);
    out.insert(QStringLiteral("prefs/largeTabs"), largeTabs);
    out.insert(QStringLiteral("prefs/doNotAppendCopy"), doNotAppendCopy);
    out.insert(QStringLiteral("prefs/legacyNewDocument"), legacyNewDocument);
    out.insert(QStringLiteral("prefs/autoUpdateDocuments"), autoUpdateDocuments);
    out.insert(QStringLiteral("prefs/autoShowHome"), autoShowHome);
    out.insert(QStringLiteral("prefs/showHomeRecentFiles"), showHomeRecentFiles);
    out.insert(QStringLiteral("prefs/dynamicColorSliders"), dynamicColorSliders);
    out.insert(QStringLiteral("prefs/systemTitleBar"), systemTitleBar);
    out.insert(QStringLiteral("prefs/showFileNameInTitle"), showFileNameInTitle);
    out.insert(QStringLiteral("prefs/showMenuColors"), showMenuColors);
    out.insert(QStringLiteral("prefs/channelsInColor"), channelsInColor);
    out.insert(QStringLiteral("prefs/outlineLayerDrags"), outlineLayerDrags);
    out.insert(QStringLiteral("prefs/simplifiedLayerMenus"), simplifiedLayerMenus);
    out.insert(QStringLiteral("prefs/autoShowHiddenPanels"), autoShowHiddenPanels);
    out.insert(QStringLiteral("prefs/autoCollapseIconPanels"), autoCollapseIconPanels);
    out.insert(QStringLiteral("prefs/shiftKeyForTools"), shiftKeyForTools);
    out.insert(QStringLiteral("prefs/exportClipboard"), exportClipboard);
    out.insert(QStringLiteral("prefs/resizeImageDuringPlace"), resizeImageDuringPlace);
    out.insert(QStringLiteral("prefs/alwaysCreateSmartObjectsWhenPlacing"), alwaysCreateSmartObjectsWhenPlacing);
    out.insert(QStringLiteral("prefs/createNewLayerWhenBrushing"), createNewLayerWhenBrushing);
    out.insert(QStringLiteral("prefs/hudColorPicker"), hudColorPicker);
    out.insert(QStringLiteral("prefs/imageInterpolation"), imageInterpolation);
    out.insert(QStringLiteral("prefs/skipTransformWhenPlacing"), skipTransformWhenPlacing);
    out.insert(QStringLiteral("prefs/openAsTabs"), openAsTabs);
    out.insert(QStringLiteral("prefs/showTooltips"), showTooltips);
    out.insert(QStringLiteral("prefs/quietMode"), quietMode);
    out.insert(QStringLiteral("prefs/richTooltips"), richTooltips);
    out.insert(QStringLiteral("prefs/touchGestures"), touchGestures);
    out.insert(QStringLiteral("prefs/trackpadPinch"), trackpadPinch);
    out.insert(QStringLiteral("prefs/trackpadRotate"), trackpadRotate);
    out.insert(QStringLiteral("prefs/springTools"), springTools);
    out.insert(QStringLiteral("prefs/springTimingMs"), springTimingMs);
    out.insert(QStringLiteral("prefs/wheelZooms"), wheelZooms);
    out.insert(QStringLiteral("prefs/animatedZoom"), animatedZoom);
    out.insert(QStringLiteral("prefs/flickPanning"), flickPanning);
    out.insert(QStringLiteral("prefs/overscroll"), overscroll);
    out.insert(QStringLiteral("prefs/zoomResizesWindows"), zoomResizesWindows);
    out.insert(QStringLiteral("prefs/arrowsRotateTip"), arrowsRotateTip);
    out.insert(QStringLiteral("prefs/transformationValues"), transformationValues);
    out.insert(QStringLiteral("prefs/showReferencePoint"), showReferencePoint);
    out.insert(QStringLiteral("prefs/toolGroupsOnHover"), toolGroupsOnHover);
    out.insert(QStringLiteral("prefs/bundleNudges"), bundleNudges);
    out.insert(QStringLiteral("prefs/nudgeBundlePauseMs"), nudgeBundlePauseMs);
    out.insert(QStringLiteral("prefs/zoomClickedToCenter"), zoomClickedToCenter);
    out.insert(QStringLiteral("prefs/hudVariesHardness"), hudVariesHardness);
    out.insert(QStringLiteral("prefs/hudKeepsOpacity"), hudKeepsOpacity);
    out.insert(QStringLiteral("prefs/tabletPressure"), tabletPressure);
    out.insert(QStringLiteral("prefs/eraserTipFromBrush"), eraserTipFromBrush);
    QVariantList curve;
    if (!pressureCurve.linear())
        for (const auto& [in, out] : pressureCurve.points()) curve << in << out;
    out.insert(QStringLiteral("prefs/pressureCurve"), curve);
    out.insert(QStringLiteral("prefs/extraPluginsOn"), extraPluginsOn);
    out.insert(QStringLiteral("prefs/galleryMenus"), galleryMenus);
    out.insert(QStringLiteral("prefs/generatorEnabled"), generatorEnabled);
    out.insert(QStringLiteral("prefs/extraPluginsFolder"), extraPluginsFolder);
    out.insert(QStringLiteral("prefs/historyLog"), historyLog);
    out.insert(QStringLiteral("prefs/historyLogTo"), historyLogTo);
    out.insert(QStringLiteral("prefs/historyLogFile"), historyLogFile);
    out.insert(QStringLiteral("prefs/historyLogDetail"), historyLogDetail);
    out.insert(QStringLiteral("prefs/recentFiles"), recentFiles);
    out.insert(QStringLiteral("prefs/exrAcesCg"), exrAcesCg);
    out.insert(QStringLiteral("prefs/lutFolder"), lutFolder);
    out.insert(QStringLiteral("prefs/imagePreviews"), imagePreviews);
    out.insert(QStringLiteral("prefs/maximizePsd"), maximizePsd);
    out.insert(QStringLiteral("prefs/lowercaseExtension"), lowercaseExtension);
    out.insert(QStringLiteral("prefs/backgroundSave"), backgroundSave);
    out.insert(QStringLiteral("prefs/autoRecovery"), autoRecovery);
    out.insert(QStringLiteral("prefs/recoveryMinutes"), recoveryMinutes);
    out.insert(QStringLiteral("prefs/recoverOnLaunch"), recoverOnLaunch);
    out.insert(QStringLiteral("prefs/ignoreRotation"), ignoreRotation);
    out.insert(QStringLiteral("prefs/ignoreExifProfile"), ignoreExifProfile);
    out.insert(QStringLiteral("prefs/pdfDpi"), pdfDpi);
    out.insert(QStringLiteral("prefs/pdfFirstPage"), pdfFirstPage);
    out.insert(QStringLiteral("prefs/pdfLastPage"), pdfLastPage);
    QStringList disks;
    for (const ScratchFolder& f : scratchFolders) disks << (f.on ? QStringLiteral("1|") : QStringLiteral("0|")) + f.path;
    out.insert(QStringLiteral("prefs/scratchDisks"), disks);
    out.insert(QStringLiteral("prefs/scratchLimitMb"), scratchLimitMb);
    out.insert(QStringLiteral("prefs/memoryPercent"), memoryPercent);
    out.insert(QStringLiteral("prefs/historyStates"), historyStates);
    out.insert(QStringLiteral("prefs/cacheLevels"), cacheLevels);
    out.insert(QStringLiteral("prefs/cacheTileSize"), cacheTileSize);
    out.insert(QStringLiteral("prefs/quickFormat"), quickFormat);
    out.insert(QStringLiteral("prefs/quickTransparency"), quickTransparency);
    out.insert(QStringLiteral("prefs/quickSmaller"), quickSmaller);
    out.insert(QStringLiteral("prefs/quickQuality"), quickQuality);
    out.insert(QStringLiteral("prefs/quickWebpLossless"), quickWebpLossless);
    out.insert(QStringLiteral("prefs/quickWebpQuality"), quickWebpQuality);
    out.insert(QStringLiteral("prefs/quickAskLocation"), quickAskLocation);
    out.insert(QStringLiteral("prefs/quickCopyright"), quickCopyright);
    out.insert(QStringLiteral("prefs/quickSrgb"), quickSrgb);
    out.insert(QStringLiteral("prefs/useGpu"), useGpu);
    out.insert(QStringLiteral("prefs/lowLatency"), lowLatency);
    out.insert(QStringLiteral("prefs/crashReports"), crashReports);
    out.insert(QStringLiteral("prefs/uiScale"), uiScale);
    // Langue : n'est enregistrée qu'une fois choisie (sinon elle suit le système)
    if (language != i18n::savedLanguage() || s.contains(QStringLiteral("prefs/language"))) out.insert(QStringLiteral("prefs/language"), language);
    out.insert(QStringLiteral("prefs/guideColor"), guideColor);
    out.insert(QStringLiteral("prefs/guideStyle"), guideStyle);
    out.insert(QStringLiteral("prefs/artboardGuideColor"), artboardGuideColor);
    out.insert(QStringLiteral("prefs/artboardGuideStyle"), artboardGuideStyle);
    out.insert(QStringLiteral("prefs/inactiveArtboardGuides"), inactiveArtboardGuides);
    out.insert(QStringLiteral("prefs/gridColor"), gridColor);
    out.insert(QStringLiteral("prefs/gridStyle"), gridStyle);
    out.insert(QStringLiteral("prefs/gridEvery"), gridEvery);
    out.insert(QStringLiteral("prefs/checkerSize"), checkerSize);
    out.insert(QStringLiteral("prefs/checkerColors"), checkerColors);
    out.insert(QStringLiteral("prefs/checkerLight"), checkerLight);
    out.insert(QStringLiteral("prefs/checkerDark"), checkerDark);
    out.insert(QStringLiteral("prefs/showBrushLeash"), showBrushLeash);
    out.insert(QStringLiteral("prefs/brushLeashColor"), brushLeashColor);
    out.insert(QStringLiteral("prefs/paintingCursor"), paintingCursor);
    out.insert(QStringLiteral("prefs/brushTipOutline"), brushTipOutline);
    out.insert(QStringLiteral("prefs/showCrosshairInBrushTip"), showCrosshairInBrushTip);
    out.insert(QStringLiteral("prefs/showOnlyCrosshairWhilePainting"), showOnlyCrosshairWhilePainting);
    out.insert(QStringLiteral("prefs/noCursorWhilePainting"), noCursorWhilePainting);
    out.insert(QStringLiteral("prefs/brushResultPreview"), brushResultPreview);
    out.insert(QStringLiteral("prefs/otherCursors"), otherCursors);
    out.insert(QStringLiteral("prefs/brushPreviewColor"), brushPreviewColor);
    out.insert(QStringLiteral("prefs/gamutColor"), gamutColor);
    out.insert(QStringLiteral("prefs/gamutOpacity"), gamutOpacity);
    out.insert(QStringLiteral("prefs/gridUnit"), gridUnit);
    out.insert(QStringLiteral("prefs/rulerUnit"), rulerUnit);
    out.insert(QStringLiteral("prefs/typeUnit"), typeUnit);
    out.insert(QStringLiteral("prefs/columnWidth"), columnWidth);
    out.insert(QStringLiteral("prefs/columnGutter"), columnGutter);
    out.insert(QStringLiteral("prefs/columnWidthUnit"), columnWidthUnit);
    out.insert(QStringLiteral("prefs/columnGutterUnit"), columnGutterUnit);
    out.insert(QStringLiteral("prefs/traditionalPoints"), traditionalPoints);
    out.insert(QStringLiteral("prefs/printResolution"), printResolution);
    out.insert(QStringLiteral("prefs/screenResolution"), screenResolution);
    out.insert(QStringLiteral("prefs/printResolutionPerCm"), printResolutionPerCm);
    out.insert(QStringLiteral("prefs/screenResolutionPerCm"), screenResolutionPerCm);
    for (int i = 0; i < 4; ++i) {
        out.insert(QStringLiteral("prefs/canvasBorder") + (i ? QString::number(i) : QString()), canvasBorder[static_cast<size_t>(i)]);
        out.insert(QStringLiteral("prefs/pasteboard%1").arg(i), pasteboard[static_cast<size_t>(i)]);
        out.insert(QStringLiteral("prefs/pasteboardCustom%1").arg(i), pasteboardCustom[static_cast<size_t>(i)].name());
    }
    out.insert(QStringLiteral("prefs/subdivisions"), subdivisions);
    out.insert(QStringLiteral("prefs/sliceColor"), sliceColor);
    out.insert(QStringLiteral("prefs/smartGuideColor"), smartGuideColor);
    out.insert(QStringLiteral("prefs/showSliceNumbers"), showSliceNumbers);
    out.insert(QStringLiteral("prefs/hoverLineColor"), hoverLineColor);
    out.insert(QStringLiteral("prefs/hoverLineWidth"), hoverLineWidth);
    out.insert(QStringLiteral("prefs/hoverPanelColor"), hoverPanelColor);
    out.insert(QStringLiteral("prefs/controlColor"), controlColor);
    out.insert(QStringLiteral("prefs/textAutoSize"), textAutoSize);
    out.insert(QStringLiteral("prefs/textEscCommits"), textEscCommits);
    out.insert(QStringLiteral("prefs/textPlaceholder"), textPlaceholder);
    out.insert(QStringLiteral("prefs/textAutoLists"), textAutoLists);
    out.insert(QStringLiteral("prefs/vectorsOnPixels"), vectorsOnPixels);
    out.insert(QStringLiteral("prefs/recentFonts"), recentFonts);
    out.insert(QStringLiteral("prefs/textSpelling"), textSpelling);
    out.insert(QStringLiteral("prefs/textAlternates"), textAlternates);
    return out;
}

// Seulement ce qui a changé depuis la dernière lecture ou le dernier enregistrement : une autre fenêtre d'Imagine garde ses
// propres changements (PhotoCraft #475)
void Preferences::save() const
{
    QSettings s;
    s.sync(); // ce que l'autre a écrit
    const QVariantMap now = values();
    for (auto it = now.cbegin(); it != now.cend(); ++it)
        if (stored.value(it.key()) != it.value() || !s.contains(it.key())) s.setValue(it.key(), it.value());
    stored = now;
    currentPoints = traditionalPoints ? kTraditionalPoints : 72.0;
    currentColumn = columnWidth, currentGutter = columnGutter;
}

Checkerboard Checkerboard::current;

Checkerboard Checkerboard::from(const Preferences& prefs)
{
    static const int cells[] = {0, 4, 8, 16};
    static const QRgb pairs[Preferences::kCustomCheckerColors][2] = {{0xffffff, 0xcccccc}, {0x999999, 0x666666}, {0x333333, 0x666666}, {0xffffff, 0xffcccc},
                                                                     {0xffffff, 0xffd8bd}, {0xffffff, 0xcce4cc}, {0xffffff, 0xcce0f8}, {0xffffff, 0xdcccf8}};
    Checkerboard c;
    c.cell = cells[std::clamp(prefs.checkerSize, 0, 3)];
    if (prefs.checkerColors >= Preferences::kCustomCheckerColors) {
        c.light = prefs.checkerLight;
        c.dark = prefs.checkerDark;
    } else {
        const auto& pair = pairs[std::max(0, prefs.checkerColors)];
        c.light = QColor(pair[0]);
        c.dark = QColor(pair[1]);
    }
    return c;
}

void Checkerboard::paint(QPainter& p, const QRect& r, int side) const
{
    p.fillRect(r, cell ? light : QColor(Qt::white));
    if (!cell) return;
    for (int y = 0; y < r.height(); y += side)
        for (int x = (y / side) % 2 ? 0 : side; x < r.width(); x += 2 * side) p.fillRect(QRect(r.x() + x, r.y() + y, side, side) & r, dark);
}

double Preferences::unitPixels(int unit, double extent, double dpi)
{
    const double points = pointsPerInch();
    const double perUnit[7] = {1, dpi, dpi / 2.54, dpi / 25.4, dpi / points, 12 * dpi / points, extent / 100};
    return perUnit[std::clamp(unit, 0, 6)];
}

double Preferences::pointsPerInch() { return currentPoints; }

std::pair<double, double> Preferences::columns() { return {currentColumn, currentGutter}; }

QStringList Preferences::unitNames()
{
    return {QCoreApplication::translate("Preferences", "Pixels"), QCoreApplication::translate("Preferences", "Pouces"), QCoreApplication::translate("Preferences", "Centimètres"), QCoreApplication::translate("Preferences", "Millimètres"), QCoreApplication::translate("Preferences", "Points"), QCoreApplication::translate("Preferences", "Picas"), QCoreApplication::translate("Preferences", "Pourcentage")};
}

QColor Preferences::pasteboardColor(int slot) const
{
    const size_t i = static_cast<size_t>(std::clamp(slot, 0, 3));
    // Par défaut, le gris du thème sombre (#191919, PhotoCraft #25943) ; gris foncé, moyen et clair (#25945)
    static const int grays[5] = {25, 0, 51, 98, 191};
    if (pasteboard[i] == 5) return pasteboardCustom[i];
    const int g = grays[std::clamp(pasteboard[i], 0, 4)];
    return QColor(g, g, g);
}

int Preferences::unitDecimals(int unit)
{
    static const int decimals[7] = {0, 3, 2, 1, 1, 2, 1};
    return decimals[std::clamp(unit, 0, 6)];
}

double Preferences::gridPixels(double extent, double dpi) const
{
    const double px = gridEvery * unitPixels(gridUnit, extent, dpi);
    // 1 cm à 635 ppp fait 250 pixels, pas 249,99999999999997 (PhotoCraft)
    const double whole = std::round(px);
    return std::max(std::abs(px - whole) <= std::max(whole, 1.0) * 1e-9 ? whole : px, 0.5);
}

QStringList preferencePageIds()
{
    QStringList ids;
    for (const Page& p : kPages) ids << QLatin1String(p.id);
    return ids;
}

namespace {
// La table des disques de travail, ses flèches et « Ajouter un disque… » : page des Préférences et boîte du lancement
QVBoxLayout* scratchDiskList(QDialog& dlg, const QList<Preferences::ScratchFolder>& folders, ScratchTable*& disks)
{
    disks = new ScratchTable(folders);
    disks->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    const auto pickDisk = [&dlg](const QString& from) {
        return QFileDialog::getExistingDirectory(&dlg, QCoreApplication::translate("Preferences", "Dossier du disque de travail"), from);
    };
    QObject::connect(disks, &QTreeWidget::itemDoubleClicked, &dlg, [pickDisk, disks = disks](QTreeWidgetItem* item, int column) {
        if (column == ScratchTable::Active || item->data(ScratchTable::Disk, ScratchTable::kDrive).toInt() >= 0) return; // la case ; un disque ne se choisit pas
        const QString was = item->data(ScratchTable::Disk, ScratchTable::kPath).toString();
        if (was == Preferences::kSystemTemp) return; // il se nomme, il ne se choisit pas
        if (const QString dir = pickDisk(was); !dir.isEmpty()) disks->setFolder(item, dir);
    });
    auto* diskButtons = new QVBoxLayout;
    const auto mover = [&](const char* icon, const QString& tip, const char* name, int step) {
        auto* b = new QToolButton;
        b->setIcon(icons::get(QLatin1String(icon)));
        b->setToolTip(tip);
        b->setObjectName(QLatin1String(name));
        b->setEnabled(false);
        QObject::connect(disks, &QTreeWidget::currentItemChanged, b, [b](QTreeWidgetItem* item) { b->setEnabled(item); });
        QObject::connect(b, &QToolButton::clicked, disks, [disks = disks, step] { disks->move(step); });
        diskButtons->addWidget(b);
    };
    mover("chevron-up", QCoreApplication::translate("Preferences", "Monter le disque de travail choisi"), "scratchUp", -1);
    mover("chevron-down", QCoreApplication::translate("Preferences", "Descendre le disque de travail choisi"), "scratchDown", 1);
    diskButtons->addStretch();
    auto* diskRow = new QHBoxLayout;
    diskRow->addWidget(disks, 1);
    diskRow->addLayout(diskButtons);
    auto* addButton = new QPushButton(QCoreApplication::translate("Preferences", "Ajouter un disque…"));
    addButton->setObjectName(QStringLiteral("scratchAdd"));
    QObject::connect(addButton, &QPushButton::clicked, &dlg, [pickDisk, disks = disks] {
        if (const QString dir = pickDisk({}); !dir.isEmpty()) disks->add(dir);
    });
    auto* addRow = new QHBoxLayout;
    addRow->addWidget(addButton);
    addRow->addStretch();
    auto* box = new QVBoxLayout;
    box->addLayout(diskRow);
    box->addLayout(addRow);
    return box;
}
}

bool askScratchDisks(QWidget* parent, Preferences& prefs)
{
    QDialog dlg(parent);
    dlg.setObjectName(QStringLiteral("scratchDiskPreferences"));
    dlg.setWindowTitle(QCoreApplication::translate("Preferences", "Préférences des disques de travail"));
    ScratchTable* disks = nullptr;
    auto* box = new QGroupBox(QCoreApplication::translate("Preferences", "Disques de travail"));
    box->setLayout(scratchDiskList(dlg, prefs.scratchFolders, disks));
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    auto* v = new QVBoxLayout(&dlg);
    v->addWidget(box);
    v->addWidget(buttons);
    dlg.resize(560, dlg.sizeHint().height());
    if (dlg.exec() != QDialog::Accepted) return false;
    const auto chosen = disks->folders();
    if (chosen == prefs.scratchFolders) return false;
    prefs.scratchFolders = chosen;
    return true;
}

bool askPreferences(QWidget* parent, Preferences& prefs, int start, const std::function<void(bool)>& largeTabs, const std::function<void(const Preferences&)>& checker,
                    const std::function<void()>& workspacesRestored)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(QCoreApplication::translate("Preferences", "Préférences"));
    auto* list = new QListWidget;
    list->setObjectName(QStringLiteral("preferencesPages"));
    auto* stack = new QStackedWidget;

    // Général
    // Réinitialiser à la fermeture (PhotoCraft #25928) : la réponse vaut pour ce lancement, même si la boîte est annulée
    auto* resetButton = new QPushButton(QCoreApplication::translate("Preferences", "Réinitialiser les préférences à la fermeture"));
    resetButton->setObjectName(QStringLiteral("prefsResetOnQuit"));
    QObject::connect(resetButton, &QPushButton::clicked, &dlg, [&] {
        QMessageBox box(QMessageBox::Information, QCoreApplication::translate("Preferences", "Préférences"),
                        QCoreApplication::translate("Preferences", "Voulez-vous vraiment réinitialiser les préférences à la fermeture d'Imagine ?"), QMessageBox::Ok | QMessageBox::Cancel, &dlg);
        box.button(QMessageBox::Ok)->setText(QCoreApplication::translate("Preferences", "OK"));
        box.button(QMessageBox::Cancel)->setText(QCoreApplication::translate("Preferences", "Annuler"));
        box.setObjectName(QStringLiteral("resetOnQuitConfirm"));
        if (box.exec() == QMessageBox::Ok) prefs.resetOnQuit = true;
    });
    auto* general = new QFormLayout;
#ifdef Q_OS_WIN // l'autre choix est la boîte de couleurs de Windows (PhotoCraft #21967)
    general->addRow(QCoreApplication::translate("Preferences", "Sélecteur de couleurs :"), greyedCombo({QCoreApplication::translate("Preferences", "Adobe")}));
#endif
    auto* hudPicker = new QComboBox; // PhotoCraft #25923
    hudPicker->setObjectName(QStringLiteral("prefsHudColorPicker"));
    hudPicker->addItems({QCoreApplication::translate("Preferences", "Bande de teinte (petite)"),
                         QCoreApplication::translate("Preferences", "Bande de teinte (moyenne)"),
                         QCoreApplication::translate("Preferences", "Bande de teinte (grande)"),
                         QCoreApplication::translate("Preferences", "Roue chromatique (petite)"),
                         QCoreApplication::translate("Preferences", "Roue chromatique"),
                         QCoreApplication::translate("Preferences", "Roue chromatique (moyenne)"),
                         QCoreApplication::translate("Preferences", "Roue chromatique (grande)")});
    hudPicker->setCurrentIndex(prefs.hudColorPicker);
    general->addRow(QCoreApplication::translate("Preferences", "Sélecteur de couleurs HUD :"), hudPicker);
    // Dans l'ordre de Photoshop, chacune avec son rang dans Preferences::kInterpolations
    auto* interpolation = new QComboBox;
    interpolation->setObjectName(QStringLiteral("prefsImageInterpolation"));
    interpolation->addItem(QCoreApplication::translate("Preferences", "Au plus proche (contours nets)"), 1);
    interpolation->addItem(QCoreApplication::translate("Preferences", "Bilinéaire"), 2);
    interpolation->addItem(QCoreApplication::translate("Preferences", "Bicubique (dégradés lisses)"), 3);
    interpolation->addItem(QCoreApplication::translate("Preferences", "Bicubique plus lisse (agrandissement)"), 4);
    interpolation->addItem(QCoreApplication::translate("Preferences", "Bicubique plus net (réduction)"), 5);
    interpolation->addItem(QCoreApplication::translate("Preferences", "Bicubique automatique"), 0);
    interpolation->setCurrentIndex(interpolation->findData(prefs.imageInterpolation));
    general->addRow(QCoreApplication::translate("Preferences", "Interpolation de l'image :"), interpolation);
    for (int i = 0; i < general->rowCount(); ++i) // de même largeur (PhotoCraft #26366)
        if (auto* item = general->itemAt(i, QFormLayout::FieldRole))
            if (auto* box = qobject_cast<QComboBox*>(item->widget())) box->setFixedWidth(250);
    auto* generalOptions = new QVBoxLayout;
    auto* autoHome = check(QCoreApplication::translate("Preferences", "Afficher automatiquement l'écran d'accueil"), prefs.autoShowHome);
    autoHome->setObjectName(QStringLiteral("prefsAutoShowHome"));
    generalOptions->addWidget(autoHome);
    auto* autoUpdate = check(QCoreApplication::translate("Preferences", "Mettre à jour automatiquement les documents ouverts"), prefs.autoUpdateDocuments);
    autoUpdate->setObjectName(QStringLiteral("prefsAutoUpdateDocuments"));
    autoUpdate->setToolTip(QCoreApplication::translate("Preferences", "Relit un document quand une autre application change son fichier ; un document modifié pose d'abord la question."));
    generalOptions->addWidget(autoUpdate);
    auto* legacyNew = check(QCoreApplication::translate("Preferences", "Utiliser l'interface « Nouveau document » héritée"), prefs.legacyNewDocument);
    legacyNew->setObjectName(QStringLiteral("prefsLegacyNewDocument"));
    legacyNew->setToolTip(QCoreApplication::translate("Preferences", "Fichier › Nouveau ouvre l'ancienne boîte, sur une seule colonne"));
    generalOptions->addWidget(legacyNew);
    generalOptions->addWidget(check(QCoreApplication::translate("Preferences", "Signal sonore à la fin"), false, false));
    auto* exportClipboard = check(QCoreApplication::translate("Preferences", "Exporter le presse-papiers"), prefs.exportClipboard);
    exportClipboard->setObjectName(QStringLiteral("prefsExportClipboard"));
    exportClipboard->setToolTip(QCoreApplication::translate("Preferences", "Les pixels copiés peuvent aussi être collés dans les autres applications."));
    generalOptions->addWidget(exportClipboard);
    auto* shiftTools = check(QCoreApplication::translate("Preferences", "Utiliser Maj pour changer d'outil"), prefs.shiftKeyForTools);
    shiftTools->setObjectName(QStringLiteral("prefsShiftTools"));
    generalOptions->addWidget(shiftTools);
    auto* resizeImageDuringPlace = check(QCoreApplication::translate("Preferences", "Redimensionner l'image lors du placement"), prefs.resizeImageDuringPlace);
    resizeImageDuringPlace->setObjectName(QStringLiteral("prefsResizeImageDuringPlace"));
    generalOptions->addWidget(resizeImageDuringPlace);
    auto* alwaysCreateSmartObjectsWhenPlacing = check(QCoreApplication::translate("Preferences", "Toujours créer des objets dynamiques lors du placement"), prefs.alwaysCreateSmartObjectsWhenPlacing);
    alwaysCreateSmartObjectsWhenPlacing->setObjectName(QStringLiteral("prefsPlaceSmart"));
    generalOptions->addWidget(alwaysCreateSmartObjectsWhenPlacing);
    auto* skipTransformWhenPlacing = check(QCoreApplication::translate("Preferences", "Ignorer la transformation lors du placement"), prefs.skipTransformWhenPlacing);
    skipTransformWhenPlacing->setObjectName(QStringLiteral("prefsSkipPlaceTransform"));
    generalOptions->addWidget(skipTransformWhenPlacing);
    auto* brushLayer = check(QCoreApplication::translate("Preferences", "Créer un calque en peignant sur du texte ou un objet dynamique"), prefs.createNewLayerWhenBrushing);
    brushLayer->setObjectName(QStringLiteral("prefsCreateNewLayerWhenBrushing"));
    generalOptions->addWidget(brushLayer);
    // Réinitialiser toutes les boîtes d'avertissement (Photoshop, PhotoCraft) : après confirmation
    auto* warnings = new QPushButton(QCoreApplication::translate("Preferences", "Réinitialiser toutes les boîtes d'avertissement"));
    warnings->setObjectName(QStringLiteral("prefsResetWarnings"));
    QObject::connect(warnings, &QPushButton::clicked, &dlg, [&dlg] {
        QMessageBox box(QMessageBox::Information, QCoreApplication::translate("Preferences", "Préférences"),
                        QCoreApplication::translate("Preferences", "Afficher à nouveau les boîtes d'avertissement masquées ?"), QMessageBox::Ok | QMessageBox::Cancel, &dlg);
        box.button(QMessageBox::Ok)->setText(QCoreApplication::translate("Preferences", "OK"));
        box.button(QMessageBox::Cancel)->setText(QCoreApplication::translate("Preferences", "Annuler"));
        box.setObjectName(QStringLiteral("resetWarningsConfirm"));
        if (box.exec() != QMessageBox::Ok) return;
        // Une question revenue se voit aussi dans la page Gestion des fichiers, sans quoi OK la referait taire
        const Preferences before = Preferences::load();
        resetWarningDialogs();
        const Preferences now = Preferences::load();
        const auto follow = [&dlg](const char* name, int was, int is) {
            if (auto* c = dlg.findChild<QComboBox*>(QLatin1String(name)); c && was != is) c->setCurrentIndex(is);
        };
        follow("prefsImagePreviews", before.imagePreviews, now.imagePreviews);
        follow("prefsMaximizePsd", before.maximizePsd, now.maximizePsd);
    });
    auto* resets = new QHBoxLayout;
    resets->addWidget(resetButton);
    resets->addWidget(warnings);
    resets->addStretch();
    generalOptions->addLayout(resets);
    stack->addWidget(page({group(QString(), general), group(QCoreApplication::translate("Preferences", "Options"), generalOptions)}));

    stack->addWidget(notYet()); // Intégrations IA

    // Interface : Apparence, Présentation puis Options (PhotoCraft #15554)
    auto *look = new QFormLayout, *presentation = new QFormLayout;
    auto* interfaceOptions = new QVBoxLayout;
    look->addRow(QCoreApplication::translate("Preferences", "Thème de couleur :"), greyedCombo({QCoreApplication::translate("Preferences", "Sombre")}));
    // Langue de l'interface, chacune dans sa propre langue, comme dans Photoshop
    auto* language = new QComboBox;
    language->setObjectName(QStringLiteral("prefsLanguage"));
    for (const i18n::Language& l : i18n::languages()) language->addItem(l.name, l.code);
    language->setCurrentIndex(std::max(0, language->findData(prefs.language)));
    presentation->addRow(QCoreApplication::translate("Preferences", "Langue de l'interface :"), language);
    presentation->addRow(QCoreApplication::translate("Preferences", "Taille du texte de l'interface :"), greyedCombo({QCoreApplication::translate("Preferences", "Petite")}));
    auto* uiScale = new QComboBox;
    uiScale->setObjectName(QStringLiteral("prefsUiScale"));
    for (const int percent : Preferences::kUiScales)
        uiScale->addItem(percent ? QStringLiteral("%1 %").arg(percent) : QCoreApplication::translate("Preferences", "Automatique"), percent);
    uiScale->setCurrentIndex(std::max(0, uiScale->findData(prefs.uiScale)));
    uiScale->setToolTip(QCoreApplication::translate("Preferences", "Taille des menus, des panneaux et des boîtes ; Automatique suit l'échelle de l'écran."));
    presentation->addRow(QCoreApplication::translate("Preferences", "Échelle de l'interface :"), uiScale);
    auto* languageNote = new QLabel(QCoreApplication::translate("Preferences", "Les changements prendront effet au prochain lancement d'Imagine."));
    languageNote->setWordWrap(true);
    presentation->addRow(QString(), languageNote);
    // Zone de travail : Couleur et Bordure de chaque mode d'écran, et des documents à plans de travail (PhotoCraft #25948) ;
    // choisir une couleur passe à « Personnalisée » (#25946)
    auto* canvasGrid = new QGridLayout;
    canvasGrid->addWidget(new QLabel(QCoreApplication::translate("Preferences", "Couleur")), 0, 1);
    canvasGrid->addWidget(new QLabel(QCoreApplication::translate("Preferences", "Bordure")), 0, 2);
    const std::array<QString, 4> screens{QCoreApplication::translate("Preferences", "Mode d'affichage standard"), QCoreApplication::translate("Preferences", "Mode plein écran avec barre de menus"),
                                         QCoreApplication::translate("Preferences", "Mode plein écran"), QCoreApplication::translate("Preferences", "Plans de travail")};
    for (int row = 0; row < 4; ++row) {
        const auto slot = static_cast<size_t>(row);
        const QString suffix = row ? QString::number(row) : QString();
        canvasGrid->addWidget(new QLabel(screens[slot]), row + 1, 0);
        auto* canvasColor = new QComboBox;
        canvasColor->setObjectName(QStringLiteral("prefsCanvasColor") + suffix);
        canvasColor->setAccessibleName(screens[slot] + QLatin1Char(' ') + QCoreApplication::translate("Preferences", "Couleur"));
        canvasColor->addItems({QCoreApplication::translate("Preferences", "Par défaut"), QCoreApplication::translate("Preferences", "Noir"), QCoreApplication::translate("Preferences", "Gris foncé"),
                               QCoreApplication::translate("Preferences", "Gris moyen"), QCoreApplication::translate("Preferences", "Gris clair"), QCoreApplication::translate("Preferences", "Personnalisée")});
        canvasColor->insertSeparator(6);
        canvasColor->addItem(QCoreApplication::translate("Preferences", "Choisir une couleur personnalisée…"));
        canvasColor->setCurrentIndex(prefs.pasteboard[slot]);
        QObject::connect(canvasColor, &QComboBox::activated, &dlg, [&prefs, &dlg, canvasColor, slot](int i) {
            if (i > 6) {
                const QColor c = ColorPickerDialog::getColor(prefs.pasteboardCustom[slot], &dlg, QCoreApplication::translate("Preferences", "Sélecteur de couleurs (couleur de la zone de travail)"));
                if (c.isValid()) {
                    prefs.pasteboardCustom[slot] = c;
                    prefs.pasteboard[slot] = 5;
                }
                canvasColor->setCurrentIndex(prefs.pasteboard[slot]);
            } else prefs.pasteboard[slot] = i;
        });
        canvasColor->setToolTip(QCoreApplication::translate("Preferences", "Couleur autour du document."));
        canvasGrid->addWidget(canvasColor, row + 1, 1);
        auto* canvasBorder = new QComboBox;
        canvasBorder->setObjectName(QStringLiteral("prefsCanvasBorder") + suffix);
        canvasBorder->setAccessibleName(screens[slot] + QLatin1Char(' ') + QCoreApplication::translate("Preferences", "Bordure"));
        canvasBorder->addItems({QCoreApplication::translate("Preferences", "Ombre portée"), QCoreApplication::translate("Preferences", "Ligne"), QCoreApplication::translate("Preferences", "Sans")});
        canvasBorder->setCurrentIndex(prefs.canvasBorder[slot]);
        canvasBorder->setToolTip(QCoreApplication::translate("Preferences", "Ce qui sépare le document de la zone qui l'entoure."));
        QObject::connect(canvasBorder, &QComboBox::currentIndexChanged, &dlg, [&prefs, slot](int i) { prefs.canvasBorder[slot] = i; });
        canvasGrid->addWidget(canvasBorder, row + 1, 2);
    }
    look->addRow(QCoreApplication::translate("Preferences", "Zone de travail :"), canvasGrid);
    language->setToolTip(QCoreApplication::translate("Preferences", "Langue des menus, des panneaux et des boîtes de dialogue."));
    auto* homeRecent = check(QCoreApplication::translate("Preferences", "Afficher les fichiers récents sur l'écran d'accueil"), prefs.showHomeRecentFiles);
    homeRecent->setObjectName(QStringLiteral("prefsShowHomeRecentFiles"));
    homeRecent->setToolTip(QCoreApplication::translate("Preferences", "Montre les fichiers ouverts récemment sur l'écran d'accueil ; Fichier › Ouvrir les fichiers récents les garde dans tous les cas."));
    interfaceOptions->addWidget(homeRecent);
    auto* tinted = check(QCoreApplication::translate("Preferences", "Afficher les couches en couleur"), prefs.channelsInColor);
    tinted->setObjectName(QStringLiteral("prefsChannelsInColor"));
    tinted->setToolTip(QCoreApplication::translate("Preferences", "Une couche montrée seule prend sa couleur, sur l'image et dans le panneau Couches ; décochée, elle est en gris."));
    interfaceOptions->addWidget(tinted);
    auto* dynamicSliders = check(QCoreApplication::translate("Preferences", "Curseurs de couleur dynamiques"), prefs.dynamicColorSliders);
    dynamicSliders->setObjectName(QStringLiteral("prefsDynamicColorSliders"));
    dynamicSliders->setToolTip(QCoreApplication::translate("Preferences", "Les curseurs du panneau Couleur montrent la couleur que donnerait chaque position."));
    interfaceOptions->addWidget(dynamicSliders);
    auto* simplified = check(QCoreApplication::translate("Preferences", "Afficher les menus contextuels et déroulants simplifiés"), prefs.simplifiedLayerMenus);
    simplified->setObjectName(QStringLiteral("prefsSimplifiedLayerMenus"));
    simplified->setToolTip(QCoreApplication::translate("Preferences", "Raccourcit les menus du panneau Calques pour un calque de pixels ; décochée, ils montrent toutes les commandes."));
    interfaceOptions->addWidget(simplified);
    auto* outlined = check(QCoreApplication::translate("Preferences", "Afficher le cadre lors du déplacement d'un calque"), prefs.outlineLayerDrags);
    outlined->setObjectName(QStringLiteral("prefsOutlineLayerDrags"));
    outlined->setToolTip(QCoreApplication::translate("Preferences", "Un calque glissé avec l'outil Déplacement ne montre que son cadre jusqu'au relâchement ; décochée, ses pixels suivent le pointeur."));
    interfaceOptions->addWidget(outlined);
    auto* menuColors = check(QCoreApplication::translate("Preferences", "Afficher les couleurs des menus"), prefs.showMenuColors);
    menuColors->setObjectName(QStringLiteral("prefsShowMenuColors"));
    menuColors->setToolTip(QCoreApplication::translate("Preferences", "Montre les couleurs données aux commandes par Édition › Menus."));
    interfaceOptions->addWidget(menuColors);
    auto* systemTitle = check(QCoreApplication::translate("Preferences", "Utiliser la barre de titre du système"), prefs.systemTitleBar);
    systemTitle->setObjectName(QStringLiteral("prefsSystemTitleBar"));
    systemTitle->setToolTip(QCoreApplication::translate("Preferences", "Remplace la barre de titre d'Imagine par celle du système. Prend effet au prochain lancement."));
    interfaceOptions->addWidget(systemTitle);
    auto* fileTitle = check(QCoreApplication::translate("Preferences", "Afficher le nom du fichier dans la barre de titre"), prefs.showFileNameInTitle);
    fileTitle->setObjectName(QStringLiteral("prefsFileNameInTitle"));
    fileTitle->setToolTip(QCoreApplication::translate("Preferences", "Décochée, la barre de titre ne montre que le nom de l'application ; les onglets donnent déjà celui du fichier."));
    interfaceOptions->addWidget(fileTitle);
    stack->addWidget(page({group(QCoreApplication::translate("Preferences", "Apparence"), look), group(QCoreApplication::translate("Preferences", "Présentation"), presentation), group(QCoreApplication::translate("Preferences", "Options"), interfaceOptions)}));

    // Espace de travail : les options de Photoshop, dans l'ordre de PhotoCraft
    auto* autoCollapse = check(QCoreApplication::translate("Preferences", "Réduire automatiquement les panneaux d'icônes"), prefs.autoCollapseIconPanels);
    autoCollapse->setObjectName(QStringLiteral("prefsAutoCollapse"));
    autoCollapse->setToolTip(QCoreApplication::translate("Preferences", "Referme les panneaux d'icônes développés dès que vous cliquez ailleurs."));
    auto* workspace = new QVBoxLayout;
    workspace->addWidget(autoCollapse);
    auto* autoShow = check(QCoreApplication::translate("Preferences", "Afficher automatiquement les panneaux masqués"), prefs.autoShowHiddenPanels);
    autoShow->setObjectName(QStringLiteral("prefsAutoShowPanels"));
    autoShow->setToolTip(QCoreApplication::translate("Preferences", "Montre les panneaux masqués quand le pointeur atteint leur bord de l'espace de travail."));
    workspace->addWidget(autoShow);
    auto* openAsTabs = check(QCoreApplication::translate("Preferences", "Ouvrir les documents sous forme d'onglets"), prefs.openAsTabs);
    openAsTabs->setObjectName(QStringLiteral("prefsOpenAsTabs"));
    openAsTabs->setToolTip(QCoreApplication::translate("Preferences", "Ouvre les documents dans des onglets, non dans des fenêtres flottantes."));
    workspace->addWidget(openAsTabs);
    auto* docking = check(QCoreApplication::translate("Preferences", "Activer l'ancrage des fenêtres de document flottantes"), prefs.dockFloatingWindows);
    docking->setObjectName(QStringLiteral("prefsDockFloating"));
    docking->setToolTip(QCoreApplication::translate("Preferences", "Une fenêtre de document glissée sur la barre d'onglets s'y ancre. Ctrl pendant le glissement fait l'inverse."));
    workspace->addWidget(docking);
    auto* large = check(QCoreApplication::translate("Preferences", "Grands onglets"), prefs.largeTabs);
    large->setObjectName(QStringLiteral("prefsLargeTabs"));
    large->setToolTip(QCoreApplication::translate("Preferences", "Agrandit les onglets des documents."));
    if (largeTabs) QObject::connect(large, &QCheckBox::toggled, &dlg, largeTabs);
    workspace->addWidget(large);
    auto* moreWorkspace = new QVBoxLayout;
    auto* narrow = check(QCoreApplication::translate("Preferences", "Activer la barre d'options étroite"), prefs.narrowOptions);
    narrow->setObjectName(QStringLiteral("prefsNarrowOptions"));
    narrow->setToolTip(QCoreApplication::translate("Preferences", "Resserre les commandes de la barre d'options pour laisser plus de place à l'espace de travail."));
    moreWorkspace->addWidget(narrow);
    // Remet tout de suite dans les listes les espaces prédéfinis supprimés (PhotoCraft #26020)
    auto* restoreWorkspaces = new QPushButton(QCoreApplication::translate("Preferences", "Restaurer les espaces de travail par défaut"));
    restoreWorkspaces->setObjectName(QStringLiteral("prefsRestoreWorkspaces"));
    QObject::connect(restoreWorkspaces, &QPushButton::clicked, &dlg, [&dlg, workspacesRestored] {
        QSettings().remove(QStringLiteral("workspace/deletedBuiltin"));
        if (workspacesRestored) workspacesRestored();
        QMessageBox::information(&dlg, QCoreApplication::translate("Preferences", "Préférences"), QCoreApplication::translate("Preferences", "Tous les espaces de travail prédéfinis sont de nouveau disponibles."));
    });
    auto* restoreRow = new QHBoxLayout;
    restoreRow->addWidget(restoreWorkspaces);
    restoreRow->addStretch();
    moreWorkspace->addLayout(restoreRow);
    stack->addWidget(page({group(QCoreApplication::translate("Preferences", "Options"), workspace), group(QCoreApplication::translate("Preferences", "Plus d'options"), moreWorkspace)}));

    // Notifications (PhotoCraft #17388, #17389, #17390) : la ligne d'introduction, les alertes système, le seul réglage
    // des info-bulles, puis le mode silencieux avec, sous lui, les info-bulles enrichies
    auto* notifications = new QVBoxLayout;
    auto* intro = new QLabel(QCoreApplication::translate("Preferences", "Définissez vos préférences de notification."));
    notifications->addWidget(intro);
    auto* alerts = new QHBoxLayout;
    auto* info = new QLabel;
    info->setPixmap(icons::get(QStringLiteral("info")).pixmap(16, 16));
    alerts->addWidget(info);
    alerts->addWidget(new QLabel(QCoreApplication::translate("Preferences", "Alertes système (toujours actives)")));
    alerts->addStretch();
    notifications->addLayout(alerts);
    auto* tooltips = check(QCoreApplication::translate("Preferences", "Info-bulles"), prefs.showTooltips);
    tooltips->setObjectName(QStringLiteral("prefsTooltips"));
    notifications->addWidget(tooltips);
    auto* quiet = check(QCoreApplication::translate("Preferences", "Activer le mode silencieux"), prefs.quietMode);
    quiet->setObjectName(QStringLiteral("prefsQuietMode"));
    notifications->addWidget(quiet);
    auto* rich = check(QCoreApplication::translate("Preferences", "Info-bulles enrichies"), prefs.richTooltipsOn(), !prefs.quietMode);
    rich->setObjectName(QStringLiteral("prefsRichTooltips"));
    auto* richHelp = new QLabel(QCoreApplication::translate("Preferences", "Le survol d'un outil de la barre d'outils montre une carte avec son nom, son raccourci et ce qu'il fait."));
    richHelp->setWordWrap(true);
    richHelp->setEnabled(!prefs.quietMode);
    auto* richBox = new QVBoxLayout;
    richBox->setContentsMargins(20, 0, 0, 0);
    richBox->addWidget(rich);
    richBox->addWidget(richHelp);
    notifications->addLayout(richBox);
    notifications->addStretch();
    // Le mode silencieux grise et décoche les info-bulles enrichies ; leur propre réglage revient quand il s'éteint
    bool richSaved = prefs.richTooltips;
    QObject::connect(rich, &QCheckBox::toggled, &dlg, [&richSaved, quiet](bool on) {
        if (!quiet->isChecked()) richSaved = on;
    });
    QObject::connect(quiet, &QCheckBox::toggled, &dlg, [rich, richHelp, &richSaved](bool on) {
        rich->setEnabled(!on);
        richHelp->setEnabled(!on);
        const QSignalBlocker block(rich);
        rich->setChecked(!on && richSaved);
    });
    stack->addWidget(page({group(QString(), notifications)}));

    // Outils : chaque réglage a son explication au survol (PhotoCraft #19008)
    auto* wheel = check(QCoreApplication::translate("Preferences", "Zoom avec la molette de défilement"), prefs.wheelZooms);
    auto* animated = check(QCoreApplication::translate("Preferences", "Zoom animé"), prefs.animatedZoom);
    auto* resizes = check(QCoreApplication::translate("Preferences", "Le zoom redimensionne les fenêtres"), prefs.zoomResizesWindows);
    auto* clicked = check(QCoreApplication::translate("Preferences", "Zoomer sur le point cliqué"), prefs.zoomClickedToCenter);
    auto* arrows = check(QCoreApplication::translate("Preferences", "Les flèches tournent la pointe de la forme"), prefs.arrowsRotateTip);
    arrows->setObjectName(QStringLiteral("arrowsRotateTip"));
    auto* tools = new QVBoxLayout;
    auto* gestures = check(QCoreApplication::translate("Preferences", "Activer les gestes"), prefs.touchGestures);
    gestures->setObjectName(QStringLiteral("touchGestures"));
    gestures->setToolTip(QCoreApplication::translate("Preferences", "Le pincement et le balayage sur un écran tactile ou un pavé tactile zooment et déplacent le document."));
    tools->addWidget(gestures);
    auto* spring = check(QCoreApplication::translate("Preferences", "Raccourcis d’outils temporaires"), prefs.springTools);
    spring->setObjectName(QStringLiteral("springTools"));
    spring->setToolTip(QCoreApplication::translate("Preferences", "Un raccourci d’outil maintenu ne prend cet outil que le temps de l’appui."));
    tools->addWidget(spring);
    auto* timing = spin(200, 2000, prefs.springTimingMs);
    timing->setSingleStep(50);
    timing->setSuffix(QStringLiteral(" ms"));
    timing->setToolTip(QCoreApplication::translate("Preferences", "Au-delà de cette durée, relâcher la touche rend l’outil d’avant."));
    timing->setObjectName(QStringLiteral("springTimingMs"));
    auto* sensitivity = new QFormLayout;
    sensitivity->addRow(QCoreApplication::translate("Preferences", "Durée de maintien de la touche"), timing);
    tools->addLayout(sensitivity);
    sensitivity->setRowVisible(timing, spring->isChecked());
    QObject::connect(spring, &QCheckBox::toggled, sensitivity, [=](bool on) { sensitivity->setRowVisible(timing, on); });
    auto* flick = check(QCoreApplication::translate("Preferences", "Activer le panoramique par balayage"), prefs.flickPanning);
    flick->setObjectName(QStringLiteral("flickPanning"));
    flick->setToolTip(QCoreApplication::translate("Preferences", "Un document lancé avec l’outil Main continue de glisser après le relâchement."));
    tools->addWidget(flick);
    auto* overscroll = check(QCoreApplication::translate("Preferences", "Défilement au-delà des bords"), prefs.overscroll);
    overscroll->setObjectName(QStringLiteral("overscroll"));
    overscroll->setToolTip(QCoreApplication::translate("Preferences", "Permet de faire défiler le document au-delà des bords de la fenêtre."));
    tools->addWidget(overscroll);
    animated->setToolTip(QCoreApplication::translate("Preferences", "Le zoom rejoint son nouveau taux en douceur au lieu d’y sauter ; bouton maintenu avec l’outil Zoom, il est continu."));
    tools->addWidget(animated);
    resizes->setToolTip(QCoreApplication::translate("Preferences", "Zoom avant, Zoom arrière et les taux du menu Affichage ajustent aussi la fenêtre flottante du document."));
    tools->addWidget(resizes);
    wheel->setToolTip(QCoreApplication::translate("Preferences", "Tourner la molette zoome le document au lieu de le faire défiler."));
    tools->addWidget(wheel);
    clicked->setToolTip(QCoreApplication::translate("Preferences", "Un clic avec l’outil Zoom amène aussi le point cliqué au centre de la vue."));
    tools->addWidget(clicked);
    arrows->setToolTip(QCoreApplication::translate("Preferences", "Avec un outil de peinture, les flèches gauche et droite tournent la pointe. Décoché, elles ne la tournent pas."));
    tools->addWidget(arrows);
    auto* hudHardness = check(QCoreApplication::translate("Preferences", "Varier la dureté de la forme ronde selon le mouvement vertical HUD"), prefs.hudVariesHardness);
    hudHardness->setObjectName(QStringLiteral("hudVariesHardness"));
    hudHardness->setToolTip(QCoreApplication::translate("Preferences", "Alt + clic droit glissé verticalement sur l’image règle la dureté d’une forme ronde. Décoché, il règle son opacité."));
    tools->addWidget(hudHardness);
    auto* hudOpacity = check(QCoreApplication::translate("Preferences", "Désactiver l’opacité de la forme selon le mouvement vertical HUD"), prefs.hudKeepsOpacity);
    hudOpacity->setObjectName(QStringLiteral("hudKeepsOpacity"));
    hudOpacity->setToolTip(QCoreApplication::translate("Preferences", "Alt + clic droit glissé verticalement sur l’image ne change jamais l’opacité."));
    tools->addWidget(hudOpacity);
    auto* eraserTip = check(QCoreApplication::translate("Preferences", "Effacer avec la pointe de la forme active en utilisant la gomme d’un stylet"), prefs.eraserTipFromBrush);
    eraserTip->setObjectName(QStringLiteral("eraserTipFromBrush"));
    eraserTip->setToolTip(QCoreApplication::translate("Preferences", "Avec une tablette, le bout gomme du stylet efface avec la pointe de l’outil de peinture actif."));
    tools->addWidget(eraserTip);
    auto* onPixels = check(QCoreApplication::translate("Preferences", "Aligner les outils vectoriels et les transformations sur la grille de pixels"), prefs.vectorsOnPixels);
    onPixels->setObjectName(QStringLiteral("vectorsOnPixels"));
    onPixels->setToolTip(QCoreApplication::translate("Preferences", "Les points des plumes et du Trait, les formes tracées et la transformation d’une forme ou d’un tracé tombent sur des pixels entiers."));
    tools->addWidget(onPixels);
    QObject::connect(onPixels, &QCheckBox::toggled, &dlg, [&prefs](bool on) { prefs.vectorsOnPixels = on; });
    auto* reference = check(QCoreApplication::translate("Preferences", "Afficher le point de référence lors de l’utilisation de la commande Transformation"), prefs.showReferencePoint);
    reference->setObjectName(QStringLiteral("showReferencePoint"));
    reference->setToolTip(QCoreApplication::translate("Preferences", "Montre le point autour duquel une transformation tourne et change d’échelle."));
    tools->addWidget(reference);
    auto* hoverGroups = check(QCoreApplication::translate("Preferences", "Afficher les groupes d’outils au survol dans la barre d’outils"), prefs.toolGroupsOnHover);
    hoverGroups->setObjectName(QStringLiteral("toolGroupsOnHover"));
    hoverGroups->setToolTip(QCoreApplication::translate("Preferences", "Ouvre le groupe d’outils d’un bouton de la barre dès que le pointeur est dessus."));
    tools->addWidget(hoverGroups);
    auto* tablet = check(QCoreApplication::translate("Preferences", "Utiliser la pression de la tablette"), prefs.tabletPressure);
    tablet->setObjectName(QStringLiteral("tabletPressure"));
    tablet->setToolTip(QCoreApplication::translate("Preferences", "La pression, l’inclinaison et la rotation du stylet règlent la forme. Décoché, le stylet peint comme une souris."));
    tools->addWidget(tablet);
    // Courbe de pression (PhotoCraft, pressure_curve_ui.rs) : le même éditeur que les courbes de réponse d'une forme
    auto* pressureRow = new QWidget;
    pressureRow->setObjectName(QStringLiteral("pressureCurveRow"));
    auto* pressureBox = new QVBoxLayout(pressureRow);
    pressureBox->setContentsMargins(20, 0, 0, 0);
    pressureBox->addWidget(new QLabel(QCoreApplication::translate("Preferences", "Courbe de pression")));
    auto* pressureGraph = new CurveEditor([] {});
    pressureGraph->setObjectName(QStringLiteral("pressureCurve"));
    pressureGraph->setFixedSize(180, 180);
    pressureGraph->setResponse([](const img::CurvePoints& points, float x) { return img::ResponseCurve(points).eval(x); }, img::ResponseCurve::kMaxPoints);
    pressureGraph->setPoints(prefs.pressureCurve.points());
    pressureGraph->setAccessibleName(QCoreApplication::translate("Preferences", "Courbe de pression"));
    pressureGraph->setToolTip(QCoreApplication::translate("Preferences", "En abscisse, l’appui sur le stylet ; en ordonnée, la force du trait. Faites glisser les points pour changer la courbe."));
    auto* pressurePresets = new QHBoxLayout;
    const std::tuple<QString, QString, img::CurvePoints> pressures[] = {
        {QCoreApplication::translate("Preferences", "Linéaire"), QCoreApplication::translate("Preferences", "La force du trait suit exactement la pression."), {{0, 0}, {1, 1}}},
        {QCoreApplication::translate("Preferences", "Douce"), QCoreApplication::translate("Preferences", "Un appui léger peint déjà fort."), {{0, 0}, {.3f, .6f}, {1, 1}}},
        {QCoreApplication::translate("Preferences", "Dure"), QCoreApplication::translate("Preferences", "Il faut appuyer fort pour peindre à pleine force."), {{0, 0}, {.6f, .3f}, {1, 1}}}};
    for (const auto& [text, tip, points] : pressures) {
        auto* b = new QPushButton(text);
        b->setToolTip(tip);
        b->setAutoDefault(false);
        QObject::connect(b, &QPushButton::clicked, pressureGraph, [pressureGraph, points] { pressureGraph->setPoints(points); });
        pressurePresets->addWidget(b);
    }
    pressurePresets->addStretch(1);
    pressureBox->addWidget(pressureGraph);
    pressureBox->addLayout(pressurePresets);
    tools->addWidget(pressureRow);
    pressureRow->setVisible(tablet->isChecked());
    QObject::connect(tablet, &QCheckBox::toggled, pressureRow, &QWidget::setVisible);
    auto* bundle = check(QCoreApplication::translate("Preferences", "Regrouper les déplacements avec les flèches dans l’historique"), prefs.bundleNudges);
    bundle->setObjectName(QStringLiteral("bundleNudges"));
    bundle->setToolTip(QCoreApplication::translate("Preferences", "Des déplacements rapprochés avec les flèches ne font qu’une étape de l’historique."));
    tools->addWidget(bundle);
    auto* pause = spin(100, 10000, prefs.nudgeBundlePauseMs);
    pause->setToolTip(QCoreApplication::translate("Preferences", "La plus longue pause entre deux déplacements qui les laisse dans la même étape de l’historique."));
    pause->setObjectName(QStringLiteral("nudgeBundlePauseMs"));
    pause->setSuffix(QStringLiteral(" ms"));
    auto* delay = new QFormLayout;
    delay->addRow(QCoreApplication::translate("Preferences", "Délai entre deux déplacements"), pause);
    tools->addLayout(delay);
    delay->setRowVisible(pause, bundle->isChecked());
    QObject::connect(bundle, &QCheckBox::toggled, delay, [=](bool on) { delay->setRowVisible(pause, on); });
    auto* scrubby = check(QCoreApplication::translate("Preferences", "Activer le zoom par glissement"), true, false);
    scrubby->setToolTip(QCoreApplication::translate("Preferences", "Glisser avec l’outil Zoom change le taux en continu. Toujours actif."));
    tools->addWidget(scrubby);
    auto* values = new QComboBox;
    values->setObjectName(QStringLiteral("transformationValues"));
    values->addItem(QCoreApplication::translate("Preferences", "Jamais"), 0);
    values->insertSeparator(1);
    values->addItem(QCoreApplication::translate("Preferences", "En haut à gauche"), 1);
    values->addItem(QCoreApplication::translate("Preferences", "En haut à droite"), 2);
    values->addItem(QCoreApplication::translate("Preferences", "En bas à gauche"), 3);
    values->addItem(QCoreApplication::translate("Preferences", "En bas à droite"), 4);
    values->setCurrentIndex(values->findData(prefs.transformationValues));
    values->setToolTip(QCoreApplication::translate("Preferences", "La taille, l’angle ou le déplacement montrés près du pointeur pendant un geste, et leur place."));
    auto* shown = new QFormLayout;
    shown->addRow(QCoreApplication::translate("Preferences", "Afficher les valeurs de transformation :"), values);
    stack->addWidget(page({group(QCoreApplication::translate("Preferences", "Options"), tools), group(QString(), shown)}));

    // Journal de l'historique
    auto* logOn = check(QCoreApplication::translate("Preferences", "Journal de l'historique"), prefs.historyLog);
    logOn->setObjectName(QStringLiteral("prefHistoryLog"));
    auto* logTo = new QComboBox;
    logTo->addItems({QCoreApplication::translate("Preferences", "Métadonnées"), QCoreApplication::translate("Preferences", "Fichier texte"), QCoreApplication::translate("Preferences", "Les deux")});
    logTo->setObjectName(QStringLiteral("prefHistoryLogTo"));
    logTo->setCurrentIndex(prefs.historyLogTo);
    auto* logFile = new QLineEdit(prefs.historyLogFile);
    logFile->setObjectName(QStringLiteral("prefHistoryLogFile"));
    auto* logChoose = new QPushButton(QCoreApplication::translate("Preferences", "Choisir…"));
    auto* logDetail = new QComboBox;
    logDetail->setObjectName(QStringLiteral("prefHistoryLogDetail"));
    logDetail->addItems({QCoreApplication::translate("Preferences", "Sessions seulement"), QCoreApplication::translate("Preferences", "Concis"), QCoreApplication::translate("Preferences", "Détaillé")});
    logDetail->setCurrentIndex(prefs.historyLogDetail);
    const auto chooseLog = [&dlg, logFile] {
        const QString start = logFile->text().isEmpty() ? QStringLiteral("journal.txt") : logFile->text();
        const QString path = QFileDialog::getSaveFileName(&dlg, QCoreApplication::translate("Preferences", "Journal de l'historique"), start,
                                                          QCoreApplication::translate("Preferences", "Fichiers texte (*.txt);;Tous les fichiers (*)"), nullptr, QFileDialog::DontConfirmOverwrite);
        if (!path.isEmpty()) logFile->setText(path);
    };
    QObject::connect(logChoose, &QPushButton::clicked, &dlg, chooseLog);
    auto* logRow = new QHBoxLayout;
    logRow->addWidget(logFile, 1);
    logRow->addWidget(logChoose);
    auto* logBox = new QFormLayout;
    logBox->addRow(logOn);
    logBox->addRow(QCoreApplication::translate("Preferences", "Enregistrer les éléments du journal dans :"), logTo);
    logBox->addRow(QCoreApplication::translate("Preferences", "Fichier :"), logRow);
    logBox->addRow(QCoreApplication::translate("Preferences", "Éléments du journal :"), logDetail);
    const auto logRows = [=] {
        for (QWidget* w : std::initializer_list<QWidget*>{logTo, logDetail}) w->setEnabled(logOn->isChecked());
        for (QWidget* w : std::initializer_list<QWidget*>{logFile, logChoose}) w->setEnabled(logOn->isChecked() && logTo->currentIndex() != 0);
    };
    logRows();
    QObject::connect(logOn, &QCheckBox::toggled, &dlg, logRows);
    QObject::connect(logTo, &QComboBox::currentIndexChanged, &dlg, logRows);
    // Coché sans fichier : le demander, comme Photoshop
    QObject::connect(logOn, &QCheckBox::clicked, &dlg, [logTo, logFile, chooseLog](bool on) {
        if (on && logTo->currentIndex() != 0 && logFile->text().isEmpty()) chooseLog();
    });
    QObject::connect(logTo, &QComboBox::activated, &dlg, [logFile, chooseLog](int to) {
        if (to != 0 && logFile->text().isEmpty()) chooseLog();
    });
    stack->addWidget(page({group(QCoreApplication::translate("Preferences", "Journal de l'historique"), logBox)}));

    // Gestion des fichiers
    auto* recent = new WholeField(0, 100, prefs.recentFiles);
    recent->setObjectName(QStringLiteral("prefsRecentFiles"));
    auto* recentRow = new QWidget;
    auto* recentLine = new QHBoxLayout(recentRow);
    recentLine->setContentsMargins(0, 0, 0, 0);
    recentLine->addWidget(recent);
    recentLine->addWidget(new QLabel(QCoreApplication::translate("Preferences", " fichiers")));
    recentLine->addStretch();
    // Aperçus d'image et compatibilité PSD : les trois choix de PhotoCraft
    const auto askCombo = [](const QString& name, int value) {
        auto* c = new QComboBox;
        c->setObjectName(name);
        c->addItems({QCoreApplication::translate("Preferences", "Toujours"), QCoreApplication::translate("Preferences", "Jamais"), QCoreApplication::translate("Preferences", "Demander")});
        c->setCurrentIndex(value);
        return c;
    };
    auto* previews = askCombo(QStringLiteral("prefsImagePreviews"), prefs.imagePreviews);
    auto* maximize = askCombo(QStringLiteral("prefsMaximizePsd"), prefs.maximizePsd);
    auto* files = new QFormLayout;
    files->addRow(QCoreApplication::translate("Preferences", "Aperçus d'image :"), previews);
    auto* extension = new QComboBox; // PhotoCraft #1941, #25903
    extension->setObjectName(QStringLiteral("prefsFileExtension"));
    extension->addItems({QCoreApplication::translate("Preferences", "Minuscules"), QCoreApplication::translate("Preferences", "Majuscules")});
    extension->setCurrentIndex(prefs.lowercaseExtension ? 0 : 1);
    files->addRow(QCoreApplication::translate("Preferences", "Extension de fichier :"), extension);
    auto* background = check(QCoreApplication::translate("Preferences", "Enregistrer en arrière-plan"), prefs.backgroundSave);
    background->setObjectName(QStringLiteral("prefsBackgroundSave"));
    background->setToolTip(QCoreApplication::translate("Preferences", "Continuer à travailler pendant qu'un grand document s'enregistre. Sinon, la fenêtre attend la fin."));
    files->addRow(background);
    auto* recovery = check(QCoreApplication::translate("Preferences", "Enregistrer automatiquement les informations de récupération toutes les"), prefs.autoRecovery);
    recovery->setObjectName(QStringLiteral("prefsAutoRecovery"));
    auto* recoveryEvery = new QComboBox;
    recoveryEvery->setObjectName(QStringLiteral("prefsRecoveryMinutes"));
    for (const int m : Preferences::kRecoveryMinutes)
        recoveryEvery->addItem(m == 60 ? QCoreApplication::translate("Preferences", "1 heure") : QCoreApplication::translate("Preferences", "%1 minutes").arg(m), m);
    recoveryEvery->setCurrentIndex(recoveryEvery->findData(Preferences::nearestRecoveryMinutes(prefs.recoveryMinutes)));
    recoveryEvery->setEnabled(prefs.autoRecovery);
    QObject::connect(recovery, &QCheckBox::toggled, recoveryEvery, &QWidget::setEnabled);
    auto* recoveryLine = new QHBoxLayout;
    recoveryLine->addWidget(recovery);
    recoveryLine->addWidget(recoveryEvery);
    recoveryLine->addStretch();
    files->addRow(recoveryLine);
    auto* recoverOnLaunch = check(QCoreApplication::translate("Preferences", "Rouvrir au lancement les documents récupérés"), prefs.recoverOnLaunch);
    recoverOnLaunch->setObjectName(QStringLiteral("prefsRecoverOnLaunch"));
    files->addRow(recoverOnLaunch);
    // Avant la question de compatibilité, comme dans PhotoCraft (#25913)
    auto* ignoreRotation = check(QCoreApplication::translate("Preferences", "Ignorer les métadonnées de rotation"), prefs.ignoreRotation);
    ignoreRotation->setObjectName(QStringLiteral("prefsIgnoreRotation"));
    files->addRow(ignoreRotation);
    auto* ignoreExifProfile = check(QCoreApplication::translate("Preferences", "Ignorer la balise de profil EXIF"), prefs.ignoreExifProfile);
    ignoreExifProfile->setObjectName(QStringLiteral("prefsIgnoreExifProfile"));
    files->addRow(ignoreExifProfile);
    auto* exrAcesCg = check(QCoreApplication::translate("Preferences", "Ouvrir les EXR sans espace colorimétrique en ACEScg"), prefs.exrAcesCg);
    exrAcesCg->setObjectName(QStringLiteral("prefsExrAcesCg"));
    files->addRow(exrAcesCg);
    files->addRow(QCoreApplication::translate("Preferences", "Maximiser la compatibilité PSD :"), maximize);
    files->addRow(QCoreApplication::translate("Preferences", "La liste des fichiers récents contient :"), recentRow);
    auto* noCopy = check(QCoreApplication::translate("Preferences", "Ne pas ajouter « copie » au nom du fichier lors de l'enregistrement d'une copie"), prefs.doNotAppendCopy);
    noCopy->setObjectName(QStringLiteral("prefsDoNotAppendCopy"));
    files->addRow(noCopy);
    // Un avertissement, une fois ; la case reste cochée (PhotoCraft #25907)
    QObject::connect(noCopy, &QCheckBox::toggled, &dlg, [&dlg](bool on) {
        const QString key = QStringLiteral("dialogs/doNotAppendCopySkip");
        if (!on || QSettings().value(key).toBool()) return;
        QMessageBox box(QMessageBox::Warning, QCoreApplication::translate("Preferences", "Préférences"),
                        QCoreApplication::translate("Preferences", "Enregistrer une copie n'ajoutera plus « copie » au nom de fichier proposé. Si la copie a le même nom et le même dossier qu'un autre document, l'enregistrer peut remplacer ce document par erreur et faire perdre du travail."),
                        QMessageBox::Ok, &dlg);
        box.setObjectName(QStringLiteral("doNotAppendCopyBox"));
        auto* skip = new QCheckBox(QCoreApplication::translate("Preferences", "Ne plus afficher"));
        box.setCheckBox(skip);
        box.exec();
        if (skip->isChecked()) QSettings().setValue(key, true);
    });
    // Dossier des tables 3D : PhotoCraft le garde dans son fichier de préférences, sans champ
    auto* lutFolder = new QLineEdit(prefs.lutFolder);
    lutFolder->setObjectName(QStringLiteral("prefsLutFolder"));
    lutFolder->setClearButtonEnabled(true);
    auto* lutChoose = new QPushButton(QCoreApplication::translate("Preferences", "Choisir…"));
    QObject::connect(lutChoose, &QPushButton::clicked, &dlg, [&dlg, lutFolder] {
        const QString dir = QFileDialog::getExistingDirectory(&dlg, QCoreApplication::translate("Preferences", "Dossier des tables 3D"), lutFolder->text());
        if (!dir.isEmpty()) lutFolder->setText(dir);
    });
    auto* lutRow = new QHBoxLayout;
    lutRow->addWidget(lutFolder, 1);
    lutRow->addWidget(lutChoose);
    files->addRow(QCoreApplication::translate("Preferences", "Dossier des tables 3D :"), lutRow);
    // Lecture des PDF : PhotoCraft a ces trois réglages dans son fichier de préférences, sans champ
    auto* pdfDpi = new QDoubleSpinBox;
    pdfDpi->setObjectName(QStringLiteral("prefsPdfDpi"));
    pdfDpi->setRange(1, 2400);
    pdfDpi->setDecimals(0);
    pdfDpi->setValue(prefs.pdfDpi);
    pdfDpi->setSuffix(QCoreApplication::translate("Preferences", " ppp"));
    auto* pdfFirst = spin(0, 9999, prefs.pdfFirstPage);
    pdfFirst->setObjectName(QStringLiteral("prefsPdfFirstPage"));
    pdfFirst->setSpecialValueText(QCoreApplication::translate("Preferences", "Première"));
    auto* pdfLast = spin(0, 9999, prefs.pdfLastPage);
    pdfLast->setObjectName(QStringLiteral("prefsPdfLastPage"));
    pdfLast->setSpecialValueText(QCoreApplication::translate("Preferences", "Dernière"));
    auto* pdf = new QFormLayout;
    pdf->addRow(QCoreApplication::translate("Preferences", "Résolution :"), pdfDpi);
    pdf->addRow(QCoreApplication::translate("Preferences", "De la page :"), pdfFirst);
    pdf->addRow(QCoreApplication::translate("Preferences", "À la page :"), pdfLast);
    stack->addWidget(page({group(QCoreApplication::translate("Preferences", "Options d'enregistrement des fichiers"), files),
                           group(QCoreApplication::translate("Preferences", "Ouverture des fichiers PDF"), pdf)}));

    // Exportation
    auto* quickFormat = new QComboBox;
    quickFormat->setObjectName(QStringLiteral("prefsQuickFormat"));
    quickFormat->addItems({QStringLiteral("PNG"), QStringLiteral("JPG"), QStringLiteral("GIF"), QStringLiteral("SVG"), QStringLiteral("WebP"), QStringLiteral("OpenEXR")});
    quickFormat->setCurrentIndex(prefs.quickFormat);
    auto* quickTransparency = check(QCoreApplication::translate("Preferences", "Transparence"), prefs.quickTransparency);
    auto* quickSmaller = check(QCoreApplication::translate("Preferences", "Fichier plus petit (8 bits)"), prefs.quickSmaller);
    auto* quickQuality = spin(1, 100, prefs.quickQuality);
    quickQuality->setObjectName(QStringLiteral("prefsQuickQuality"));
    auto* lossless = check(QCoreApplication::translate("Preferences", "Sans perte"), prefs.quickWebpLossless);
    lossless->setObjectName(QStringLiteral("prefsQuickWebpLossless"));
    auto* webpQuality = spin(1, 100, prefs.quickWebpQuality);
    webpQuality->setObjectName(QStringLiteral("prefsQuickWebpQuality"));
    auto* quickQualityLabel = new QLabel(QCoreApplication::translate("Preferences", "Qualité :"));
    auto* formatRow = new QHBoxLayout;
    formatRow->addWidget(new QLabel(QCoreApplication::translate("Preferences", "Format d'exportation rapide :")));
    formatRow->addWidget(quickFormat);
    formatRow->addWidget(quickTransparency);
    formatRow->addWidget(quickSmaller);
    formatRow->addWidget(lossless);
    formatRow->addWidget(quickQualityLabel);
    formatRow->addWidget(quickQuality);
    formatRow->addWidget(webpQuality);
    formatRow->addStretch();
    auto* askLocation = new QRadioButton(QCoreApplication::translate("Preferences", "Demander où exporter à chaque fois"));
    auto* assetsLocation = new QRadioButton(QCoreApplication::translate("Preferences", "Exporter les fichiers dans un dossier de ressources à côté du document actuel"));
    assetsLocation->setObjectName(QStringLiteral("prefsQuickAssets"));
    (prefs.quickAskLocation ? askLocation : assetsLocation)->setChecked(true);
    auto* locationGroup = new QButtonGroup(&dlg);
    locationGroup->addButton(askLocation);
    locationGroup->addButton(assetsLocation);
    auto* noMetadata = new QRadioButton(QCoreApplication::translate("Preferences", "Aucune"));
    auto* copyrightMetadata = new QRadioButton(QCoreApplication::translate("Preferences", "Copyright et coordonnées"));
    (prefs.quickCopyright ? copyrightMetadata : noMetadata)->setChecked(true);
    auto* metadataGroup = new QButtonGroup(&dlg);
    metadataGroup->addButton(noMetadata);
    metadataGroup->addButton(copyrightMetadata);
    auto* quickSrgb = check(QCoreApplication::translate("Preferences", "Convertir en sRVB"), prefs.quickSrgb);
    auto* colorLabel = new QLabel(QCoreApplication::translate("Preferences", "Espace colorimétrique d'exportation rapide :"));
    quickSrgb->setObjectName(QStringLiteral("prefsQuickSrgb"));
    quickTransparency->setObjectName(QStringLiteral("prefsQuickTransparency"));
    copyrightMetadata->setObjectName(QStringLiteral("prefsQuickCopyright"));
    auto* metadataLabel = new QLabel(QCoreApplication::translate("Preferences", "Métadonnées d'exportation rapide :"));
    const auto formatShown = [=] {
        const int f = quickFormat->currentIndex();
        const bool webp = f == 4, exr = f == 5;
        quickTransparency->setVisible(f != 1 && !exr);
        quickSrgb->setVisible(f != 3 && !exr);
        colorLabel->setVisible(f != 3 && !exr);
        quickSmaller->setVisible(f == 0);
        lossless->setVisible(webp);
        webpQuality->setVisible(webp);
        webpQuality->setEnabled(!lossless->isChecked());
        quickQualityLabel->setVisible(f == 1 || webp);
        quickQualityLabel->setEnabled(!webp || !lossless->isChecked());
        quickQuality->setVisible(f == 1);
        const bool metadata = !exr && f != 2;
        metadataLabel->setVisible(metadata);
        noMetadata->setVisible(metadata);
        copyrightMetadata->setVisible(metadata);
    };
    QObject::connect(lossless, &QCheckBox::toggled, &dlg, formatShown);
    QObject::connect(quickFormat, &QComboBox::currentIndexChanged, &dlg, formatShown);
    formatShown();
    auto* quick = new QVBoxLayout;
    quick->addLayout(formatRow);
    quick->addWidget(new QLabel(QCoreApplication::translate("Preferences", "Emplacement d'exportation rapide :")));
    quick->addWidget(askLocation);
    quick->addWidget(assetsLocation);
    quick->addWidget(metadataLabel);
    quick->addWidget(noMetadata);
    quick->addWidget(copyrightMetadata);
    quick->addWidget(colorLabel);
    quick->addWidget(quickSrgb);
    auto* exportAs = new QVBoxLayout;
    exportAs->addWidget(check(QCoreApplication::translate("Preferences", "Utiliser l'ancienne fonction « Exporter sous »"), false, false));
    stack->addWidget(page({group(QCoreApplication::translate("Preferences", "Exportation rapide"), quick), group(QCoreApplication::translate("Preferences", "Exporter sous"), exportAs)}));

    // Performances
    // Utilisation de la mémoire (PhotoCraft memory_usage_rows) ; quand la mémoire de l'ordinateur est inconnue, le pourcentage seul
    const int ram = static_cast<int>(std::min<uint64_t>(img::measureMemory().total >> 20, std::numeric_limits<int>::max()));
    auto* memoryBox = new QFormLayout;
    MemoryUsage* memoryUsage = nullptr;
    WholeField* memoryPercent = nullptr;
    if (ram > MemoryUsage::kLeast) {
        memoryUsage = new MemoryUsage(ram, prefs.memoryPercent, new WholeField(MemoryUsage::kLeast, ram, ram));
        memoryBox->addRow(memoryUsage);
    } else {
        memoryPercent = new WholeField(1, 100, prefs.memoryPercent);
        memoryPercent->setObjectName(QStringLiteral("prefsMemoryPercent"));
        memoryPercent->setToolTip(QCoreApplication::translate("Preferences", "La part de la mémoire de l'ordinateur qu'Imagine peut prendre. Au-delà, d'anciens états d'historique passent sur le disque de travail. Prend effet aussitôt."));
        auto* memoryRow = new QWidget;
        auto* memoryLine = new QHBoxLayout(memoryRow);
        memoryLine->setContentsMargins(0, 0, 0, 0);
        memoryLine->addWidget(memoryPercent);
        memoryLine->addWidget(new QLabel(QStringLiteral("%")));
        memoryLine->addStretch();
        memoryBox->addRow(QCoreApplication::translate("Preferences", "Utilisation de la mémoire :"), memoryRow);
    }
    auto* history = new WholeField(1, 1000, prefs.historyStates); // et son alerte (PhotoCraft #25960)
    history->setObjectName(QStringLiteral("historyStates"));
    auto* cache = new QFormLayout;
    cache->addRow(QCoreApplication::translate("Preferences", "États d'historique :"), history);
    auto* cacheLevels = new WholeField(1, img::kMaxHistogramLevel, prefs.cacheLevels);
    cacheLevels->setObjectName(QStringLiteral("cacheLevels"));
    cache->addRow(QCoreApplication::translate("Preferences", "Niveaux de cache :"), cacheLevels);
    // Taille des tuiles et boutons d'optimisation (PhotoCraft #25958) : ils ne changent que ces deux réglages de la boîte
    auto* cacheTile = new QComboBox;
    cacheTile->setObjectName(QStringLiteral("cacheTileSize"));
    for (int size : Preferences::kCacheTileSizes) cacheTile->addItem(QStringLiteral("%1K").arg(size), size);
    cacheTile->setCurrentIndex(cacheTile->findData(prefs.cacheTileSize));
    cache->addRow(QCoreApplication::translate("Preferences", "Taille de cache des tuiles :"), cacheTile);
    auto* cacheNote = new QLabel(QCoreApplication::translate("Preferences", "La taille des tuiles prend effet au prochain lancement d'Imagine."));
    cacheNote->setEnabled(false);
    cache->addRow(QString(), cacheNote);
    auto* optimize = new QHBoxLayout;
    const struct {
        const char* name;
        QString label, tip;
        int levels, tile;
    } presets[] = {
        {"cacheWeb", QCoreApplication::translate("Preferences", "Web / Conception d'interface"), QCoreApplication::translate("Preferences", "Peu de niveaux de cache et de petites tuiles, pour les petites images à nombreux calques."), 2, 132},
        {"cacheDefault", QCoreApplication::translate("Preferences", "Par défaut / Photos"), QCoreApplication::translate("Preferences", "Les niveaux de cache et la taille de tuile d'origine, pour les images de taille courante."), 4, 1028},
        {"cacheHuge", QCoreApplication::translate("Preferences", "Très grandes dimensions en pixels"), QCoreApplication::translate("Preferences", "Beaucoup de niveaux de cache et de grandes tuiles, pour les très grandes images."), 6, 1028},
    };
    for (const auto& preset : presets) {
        auto* button = new QPushButton(preset.label);
        button->setObjectName(QLatin1String(preset.name));
        button->setToolTip(preset.tip);
        QObject::connect(button, &QPushButton::clicked, &dlg, [cacheLevels, cacheTile, levels = preset.levels, tile = preset.tile] {
            cacheLevels->setValue(levels);
            cacheTile->setCurrentIndex(cacheTile->findData(tile));
        });
        optimize->addWidget(button);
    }
    optimize->addStretch();
    cache->addRow(new QLabel(QCoreApplication::translate("Preferences", "Optimiser les niveaux et la taille du cache pour :")));
    cache->addRow(optimize);
    auto* levelsNote = new QLabel(QCoreApplication::translate("Preferences", "Pour tirer le meilleur du processeur graphique, choisissez au moins 2 niveaux de cache."));
    levelsNote->setObjectName(QStringLiteral("cacheLevelsNote"));
    levelsNote->setWordWrap(true);
    levelsNote->setEnabled(false);
    cache->addRow(levelsNote);
    auto* gpu = check(QCoreApplication::translate("Preferences", "Utiliser le processeur graphique"), prefs.useGpu);
    // Info-bulles (PhotoCraft #25968)
    history->setToolTip(QCoreApplication::translate("Preferences", "Nombre d'annulations que chaque document garde dans le panneau Historique. Prend effet aussitôt."));
    cacheLevels->setToolTip(QCoreApplication::translate("Preferences", "Réduction que le panneau Histogramme peut appliquer à un grand document avant de le compter : plus de niveaux, plus rapide ; moins, plus exact. Prend effet aussitôt."));
    cacheTile->setToolTip(QCoreApplication::translate("Preferences", "Taille des tuiles que la carte graphique affiche : de grandes tuiles conviennent aux grandes images, de petites aux petites images à nombreux calques."));
    gpu->setToolTip(QCoreApplication::translate("Preferences", "Dessine la zone de travail avec la carte graphique, sinon avec le processeur. Prend effet au prochain lancement."));
    auto* gpuBox = new QVBoxLayout;
    // La carte trouvée (PhotoCraft #25956) ; ni choix de moteur ni de carte : Imagine ne dessine qu'avec OpenGL, et le système choisit la carte
    const QString card = GlView::description();
    auto* gpuName = new QLabel(QCoreApplication::translate("Preferences", "Processeur graphique détecté : %1")
                                   .arg(card.isEmpty() ? QCoreApplication::translate("Preferences", "aucun, l’image est dessinée par le processeur") : card));
    gpuName->setObjectName(QStringLiteral("detectedGpu"));
    gpuName->setTextFormat(Qt::PlainText);
    gpuName->setWordWrap(true);
    gpuBox->addWidget(gpuName);
    gpuBox->addWidget(gpu);
    auto* lowLatency = check(QCoreApplication::translate("Preferences", "Dessin à faible latence"), prefs.lowLatency);
    lowLatency->setObjectName(QStringLiteral("prefsLowLatency"));
    lowLatency->setToolTip(QCoreApplication::translate("Preferences", "Montre chaque trait sans attendre le rafraîchissement de l'écran ; l'image peut se déchirer. Sous Wayland, toujours actif. Prend effet au prochain lancement."));
    gpuBox->addWidget(lowLatency);
    auto* gpuNote = new QLabel(QCoreApplication::translate("Preferences", "Prend effet au prochain lancement d'Imagine."));
    gpuNote->setEnabled(false);
    gpuBox->addWidget(gpuNote);
    auto* diagnosticBox = new QVBoxLayout;
    auto* diagnostic = check(QCoreApplication::translate("Preferences", "Activer le diagnostic des plantages"), prefs.crashReports);
    diagnostic->setObjectName(QStringLiteral("crashReports"));
    diagnosticBox->addWidget(diagnostic);
    auto* diagnosticNote = new QLabel(QCoreApplication::translate("Preferences", "Conserve localement les 100 derniers événements techniques, sans image, nom de fichier ni texte saisi. Aucun envoi automatique. Consultez les rapports dans Aide › Rapports de plantage."));
    diagnosticNote->setWordWrap(true);
    diagnosticBox->addWidget(diagnosticNote);
    stack->addWidget(page({group(QCoreApplication::translate("Preferences", "Utilisation de la mémoire"), memoryBox),
                           group(QCoreApplication::translate("Preferences", "Historique et cache"), cache),
                           group(QCoreApplication::translate("Preferences", "Paramètres du processeur graphique"), gpuBox),
                           group(QCoreApplication::translate("Preferences", "Diagnostic"), diagnosticBox)}));

    // Disques de travail (PhotoCraft scratch_disks_row) : une liste dans l'ordre de priorité, au moins un disque coché
    ScratchTable* disks = nullptr;
    auto* diskBox = scratchDiskList(dlg, prefs.scratchFolders, disks);
    auto* scratchLimit = new WholeField(0, 1 << 30, prefs.scratchLimitMb);
    scratchLimit->setObjectName(QStringLiteral("scratchLimit"));
    auto* limitForm = new QFormLayout;
    limitForm->addRow(QCoreApplication::translate("Preferences", "Taille maximale du fichier d'échange (Mo, 0 = sans limite) :"), scratchLimit);
    diskBox->addWidget(new QLabel(QCoreApplication::translate("Preferences", "Dossier temporaire du système : %1").arg(QDir::toNativeSeparators(ScratchDisk::systemFolder()))));
    diskBox->addLayout(limitForm);
    auto* diskNote = new QLabel(QCoreApplication::translate("Preferences", "Le premier disque coché sert ; le suivant le remplace quand il est plein, inaccessible ou à sa taille maximale. Ils ne reçoivent pour l'instant que d'anciens états d'historique : les calques des documents ouverts restent en mémoire. 5 % du disque, et au moins 1 Go, restent toujours libres."));
    diskNote->setWordWrap(true);
    diskNote->setEnabled(false);
    diskBox->addWidget(diskNote);
    if (launchkeys::supported()) {
        auto* keysNote = new QLabel(QCoreApplication::translate("Preferences", "Vous pouvez aussi changer vos disques de travail en maintenant Ctrl+Alt au lancement d'Imagine."));
        keysNote->setObjectName(QStringLiteral("scratchLaunchNote"));
        keysNote->setWordWrap(true);
        diskBox->addWidget(keysNote);
    }
    stack->addWidget(page({group(QCoreApplication::translate("Preferences", "Disques de travail"), diskBox)}));

    // Curseurs : les trois groupes de PhotoCraft côte à côte, mêmes réglages dans le même ordre. Chaque groupe de
    // curseurs montre le sien au bout d'un trait d'exemple
    auto* paintingBox = new QVBoxLayout;
    auto* paintingPreview = new QLabel;
    paintingPreview->setObjectName(QStringLiteral("paintingCursorPreview"));
    paintingBox->addWidget(paintingPreview);
    auto* paintingChoice = new QButtonGroup(&dlg);
    const std::pair<QString, QString> paintingChoices[4] = {
        {QCoreApplication::translate("Preferences", "Standard"), QCoreApplication::translate("Preferences", "Les outils de peinture montrent l'icône de l'outil comme pointeur.")},
        {QCoreApplication::translate("Preferences", "Précis"), QCoreApplication::translate("Preferences", "Les outils de peinture montrent une croix comme pointeur.")},
        {QCoreApplication::translate("Preferences", "Pointe normale"), QCoreApplication::translate("Preferences", "Le contour de la forme marque l'endroit où elle peint à la moitié de sa force.")},
        {QCoreApplication::translate("Preferences", "Pointe pleine taille"), QCoreApplication::translate("Preferences", "Le contour de la forme marque toute la zone qu'elle couvre.")},
    };
    for (int i = 0; i < 4; ++i) {
        auto* radio = new QRadioButton(paintingChoices[i].first);
        radio->setObjectName(QStringLiteral("paintingCursor%1").arg(i));
        radio->setToolTip(paintingChoices[i].second);
        radio->setChecked(i == prefs.paintingCursor);
        paintingChoice->addButton(radio, i);
        paintingBox->addWidget(radio);
    }
    // Le libellé au-dessus de la liste, pour ne pas élargir le groupe
    paintingBox->addWidget(new QLabel(QCoreApplication::translate("Preferences", "Contour de la pointe")));
    auto* tipOutline = new QComboBox;
    tipOutline->setObjectName(QStringLiteral("brushTipOutline"));
    tipOutline->addItems({QCoreApplication::translate("Preferences", "Fin"), QCoreApplication::translate("Preferences", "Normal"), QCoreApplication::translate("Preferences", "Gras"), QCoreApplication::translate("Preferences", "Très gras")});
    tipOutline->setCurrentIndex(prefs.brushTipOutline);
    tipOutline->setToolTip(QCoreApplication::translate("Preferences", "Épaisseur du contour de la forme sur la zone de travail."));
    paintingBox->addWidget(tipOutline);
    auto* tipCross = check(QCoreApplication::translate("Preferences", "Afficher la croix dans la pointe"), prefs.showCrosshairInBrushTip);
    tipCross->setObjectName(QStringLiteral("showCrosshairInBrushTip"));
    tipCross->setToolTip(QCoreApplication::translate("Preferences", "Trace une croix au centre du contour de la forme."));
    paintingBox->addWidget(tipCross);
    auto* onlyCross = check(QCoreApplication::translate("Preferences", "Afficher seulement la croix pendant la peinture"), prefs.showOnlyCrosshairWhilePainting);
    onlyCross->setObjectName(QStringLiteral("showOnlyCrosshairWhilePainting"));
    onlyCross->setToolTip(QCoreApplication::translate("Preferences", "Ne montre qu'une croix pendant le trait : les grandes formes restent réactives."));
    paintingBox->addWidget(onlyCross);
    auto* noCursor = check(QCoreApplication::translate("Preferences", "Pas de curseur pendant la peinture"), prefs.noCursorWhilePainting);
    noCursor->setObjectName(QStringLiteral("noCursorWhilePainting"));
    noCursor->setToolTip(QCoreApplication::translate("Preferences", "Cache le curseur pendant le trait : les grandes formes restent réactives."));
    paintingBox->addWidget(noCursor);
    auto* result = check(QCoreApplication::translate("Preferences", "Montrer sous la pointe le résultat du prochain clic"), prefs.brushResultPreview);
    result->setObjectName(QStringLiteral("brushResultPreview"));
    result->setToolTip(QCoreApplication::translate("Preferences", "Avant de cliquer, l'image montre ce que l'outil de peinture ou de retouche y ferait. Une grande forme attend que le pointeur s'arrête."));
    paintingBox->addWidget(result);
    // La corde et sa couleur valent pour tous les curseurs de peinture
    auto* leash = check(QCoreApplication::translate("Preferences", "Afficher la corde du pinceau pendant le lissage"), prefs.showBrushLeash);
    leash->setObjectName(QStringLiteral("showBrushLeash"));
    leash->setToolTip(QCoreApplication::translate("Preferences", "Quand le lissage laisse le trait en retard sur le pointeur, une ligne relie le trait au pointeur."));
    paintingBox->addWidget(leash);
    auto* leashColor = new ColorSwatch(prefs.brushLeashColor, {}); // toujours active : elle sert aussi au cercle de la Corde tendue
    leashColor->setObjectName(QStringLiteral("brushLeashColor"));
    leashColor->setToolTip(QCoreApplication::translate("Preferences", "Couleur de la ligne qui relie un trait lissé au pointeur."));
    auto* leashRow = new QHBoxLayout;
    leashRow->addWidget(new QLabel(QCoreApplication::translate("Preferences", "Couleur de la corde :")));
    leashRow->addWidget(leashColor);
    leashRow->addStretch();
    paintingBox->addLayout(leashRow);
    paintingBox->addStretch();

    auto* otherBox = new QVBoxLayout;
    auto* otherPreview = new QLabel;
    otherPreview->setObjectName(QStringLiteral("otherCursorPreview"));
    otherBox->addWidget(otherPreview);
    auto* otherChoice = new QButtonGroup(&dlg);
    const std::pair<QString, QString> otherChoices[2] = {
        {QCoreApplication::translate("Preferences", "Standard"), QCoreApplication::translate("Preferences", "Les autres outils montrent l'icône de l'outil comme pointeur.")},
        {QCoreApplication::translate("Preferences", "Précis"), QCoreApplication::translate("Preferences", "Les autres outils montrent une croix comme pointeur.")},
    };
    for (int i = 0; i < 2; ++i) {
        auto* radio = new QRadioButton(otherChoices[i].first);
        radio->setObjectName(QStringLiteral("otherCursor%1").arg(i));
        radio->setToolTip(otherChoices[i].second);
        radio->setChecked(i == prefs.otherCursors);
        otherChoice->addButton(radio, i);
        otherBox->addWidget(radio);
    }
    otherBox->addStretch();

    auto* previewBox = new QVBoxLayout;
    auto* previewColor = new ColorSwatch(prefs.brushPreviewColor, {});
    previewColor->setObjectName(QStringLiteral("brushPreviewColor"));
    previewColor->setToolTip(QCoreApplication::translate("Preferences", "Couleur de l'aperçu montré pendant le réglage d'une forme."));
    auto* previewRow = new QHBoxLayout;
    previewRow->addWidget(new QLabel(QCoreApplication::translate("Preferences", "Couleur :")));
    previewRow->addWidget(previewColor);
    previewRow->addStretch();
    previewBox->addLayout(previewRow);
    previewBox->addStretch();

    // Cases grisées ou forcées : affichage seulement, les valeurs gardées ne changent que par un clic sur une case
    // active (PhotoCraft, cursors_rows). Sous Précis, la croix dans la pointe est montrée cochée ; « Seulement la croix »
    // et « Pas de curseur » se grisent l'une l'autre, la première l'emporte si un fichier modifié garde les deux
    struct CursorChecks {
        bool cross, only, hide;
    } cursorChecks{prefs.showCrosshairInBrushTip, prefs.showOnlyCrosshairWhilePainting, prefs.noCursorWhilePainting};
    const auto showCursors = [=, &cursorChecks] {
        const int painting = paintingChoice->checkedId();
        const bool tip = painting >= 2;
        const bool hide = !cursorChecks.only && cursorChecks.hide;
        const QSignalBlocker b1(tipCross), b2(onlyCross), b3(noCursor);
        tipCross->setChecked(cursorChecks.cross || painting == 1);
        tipCross->setEnabled(tip);
        onlyCross->setChecked(cursorChecks.only);
        onlyCross->setEnabled(tip && !hide);
        noCursor->setChecked(hide);
        noCursor->setEnabled(!cursorChecks.only);
        const qreal ratio = paintingPreview->devicePixelRatioF();
        paintingPreview->setPixmap(paintcursors::preview(true, painting, cursorChecks.cross, tipOutline->currentIndex(), ratio));
        otherPreview->setPixmap(paintcursors::preview(false, otherChoice->checkedId(), false, 0, ratio));
    };
    QObject::connect(paintingChoice, &QButtonGroup::idClicked, &dlg, [showCursors] { showCursors(); });
    QObject::connect(otherChoice, &QButtonGroup::idClicked, &dlg, [showCursors] { showCursors(); });
    QObject::connect(tipOutline, &QComboBox::currentIndexChanged, &dlg, [showCursors] { showCursors(); });
    QObject::connect(tipCross, &QCheckBox::toggled, &dlg, [showCursors, &cursorChecks](bool on) {
        cursorChecks.cross = on;
        showCursors();
    });
    QObject::connect(onlyCross, &QCheckBox::toggled, &dlg, [showCursors, &cursorChecks](bool on) {
        cursorChecks.only = on;
        if (!on) cursorChecks.hide = false; // sinon décocher ferait revenir un « Pas de curseur » resté dans un fichier modifié
        showCursors();
    });
    QObject::connect(noCursor, &QCheckBox::toggled, &dlg, [showCursors, &cursorChecks](bool on) {
        cursorChecks.hide = on;
        showCursors();
    });
    showCursors();
    auto* cursorGroups = new QWidget;
    auto* cursorRow = new QHBoxLayout(cursorGroups);
    cursorRow->setContentsMargins(0, 0, 0, 0);
    cursorRow->addWidget(group(QCoreApplication::translate("Preferences", "Curseurs de peinture"), paintingBox));
    cursorRow->addWidget(group(QCoreApplication::translate("Preferences", "Autres curseurs"), otherBox));
    cursorRow->addWidget(group(QCoreApplication::translate("Preferences", "Aperçu de la forme"), previewBox));
    cursorRow->addStretch();
    stack->addWidget(page({cursorGroups}));

    // Transparence et couleurs non imprimables
    auto* grid = new QFormLayout;
    auto* checkerSize = new QComboBox;
    checkerSize->setObjectName(QStringLiteral("checkerSize"));
    checkerSize->addItems({QCoreApplication::translate("Preferences", "Aucune"), QCoreApplication::translate("Preferences", "Petite"), QCoreApplication::translate("Preferences", "Moyenne"), QCoreApplication::translate("Preferences", "Grande")});
    checkerSize->setCurrentIndex(prefs.checkerSize);
    grid->addRow(QCoreApplication::translate("Preferences", "Taille de la grille :"), checkerSize);
    auto* checkerColors = new QComboBox;
    checkerColors->setObjectName(QStringLiteral("checkerColors"));
    // « Personnalisé… », les gris, puis les couleurs, chacun avec son petit damier (PhotoCraft #25986) ; la donnée est le réglage
    const auto addChecker = [checkerColors, &prefs](const QString& name, int colors) {
        Preferences p = prefs;
        p.checkerColors = colors;
        const Checkerboard c = Checkerboard::from(p);
        QPixmap icon(16, 16);
        QPainter painter(&icon);
        for (int i = 0; i < 16; ++i) painter.fillRect(i % 4 * 4, i / 4 * 4, 4, 4, (i % 4 + i / 4) % 2 ? c.dark : c.light);
        painter.end();
        checkerColors->addItem(icon, name, colors);
    };
    addChecker(QCoreApplication::translate("Preferences", "Personnalisé…"), Preferences::kCustomCheckerColors);
    checkerColors->insertSeparator(checkerColors->count());
    addChecker(QCoreApplication::translate("Preferences", "Clair"), 0);
    addChecker(QCoreApplication::translate("Preferences", "Moyen"), 1);
    addChecker(QCoreApplication::translate("Preferences", "Foncé"), 2);
    checkerColors->insertSeparator(checkerColors->count());
    addChecker(QCoreApplication::translate("Preferences", "Rouge"), 3);
    addChecker(QCoreApplication::translate("Preferences", "Orange"), 4);
    addChecker(QCoreApplication::translate("Preferences", "Vert"), 5);
    addChecker(QCoreApplication::translate("Preferences", "Bleu"), 6);
    addChecker(QCoreApplication::translate("Preferences", "Violet"), 7);
    const auto chooseChecker = [checkerColors](int colors) { checkerColors->setCurrentIndex(checkerColors->findData(colors)); };
    chooseChecker(prefs.checkerColors);
    checkerColors->setToolTip(QCoreApplication::translate("Preferences", "Couleurs du fond de transparence"));
    grid->addRow(QCoreApplication::translate("Preferences", "Couleurs de la grille :"), checkerColors);
    // Les deux couleurs, qu'un clic change (et passe à « Personnalisé… »), et l'aperçu du damier, sur la même ligne
    // (PhotoCraft #25985). Avec « Aucune », pas de couleurs à choisir : l'aperçu est blanc
    auto* swatches = new QHBoxLayout;
    auto* preview = new QLabel;
    preview->setObjectName(QStringLiteral("checkerPreview"));
    QToolButton* swatch[2];
    int lastColors = prefs.checkerColors; // le choix en vigueur, à reprendre si le sélecteur est annulé
    const auto showChecker = [&prefs, &checker, preview, &swatch, checkerSize, checkerColors] {
        Preferences p = prefs;
        p.checkerSize = checkerSize->currentIndex();
        p.checkerColors = checkerColors->currentData().toInt();
        const Checkerboard c = Checkerboard::from(p);
        checkerColors->setEnabled(c.cell > 0);
        for (int i = 0; i < 2; ++i) {
            swatch[i]->setEnabled(c.cell > 0);
            swatch[i]->setStyleSheet(QStringLiteral("background:%1;border:1px solid #777;").arg(c.cell > 0 ? (i ? c.dark : c.light).name() : QStringLiteral("transparent")));
        }
        QPixmap pm(94, 94);
        QPainter painter(&pm);
        c.paint(painter, pm.rect(), std::max(1, c.cell));
        painter.end();
        preview->setPixmap(pm);
        if (checker) checker(p);
    };
    for (int i = 0; i < 2; ++i) {
        swatch[i] = new QToolButton;
        swatch[i]->setObjectName(QStringLiteral("checkerSwatch%1").arg(i));
        swatch[i]->setFixedSize(42, 42);
        swatch[i]->setToolTip(i ? QCoreApplication::translate("Preferences", "Deuxième couleur du fond de transparence") : QCoreApplication::translate("Preferences", "Première couleur du fond de transparence"));
        swatches->addWidget(swatch[i]);
        QObject::connect(swatch[i], &QToolButton::clicked, &dlg, [i, button = swatch[i], &prefs, &dlg, &lastColors, checkerColors, chooseChecker, showChecker] {
            Preferences p = prefs;
            p.checkerColors = checkerColors->currentData().toInt();
            const Checkerboard c = Checkerboard::from(p);
            // La pastille seule, sans toucher aux choix (PhotoCraft #9886)
            const auto show = [button, sheet = button->styleSheet(), start = i ? c.dark : c.light](const QColor& shown) {
                button->setStyleSheet(shown == start ? sheet : QStringLiteral("background:%1;border:1px solid #777;").arg(shown.name()));
            };
            const QColor picked = ColorPickerDialog::getColor(i ? c.dark : c.light, &dlg, QCoreApplication::translate("Preferences", "Couleur"), show);
            if (!picked.isValid()) return;
            prefs.checkerLight = i ? c.light : picked;
            prefs.checkerDark = i ? picked : c.dark;
            chooseChecker(lastColors = Preferences::kCustomCheckerColors);
            showChecker();
        });
    }
    swatches->addStretch();
    swatches->addWidget(preview);
    grid->addRow(QString(), swatches);
    QObject::connect(checkerSize, &QComboBox::currentIndexChanged, &dlg, [showChecker] { showChecker(); });
    QObject::connect(checkerColors, &QComboBox::currentIndexChanged, &dlg, [&lastColors, checkerColors, showChecker] {
        if (const int colors = checkerColors->currentData().toInt(); colors != Preferences::kCustomCheckerColors) lastColors = colors;
        showChecker();
    });
    // « Personnalisé… » demande la couleur claire puis la foncée, à partir des deux couleurs montrées ; annuler la première
    // garde le choix d'avant, annuler la seconde garde la première (PhotoCraft #26402)
    QObject::connect(checkerColors, &QComboBox::activated, &dlg, [&prefs, &dlg, &lastColors, checkerColors, chooseChecker, showChecker] {
        if (checkerColors->currentData().toInt() != Preferences::kCustomCheckerColors) return;
        Preferences p = prefs;
        p.checkerColors = lastColors;
        const Checkerboard from = Checkerboard::from(p);
        const std::pair<QColor, QColor> before{prefs.checkerLight, prefs.checkerDark};
        prefs.checkerLight = from.light;
        prefs.checkerDark = from.dark;
        showChecker();
        const QString title = QCoreApplication::translate("Preferences", "Couleur");
        const QColor light = ColorPickerDialog::getColor(from.light, &dlg, title);
        if (!light.isValid()) {
            std::tie(prefs.checkerLight, prefs.checkerDark) = before;
            chooseChecker(lastColors);
            showChecker();
            return;
        }
        lastColors = Preferences::kCustomCheckerColors;
        prefs.checkerLight = light;
        showChecker();
        if (const QColor dark = ColorPickerDialog::getColor(from.dark, &dlg, title); dark.isValid()) prefs.checkerDark = dark;
        showChecker();
    });
    showChecker();
    auto* gamut = new QFormLayout;
    auto* gamutColor = new ColorSwatch(prefs.gamutColor, {});
    auto* gamutOpacity = spin(1, 100, prefs.gamutOpacity);
    addSliderArrow(gamutOpacity); // PhotoCraft #25997
    gamutOpacity->setObjectName(QStringLiteral("gamutOpacity"));
    gamutOpacity->setSuffix(QStringLiteral(" %"));
    gamutColor->setToolTip(QCoreApplication::translate("Preferences", "Couleur des zones de l'image non imprimables"));
    gamutOpacity->setToolTip(QCoreApplication::translate("Preferences", "Opacité de la couleur des zones non imprimables"));
    gamut->addRow(QCoreApplication::translate("Preferences", "Couleur :"), gamutColor);
    gamut->addRow(QCoreApplication::translate("Preferences", "Opacité :"), gamutOpacity);
    stack->addWidget(page({group(QCoreApplication::translate("Preferences", "Paramètres de transparence"), grid),
                           group(QCoreApplication::translate("Preferences", "Couleurs non imprimables"), gamut)}));

    // Unités et règles
    auto* units = new QFormLayout;
    auto* rulerUnit = new QComboBox;
    rulerUnit->setObjectName(QStringLiteral("rulerUnit"));
    rulerUnit->addItems(Preferences::unitNames());
    rulerUnit->setCurrentIndex(prefs.rulerUnit);
    QObject::connect(rulerUnit, &QComboBox::currentIndexChanged, &dlg, [&prefs](int i) { prefs.rulerUnit = i; });
    units->addRow(QCoreApplication::translate("Preferences", "Règles :"), rulerUnit);
    auto* typeUnit = new QComboBox;
    typeUnit->setObjectName(QStringLiteral("typeUnit"));
    const auto names = Preferences::unitNames();
    for (const auto& [name, value] : {std::pair{names[0], 1}, {names[4], 0}, {names[3], 2}}) typeUnit->addItem(name, value); // ordre de PhotoCraft (#26004)
    typeUnit->setCurrentIndex(typeUnit->findData(prefs.typeUnit));
    typeUnit->setToolTip(QCoreApplication::translate("Preferences", "Unités utilisées pour le texte"));
    units->addRow(QCoreApplication::translate("Preferences", "Texte :"), typeUnit);
    auto* columns = new QFormLayout;
    const auto tall = [&prefs] { return prefs.traditionalPoints ? Preferences::kTraditionalPoints : 72.0; };
    // Un nombre et son unité : l'unité ne change que l'affichage, la valeur reste en points (PhotoCraft #26005)
    const auto columnField = [&](const QString& name, const QString& label, const QString& tip, double& value, int& unit) {
        const bool isWidth = &value == &prefs.columnWidth;
        auto* field = new TrimmedSpin;
        field->setObjectName(name);
        field->setToolTip(tip);
        auto* list = new QComboBox;
        list->setObjectName(name + QStringLiteral("Unit"));
        list->setToolTip(tip);
        list->addItems(names.mid(1, 5));
        list->setCurrentIndex(unit - 1);
        const auto show = [=, &value, &unit] {
            const QSignalBlocker block(field);
            const ColumnUnit in{unit, tall()};
            const auto [low, high] = in.range(isWidth);
            field->setDecimals(in.decimals());
            field->setRange(low, high);
            field->setValue(in.shown(value));
        };
        show();
        const auto store = [=, &value, &unit](double v) {
            value = std::clamp(ColumnUnit{unit, tall()}.toPoints(v), isWidth ? kColumnWidthMin : 0.0, kColumnMax);
        };
        auto* row = new QHBoxLayout;
        row->addWidget(field, 1);
        row->addWidget(list);
        columns->addRow(label, row);
        QObject::connect(field, &QDoubleSpinBox::valueChanged, &dlg, store);
        QObject::connect(list, &QComboBox::currentIndexChanged, &dlg, [=, &unit](int i) {
            const double points = ColumnUnit{unit, tall()}.toPoints(field->value()); // le nombre montré, pas celui d'avant l'arrondi
            unit = i + 1;
            const ColumnUnit next{unit, tall()};
            const auto [low, high] = next.range(isWidth);
            store(std::clamp(next.shown(points), low, high));
            show();
        });
        return show;
    };
    const auto showWidth = columnField(QStringLiteral("columnWidth"), QCoreApplication::translate("Preferences", "Largeur :"),
                                       QCoreApplication::translate("Preferences", "Taille de colonne utilisée pour le recadrage et la taille de l'image"),
                                       prefs.columnWidth, prefs.columnWidthUnit);
    const auto showGutter = columnField(QStringLiteral("columnGutter"), QCoreApplication::translate("Preferences", "Gouttière :"),
                                        QCoreApplication::translate("Preferences", "Largeur de gouttière utilisée pour le recadrage et la taille de l'image"),
                                        prefs.columnGutter, prefs.columnGutterUnit);
    auto* resolutions = new QFormLayout;
    const auto resolutionField = [&](const QString& name, const QString& label, const QString& tip, double& value, bool& perCm) {
        auto* field = new TrimmedSpin;
        field->setObjectName(name);
        field->setToolTip(tip);
        field->setDecimals(3);
        field->setRange(1, 10000);
        field->setValue(value);
        // Changer l'unité garde le nombre (PhotoCraft #26007)
        auto* unit = new QComboBox;
        unit->setObjectName(name + QStringLiteral("Unit"));
        unit->addItem(QCoreApplication::translate("Preferences", "pixels/pouce"));
        unit->addItem(QCoreApplication::translate("Preferences", "pixels/centimètre"));
        unit->setCurrentIndex(perCm);
        QObject::connect(unit, &QComboBox::currentIndexChanged, &dlg, [&perCm](int i) { perCm = i == 1; });
        auto* row = new QHBoxLayout;
        row->addWidget(field, 1);
        row->addWidget(unit);
        resolutions->addRow(label, row);
        QObject::connect(field, &QDoubleSpinBox::valueChanged, &dlg, [&value](double v) { value = v; });
    };
    resolutionField(QStringLiteral("printResolution"), QCoreApplication::translate("Preferences", "Résolution d'impression :"),
                    QCoreApplication::translate("Preferences", "Définit la résolution des préréglages de nouveau document destinés à l'impression"), prefs.printResolution, prefs.printResolutionPerCm);
    resolutionField(QStringLiteral("screenResolution"), QCoreApplication::translate("Preferences", "Résolution de l'écran :"),
                    QCoreApplication::translate("Preferences", "Définit la résolution des préréglages de nouveau document destinés à l'écran"), prefs.screenResolution, prefs.screenResolutionPerCm);
    auto* pointSizes = new QVBoxLayout;
    auto* postScript = new QRadioButton(QCoreApplication::translate("Preferences", "PostScript (72 points/pouce)"));
    auto* traditional = new QRadioButton(QCoreApplication::translate("Preferences", "Traditionnel (72,27 points/pouce)"));
    postScript->setObjectName(QStringLiteral("pointSizePostScript"));
    traditional->setObjectName(QStringLiteral("pointSizeTraditional"));
    (prefs.traditionalPoints ? traditional : postScript)->setChecked(true);
    for (QRadioButton* b : {postScript, traditional}) {
        b->setToolTip(QCoreApplication::translate("Preferences", "Définition de la taille du pica"));
        pointSizes->addWidget(b);
    }
    QObject::connect(traditional, &QRadioButton::toggled, &dlg, [&prefs, showWidth, showGutter](bool on) {
        prefs.traditionalPoints = on;
        // Les mêmes points font une autre longueur, qui peut dépasser la borne de l'unité de la largeur
        const ColumnUnit in{prefs.columnWidthUnit, on ? Preferences::kTraditionalPoints : 72.0};
        prefs.columnWidth = std::min(prefs.columnWidth, in.toPoints(in.widthRange().second));
        showWidth();
        showGutter();
    });
    // Deux colonnes, comme Photoshop (PhotoCraft #26003)
    auto* unitsPage = new QWidget;
    auto* sides = new QHBoxLayout(unitsPage);
    sides->setContentsMargins(0, 0, 0, 0);
    sides->addWidget(page({group(QCoreApplication::translate("Preferences", "Unités"), units),
                           group(QCoreApplication::translate("Preferences", "Taille des colonnes"), columns)}), 1);
    sides->addWidget(page({group(QCoreApplication::translate("Preferences", "Résolutions prédéfinies des nouveaux documents"), resolutions),
                           group(QCoreApplication::translate("Preferences", "Taille Point/Pica"), pointSizes)}), 1);
    stack->addWidget(unitsPage);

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
        c->addItem(QCoreApplication::translate("Preferences", "Personnalisée…"));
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
            const QColor picked = ColorPickerDialog::getColor(target, &dlg, QCoreApplication::translate("Preferences", "Couleur"));
            if (picked.isValid()) target = picked;
            c->setItemData(i, target);
        });
        return c;
    };
    auto* guides = new QFormLayout;
    guides->addRow(QCoreApplication::translate("Preferences", "Couleur :"), colorCombo(prefs.guideColor, "guideColor"));
    auto* guideStyle = new QComboBox;
    guideStyle->addItems({QCoreApplication::translate("Preferences", "Lignes"), QCoreApplication::translate("Preferences", "Tirets")});
    guideStyle->setCurrentIndex(prefs.guideStyle);
    QObject::connect(guideStyle, &QComboBox::currentIndexChanged, &dlg, [&prefs](int i) { prefs.guideStyle = i; });
    guides->addRow(QCoreApplication::translate("Preferences", "Style :"), guideStyle);
    auto* artboard = new QFormLayout;
    artboard->addRow(QCoreApplication::translate("Preferences", "Couleur :"), colorCombo(prefs.artboardGuideColor, "artboardGuideColor"));
    auto* artboardStyle = new QComboBox;
    artboardStyle->setObjectName(QStringLiteral("artboardGuideStyle"));
    artboardStyle->addItems({QCoreApplication::translate("Preferences", "Lignes"), QCoreApplication::translate("Preferences", "Tirets")});
    artboardStyle->setCurrentIndex(prefs.artboardGuideStyle);
    QObject::connect(artboardStyle, &QComboBox::currentIndexChanged, &dlg, [&prefs](int i) { prefs.artboardGuideStyle = i; });
    artboard->addRow(QCoreApplication::translate("Preferences", "Style :"), artboardStyle);
    auto* inactive = new QCheckBox(QCoreApplication::translate("Preferences", "Afficher les repères des plans de travail inactifs"));
    inactive->setObjectName(QStringLiteral("inactiveArtboardGuides"));
    inactive->setChecked(prefs.inactiveArtboardGuides);
    QObject::connect(inactive, &QCheckBox::toggled, &dlg, [&prefs](bool on) { prefs.inactiveArtboardGuides = on; });
    artboard->addRow(inactive);
    auto* smart = new QFormLayout;
    smart->addRow(QCoreApplication::translate("Preferences", "Couleur :"), colorCombo(prefs.smartGuideColor, "smartGuideColor"));
    auto* grid2 = new QFormLayout;
    grid2->addRow(QCoreApplication::translate("Preferences", "Couleur :"), colorCombo(prefs.gridColor, "gridColor"));
    auto* gridStyle = new QComboBox;
    gridStyle->setObjectName(QStringLiteral("gridStyle"));
    gridStyle->addItems({QCoreApplication::translate("Preferences", "Lignes"), QCoreApplication::translate("Preferences", "Tirets"), QCoreApplication::translate("Preferences", "Points")});
    gridStyle->setCurrentIndex(prefs.gridStyle);
    QObject::connect(gridStyle, &QComboBox::currentIndexChanged, &dlg, [&prefs](int i) { prefs.gridStyle = i; });
    grid2->addRow(QCoreApplication::translate("Preferences", "Style :"), gridStyle);
    auto* everyRow = new QHBoxLayout;
    auto* every = new QDoubleSpinBox;
    every->setObjectName(QStringLiteral("gridEvery"));
    every->setRange(0.001, 100000);
    every->setDecimals(3);
    every->setValue(prefs.gridEvery);
    QObject::connect(every, &QDoubleSpinBox::valueChanged, &dlg, [&prefs](double v) { prefs.gridEvery = v; });
    auto* unit = new QComboBox;
    unit->setObjectName(QStringLiteral("gridUnit"));
    unit->addItems(Preferences::unitNames());
    unit->setCurrentIndex(prefs.gridUnit);
    QObject::connect(unit, &QComboBox::currentIndexChanged, &dlg, [&prefs](int i) { prefs.gridUnit = i; });
    everyRow->addWidget(every);
    everyRow->addWidget(unit);
    grid2->addRow(QCoreApplication::translate("Preferences", "Pas :"), everyRow);
    QSpinBox* subdivisions = spin(1, 100, prefs.subdivisions);
    subdivisions->setObjectName(QStringLiteral("gridSubdivisions"));
    QObject::connect(subdivisions, &QSpinBox::valueChanged, &dlg, [&prefs](int v) { prefs.subdivisions = v; });
    grid2->addRow(QCoreApplication::translate("Preferences", "Subdivisions :"), subdivisions);
    auto* slices = new QFormLayout;
    slices->addRow(QCoreApplication::translate("Preferences", "Couleur des lignes :"), colorCombo(prefs.sliceColor, "sliceColor"));
    QCheckBox* numbers = check(QCoreApplication::translate("Preferences", "Afficher les numéros des tranches"), prefs.showSliceNumbers);
    QObject::connect(numbers, &QCheckBox::toggled, &dlg, [&prefs](bool on) { prefs.showSliceNumbers = on; });
    slices->addRow(numbers);
    // Limites du calque au survol (PhotoCraft #18994) : les couleurs de sa liste ; Couleur du panneau sans « Personnalisée… »
    static const Named hoverNamed[] = {{QT_TRANSLATE_NOOP("Preferences", "Bleu clair"), QColor(0x4a, 0x84, 0xff)},
                                       {QT_TRANSLATE_NOOP("Preferences", "Rouge clair"), QColor(0xff, 0x4a, 0x4a)},
                                       {QT_TRANSLATE_NOOP("Preferences", "Vert"), QColor(0x4a, 0xff, 0x4a)},
                                       {QT_TRANSLATE_NOOP("Preferences", "Bleu moyen"), QColor(0x4a, 0x4a, 0xff)},
                                       {QT_TRANSLATE_NOOP("Preferences", "Jaune"), QColor(0xff, 0xff, 0x4a)},
                                       {QT_TRANSLATE_NOOP("Preferences", "Magenta"), QColor(0xff, 0x4a, 0xff)},
                                       {QT_TRANSLATE_NOOP("Preferences", "Cyan"), QColor(0x4a, 0xff, 0xff)},
                                       {QT_TRANSLATE_NOOP("Preferences", "Gris clair"), QColor(0xe6, 0xe6, 0xe6)},
                                       {QT_TRANSLATE_NOOP("Preferences", "Noir"), QColor(0, 0, 0)}};
    const auto hoverCombo = [&](QColor& target, const char* objName, bool custom) {
        auto* c = new QComboBox;
        c->setObjectName(QLatin1String(objName));
        if (custom) {
            c->addItem(QCoreApplication::translate("Preferences", "Personnalisée…"), target);
            c->insertSeparator(1);
        }
        for (const Named& n : hoverNamed) c->addItem(QCoreApplication::translate("Preferences", n.name), n.color);
        // Couleur nommée choisie ; sinon « Personnalisée… » (en tête de la liste de la couleur de ligne)
        const auto named = std::find_if(std::begin(hoverNamed), std::end(hoverNamed), [&target](const Named& n) { return n.color == target; });
        if (named != std::end(hoverNamed)) c->setCurrentIndex((custom ? 2 : 0) + int(named - std::begin(hoverNamed)));
        else c->setCurrentIndex(0);
        QObject::connect(c, &QComboBox::activated, &dlg, [c, &target, &dlg, custom](int i) {
            if (!custom || i > 0) {
                target = c->itemData(i).value<QColor>();
                return;
            }
            const QColor picked = ColorPickerDialog::getColor(target, &dlg, QCoreApplication::translate("Preferences", "Couleur"));
            if (picked.isValid()) target = picked;
            c->setItemData(0, target);
        });
        return c;
    };
    auto* hover = new QFormLayout;
    hover->addRow(QCoreApplication::translate("Preferences", "Couleur de ligne :"), hoverCombo(prefs.hoverLineColor, "hoverLineColor", true));
    auto* hoverWidth = new QComboBox;
    hoverWidth->setObjectName(QStringLiteral("hoverLineWidth"));
    for (const double v : {0.5, 0.75, 1.0, 2.0, 3.0}) hoverWidth->addItem(QLocale().toString(v) + QStringLiteral(" px"), v);
    hoverWidth->setCurrentIndex(std::max(0, hoverWidth->findData(prefs.hoverLineWidth)));
    QObject::connect(hoverWidth, &QComboBox::activated, &dlg, [&prefs, hoverWidth](int i) { prefs.hoverLineWidth = hoverWidth->itemData(i).toDouble(); });
    hover->addRow(QCoreApplication::translate("Preferences", "Largeur :"), hoverWidth);
    hover->addRow(QCoreApplication::translate("Preferences", "Couleur du panneau :"), hoverCombo(prefs.hoverPanelColor, "hoverPanelColor", false));
    // Tracé (PhotoCraft #18995) : Options de tracé, Largeur (Autre, 1, 2 et 3 px ; une largeur saisie est tenue entre
    // 0,5 et 8 px) et l'aperçu de la ligne en 32 × 32 ; une couleur que la liste n'a pas est montrée par son code
    auto* pathColor = new QComboBox;
    pathColor->setObjectName(QStringLiteral("prefsPathColor"));
    pathColor->setToolTip(QCoreApplication::translate("Preferences", "Définir l'affichage à l'écran, non imprimable, des tracés"));
    const auto namedPaths = OptionsBar::pathColors();
    for (const auto& [name, c] : namedPaths) pathColor->addItem(name, c);
    if (pathColor->findData(prefs.pathColor) < 0) pathColor->addItem(prefs.pathColor.name(), prefs.pathColor);
    pathColor->setCurrentIndex(pathColor->findData(prefs.pathColor));
    auto* pathWidth = new QComboBox;
    pathWidth->setObjectName(QStringLiteral("prefsPathWidth"));
    pathWidth->setEditable(true);
    pathWidth->setInsertPolicy(QComboBox::NoInsert);
    pathWidth->setToolTip(QCoreApplication::translate("Preferences", "Épaisseur du trait des tracés à l'écran"));
    const auto widthText = [](double w) { return QLocale().toString(w, 'g', 3) + QStringLiteral(" px"); };
    pathWidth->addItem(QCoreApplication::translate("Preferences", "Autre"));
    pathWidth->insertSeparator(1);
    for (const double w : {1.0, 2.0, 3.0}) pathWidth->addItem(widthText(w), w);
    pathWidth->setEditText(widthText(prefs.pathWidth));
    auto* pathPreview = new QLabel;
    pathPreview->setObjectName(QStringLiteral("prefsPathPreview"));
    pathPreview->setFixedSize(32, 32);
    const auto drawPreview = [pathPreview, &prefs] {
        QPixmap pm(32 * pathPreview->devicePixelRatioF(), 32 * pathPreview->devicePixelRatioF());
        pm.setDevicePixelRatio(pathPreview->devicePixelRatioF());
        pm.fill(Qt::white);
        QPainter painter(&pm);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(theme::pathColor(prefs.pathColor), prefs.pathWidth));
        painter.drawLine(QPointF(4, 28), QPointF(28, 4));
        painter.end();
        pathPreview->setPixmap(pm);
    };
    drawPreview();
    QObject::connect(pathColor, &QComboBox::activated, &dlg, [&prefs, pathColor, drawPreview](int i) {
        prefs.pathColor = pathColor->itemData(i).value<QColor>();
        drawPreview();
    });
    // Autre ne change rien : la saisie reste à faire ; un texte sans nombre rend la dernière largeur
    const auto commitWidth = [&prefs, pathWidth, widthText, drawPreview] {
        QString t = pathWidth->currentText().trimmed();
        t.remove(QStringLiteral("px")).replace(QLatin1Char(','), QLatin1Char('.'));
        bool ok = false;
        const double v = t.trimmed().toDouble(&ok);
        if (ok && std::isfinite(v)) prefs.pathWidth = std::clamp(v, 0.5, 8.0);
        const QSignalBlocker b(pathWidth);
        pathWidth->setEditText(widthText(prefs.pathWidth));
        drawPreview();
    };
    QObject::connect(pathWidth, &QComboBox::activated, &dlg, [pathWidth, commitWidth](int i) {
        if (i == 0) {
            pathWidth->lineEdit()->selectAll();
            pathWidth->lineEdit()->setFocus();
            return;
        }
        pathWidth->setEditText(pathWidth->itemText(i));
        commitWidth();
    });
    QObject::connect(pathWidth->lineEdit(), &QLineEdit::editingFinished, &dlg, commitWidth);
    auto* pathFields = new QFormLayout;
    pathFields->addRow(QCoreApplication::translate("Preferences", "Options de tracé :"), pathColor);
    pathFields->addRow(QCoreApplication::translate("Preferences", "Largeur :"), pathWidth);
    auto* pathBox = new QHBoxLayout;
    pathBox->addLayout(pathFields, 1);
    pathBox->addWidget(pathPreview, 0, Qt::AlignTop);
    auto* pathGroup = new QFormLayout;
    pathGroup->addRow(pathBox);
    // Commandes : Couleur des commandes, séparateur après Par défaut
    auto* control = new QComboBox;
    control->setObjectName(QStringLiteral("prefsControlColor"));
    control->setToolTip(QCoreApplication::translate("Preferences", "Définir la couleur des commandes"));
    static const char* const controlNames[] = {QT_TRANSLATE_NOOP("Preferences", "Classique"),  QT_TRANSLATE_NOOP("Preferences", "Par défaut"),
                                               QT_TRANSLATE_NOOP("Preferences", "Vert"),       QT_TRANSLATE_NOOP("Preferences", "Chartreuse"),
                                               QT_TRANSLATE_NOOP("Preferences", "Jaune"),      QT_TRANSLATE_NOOP("Preferences", "Orange"),
                                               QT_TRANSLATE_NOOP("Preferences", "Rouge"),      QT_TRANSLATE_NOOP("Preferences", "Magenta"),
                                               QT_TRANSLATE_NOOP("Preferences", "Violet"),     QT_TRANSLATE_NOOP("Preferences", "Indigo"),
                                               QT_TRANSLATE_NOOP("Preferences", "Fuchsia"),    QT_TRANSLATE_NOOP("Preferences", "Vert d'eau"),
                                               QT_TRANSLATE_NOOP("Preferences", "Blanc"),      QT_TRANSLATE_NOOP("Preferences", "Noir")};
    for (int i = 0; i < 14; ++i) control->addItem(QCoreApplication::translate("Preferences", controlNames[i]), i);
    control->insertSeparator(2);
    control->setCurrentIndex(control->findData(prefs.controlColor));
    QObject::connect(control, &QComboBox::activated, &dlg, [&prefs, control](int i) { prefs.controlColor = control->itemData(i).toInt(); });
    auto* controls = new QFormLayout;
    controls->addRow(QCoreApplication::translate("Preferences", "Couleur des commandes :"), control);
    stack->addWidget(page({group(QCoreApplication::translate("Preferences", "Repères de la zone de travail"), guides), group(QCoreApplication::translate("Preferences", "Repères de plan de travail"), artboard),
                           group(QCoreApplication::translate("Preferences", "Repères commentés"), smart), group(QCoreApplication::translate("Preferences", "Grille"), grid2), group(QCoreApplication::translate("Preferences", "Tranches"), slices),
                           group(QCoreApplication::translate("Preferences", "Tracé"), pathGroup), group(QCoreApplication::translate("Preferences", "Commandes"), controls),
                           group(QCoreApplication::translate("Preferences", "Limites du calque au survol"), hover)}));

    // Modules externes : comme Photoshop, un dossier de modules externes supplémentaires (ici des modules
    // WebAssembly .wasm, ABI de PhotoCraft) ; les panneaux d'extension n'existent pas
    auto* extraOn = check(QCoreApplication::translate("Preferences", "Dossier de modules externes supplémentaires"), prefs.extraPluginsOn);
    extraOn->setObjectName(QStringLiteral("extraPluginsOn"));
    auto* choose = new QPushButton(QCoreApplication::translate("Preferences", "Choisir…"));
    choose->setObjectName(QStringLiteral("extraPluginsChoose"));
    auto* folder = new QLabel(prefs.extraPluginsFolder);
    folder->setObjectName(QStringLiteral("extraPluginsFolder"));
    folder->setTextInteractionFlags(Qt::TextSelectableByMouse);
    folder->setEnabled(prefs.extraPluginsOn);
    QString chosenFolder = prefs.extraPluginsFolder;
    QObject::connect(choose, &QPushButton::clicked, &dlg, [&dlg, &chosenFolder, folder, extraOn] {
        const QString dir = QFileDialog::getExistingDirectory(&dlg, QCoreApplication::translate("Preferences", "Dossier de modules externes supplémentaires"), chosenFolder);
        if (dir.isEmpty()) return;
        chosenFolder = dir;
        folder->setText(dir);
        extraOn->setChecked(true);
    });
    QObject::connect(extraOn, &QCheckBox::toggled, folder, &QLabel::setEnabled);
    auto* extraRow = new QHBoxLayout;
    extraRow->addWidget(extraOn);
    extraRow->addWidget(choose);
    extraRow->addStretch();
    auto* pluginsBox = new QVBoxLayout;
    pluginsBox->addLayout(extraRow);
    pluginsBox->addWidget(folder);
    auto* filtersBox = new QVBoxLayout;
    auto* galleryMenus = check(QCoreApplication::translate("Preferences", "Afficher tous les groupes et noms de la Galerie de filtres"), prefs.galleryMenus);
    galleryMenus->setObjectName(QStringLiteral("prefGalleryMenus"));
    filtersBox->addWidget(galleryMenus);
    auto* extensions = new QVBoxLayout;
    extensions->addWidget(check(QCoreApplication::translate("Preferences", "Autoriser les extensions à se connecter à Internet"), true, false));
    extensions->addWidget(check(QCoreApplication::translate("Preferences", "Charger les panneaux d'extension"), true, false));
    auto* generatorBox = new QVBoxLayout;
    QCheckBox* generator = check(QCoreApplication::translate("Preferences", "Activer le générateur"), prefs.generatorEnabled);
    generator->setObjectName(QStringLiteral("prefGenerator"));
    generator->setToolTip(QCoreApplication::translate("Preferences", "Fichier › Automatisation › Modules externes Generator › Fichiers d'image : les calques nommés comme des fichiers (« logo.png ») sont exportés"));
    generatorBox->addWidget(generator);
    // Générateur d'abord, puis le dossier de modules (PhotoCraft #25976)
    stack->addWidget(page({group(QCoreApplication::translate("Preferences", "Générateur"), generatorBox), group(QCoreApplication::translate("Preferences", "Modules externes supplémentaires"), pluginsBox),
                           group(QCoreApplication::translate("Preferences", "Filtres"), filtersBox), group(QCoreApplication::translate("Preferences", "Panneaux d'extension"), extensions)}));

    // Texte
    auto* typeBox = new QVBoxLayout;
    auto* spellingBox = new QVBoxLayout;
    QCheckBox* textSpelling = check(QCoreApplication::translate("Preferences", "Vérifier l'orthographe pendant la saisie"), prefs.textSpelling);
    textSpelling->setObjectName(QStringLiteral("prefTextSpelling"));
    textSpelling->setToolTip(QCoreApplication::translate("Preferences", "Souligne les mots mal orthographiés pendant la saisie sans modifier l'image"));
    spellingBox->addWidget(textSpelling);
    QCheckBox* textAutoSize = check(QCoreApplication::translate("Preferences", "Définir automatiquement le corps par défaut"), prefs.textAutoSize);
    textAutoSize->setObjectName(QStringLiteral("prefTextAutoSize"));
    textAutoSize->setToolTip(QCoreApplication::translate("Preferences", "Calcule le corps de départ d'un nouveau texte d'après la résolution du document et le zoom"));
    QCheckBox* textEscCommits = check(QCoreApplication::translate("Preferences", "Utiliser la touche Échap pour valider le texte"), prefs.textEscCommits);
    textEscCommits->setObjectName(QStringLiteral("prefTextEscCommits"));
    QCheckBox* textPlaceholder = check(QCoreApplication::translate("Preferences", "Remplir les nouveaux calques de texte avec un texte de substitution"), prefs.textPlaceholder);
    textPlaceholder->setObjectName(QStringLiteral("prefTextPlaceholder"));
    QCheckBox* textAutoLists = check(QCoreApplication::translate("Preferences", "Détecter automatiquement les listes à puces et numérotées pendant la saisie"),
                                     prefs.textAutoLists);
    textAutoLists->setObjectName(QStringLiteral("prefTextAutoLists"));
    QCheckBox* textAlternates = check(QCoreApplication::translate("Preferences", "Activer les variantes de glyphes des calques de texte"), prefs.textAlternates);
    textAlternates->setObjectName(QStringLiteral("prefTextAlternates"));
    for (QCheckBox* c : {textAutoSize, check(QCoreApplication::translate("Preferences", "Guillemets typographiques"), false, false),
                         check(QCoreApplication::translate("Preferences", "Protection contre les glyphes manquants"), true, false),
                         check(QCoreApplication::translate("Preferences", "Afficher les noms de police en anglais"), true, false), textEscCommits, textPlaceholder,
                         textAlternates, textAutoLists})
        typeBox->addWidget(c);
    for (const auto& [c, field] : {std::pair{textAutoSize, &Preferences::textAutoSize}, {textEscCommits, &Preferences::textEscCommits},
                                   {textPlaceholder, &Preferences::textPlaceholder}, {textAlternates, &Preferences::textAlternates},
                                   {textSpelling, &Preferences::textSpelling}, {textAutoLists, &Preferences::textAutoLists}})
        QObject::connect(c, &QCheckBox::toggled, &dlg, [&prefs, field](bool on) { prefs.*field = on; });
    auto* recentFonts = new WholeField(0, 100, prefs.recentFonts);
    recentFonts->setObjectName(QStringLiteral("prefRecentFonts"));
    recentFonts->setToolTip(QCoreApplication::translate("Preferences", "Les dernières polices choisies viennent en tête du menu des polices"));
    auto* fontsLine = new QHBoxLayout;
    fontsLine->addWidget(new QLabel(QCoreApplication::translate("Preferences", "Nombre de polices récentes à afficher")));
    fontsLine->addWidget(recentFonts);
    fontsLine->addStretch();
    typeBox->addLayout(fontsLine);
    QObject::connect(recentFonts, &QSpinBox::valueChanged, &dlg, [&prefs](int n) { prefs.recentFonts = n; });
    stack->addWidget(page({group(QCoreApplication::translate("Preferences", "Options de texte"), typeBox),
                           group(QCoreApplication::translate("Preferences", "Orthographe"), spellingBox)}));
    auto* improved = new QVBoxLayout;
    auto* gesturesAlso = check(gestures->text(), prefs.touchGestures);
    gesturesAlso->setObjectName(QStringLiteral("enhancedGestures"));
    improved->addWidget(gesturesAlso);
    QObject::connect(gestures, &QCheckBox::toggled, gesturesAlso, &QCheckBox::setChecked);
    QObject::connect(gesturesAlso, &QCheckBox::toggled, gestures, &QCheckBox::setChecked);
    auto* pinch = check(QCoreApplication::translate("Preferences", "Zoomer par pincement sur le pavé tactile"), prefs.trackpadPinch);
    pinch->setObjectName(QStringLiteral("trackpadPinch"));
    auto* rotate = check(QCoreApplication::translate("Preferences", "Faire pivoter l’affichage avec le pavé tactile"), prefs.trackpadRotate);
    rotate->setObjectName(QStringLiteral("trackpadRotate"));
    for (auto* box : {pinch, rotate}) {
        improved->addWidget(box);
        box->setEnabled(gestures->isChecked());
        QObject::connect(gestures, &QCheckBox::toggled, box, &QCheckBox::setEnabled);
    }
    stack->addWidget(page({group(QCoreApplication::translate("Preferences", "Gestes"), improved)}));
    while (stack->count() < static_cast<int>(std::size(kPages))) stack->addWidget(notYet());
    for (const Page& p : kPages) list->addItem(QCoreApplication::translate("Preferences", p.title));
    list->ensurePolished();
    list->setFixedWidth(std::max(300, list->sizeHintForColumn(0) + 2 * list->frameWidth() + 4));
    QObject::connect(list, &QListWidget::currentRowChanged, stack, &QStackedWidget::setCurrentIndex);
    list->setCurrentRow(std::clamp(start, 0, list->count() - 1));

    // Boutons de droite, comme dans Photoshop : OK, Annuler, Précédent, Suivant
    auto* buttons = new QDialogButtonBox(Qt::Vertical);
    buttons->addButton(QDialogButtonBox::Ok);
    buttons->addButton(QDialogButtonBox::Cancel)->setText(QCoreApplication::translate("Preferences", "Annuler"));
    QPushButton* previous = buttons->addButton(QCoreApplication::translate("Preferences", "Précédent"), QDialogButtonBox::ActionRole);
    QPushButton* next = buttons->addButton(QCoreApplication::translate("Preferences", "Suivant"), QDialogButtonBox::ActionRole);
    QObject::connect(previous, &QPushButton::clicked, list, [list] { list->setCurrentRow(std::max(0, list->currentRow() - 1)); });
    QObject::connect(next, &QPushButton::clicked, list, [list] { list->setCurrentRow(std::min(list->count() - 1, list->currentRow() + 1)); });
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    // Rechercher dans les préférences (PhotoCraft #18242 à #18246) : en haut à droite, 275 px, le focus à l'ouverture.
    // La saisie ne laisse dans la liste que les pages qui ont un réglage (ou un titre) qui la contient ; les suggestions
    // proposent « voir tous les résultats » puis au plus sept réglages : un choix montre la page du réglage et garde le
    // texte saisi. Précédent et Suivant (Alt+P, Alt+N) effacent la recherche et parcourent toutes les pages.
    // « Voir tous les résultats » les montre à la place de la page, chacun avec sa page et son infobulle ; le réglage choisi
    // est entouré jusqu'à la page ou la recherche suivante (PhotoCraft #25898).
    auto* search = new QLineEdit;
    search->setObjectName(QStringLiteral("prefsSearch"));
    search->setPlaceholderText(QCoreApplication::translate("Preferences", "Rechercher dans les préférences"));
    search->setClearButtonEnabled(true);
    search->setFixedWidth(275);
    const std::vector<SettingHit> settings = settingLabels(stack);
    auto* suggestions = new QStandardItemModel(search);
    auto* completer = new QCompleter(suggestions, search);
    completer->setObjectName(QStringLiteral("prefsSearchSuggestions"));
    completer->setCompletionMode(QCompleter::UnfilteredPopupCompletion);
    completer->setWrapAround(false);
    completer->setCompletionRole(Qt::UserRole + 1); // le texte saisi reste
    completer->setWidget(search);
    constexpr int kPageRole = Qt::UserRole + 2; // -1 : voir tous les résultats, -2 : aucun résultat
    const auto pageMatches = [&settings, list](int k, const QString& t) {
        if (list->item(k)->text().contains(t, Qt::CaseInsensitive)) return true;
        return std::any_of(settings.begin(), settings.end(), [&](const SettingHit& h) { return h.page == k && h.label.contains(t, Qt::CaseInsensitive); });
    };
    const auto filterPages = [list, pageMatches](const QString& text) {
        const QString t = text.trimmed();
        for (int k = 0; k < list->count(); ++k) list->item(k)->setHidden(!t.isEmpty() && !pageMatches(k, t));
    };
    auto* results = new QListWidget;
    results->setObjectName(QStringLiteral("prefsSearchResults"));
    results->setWordWrap(true);
    stack->addWidget(results);
    const auto mark = std::make_shared<QPointer<QFrame>>();
    const auto unmark = [mark] { delete mark->data(); };
    const auto showPage = [list, stack, unmark](int k) {
        if (k < 0 || k >= list->count() || list->item(k)->isHidden()) return;
        list->setCurrentRow(k);
        stack->setCurrentIndex(k); // la ligne pouvait déjà être choisie, sous les résultats
        unmark();
    };
    const auto showSetting = [showPage, mark](const SettingHit& h) {
        showPage(h.page);
        if (!h.at || !h.at->parentWidget()) return;
        for (QWidget* p = h.at->parentWidget(); p; p = p->parentWidget())
            if (auto* area = qobject_cast<QScrollArea*>(p)) area->ensureWidgetVisible(h.at);
        if (QLayout* l = h.at->parentWidget()->layout()) l->activate();
        auto* frame = new QFrame(h.at->parentWidget());
        frame->setObjectName(QStringLiteral("prefsFound"));
        frame->setAttribute(Qt::WA_TransparentForMouseEvents);
        frame->setStyleSheet(QStringLiteral("QFrame#prefsFound { border: 2px solid #3a8ee6; border-radius: 3px; background: transparent; }"));
        frame->setGeometry(h.at->geometry().adjusted(-3, -2, 3, 2));
        frame->show();
        *mark = frame;
    };
    const auto showResults = [&settings, results, stack, unmark](const QString& text) {
        unmark();
        results->clear();
        for (const SettingHit& h : settingSuggestions(settings, text, settings.size())) {
            auto* item = new QListWidgetItem(h.label + QStringLiteral("  —  ") + QCoreApplication::translate("Preferences", kPages[h.page].title) +
                                                 (h.help.isEmpty() ? QString() : QLatin1Char('\n') + h.help),
                                             results);
            for (size_t i = 0; i < settings.size(); ++i)
                if (settings[i].at == h.at) item->setData(Qt::UserRole, static_cast<int>(i));
        }
        stack->setCurrentWidget(results);
    };
    const auto pick = [&settings, showSetting](QListWidgetItem* item) { showSetting(settings[static_cast<size_t>(item->data(Qt::UserRole).toInt())]); };
    QObject::connect(results, &QListWidget::itemActivated, &dlg, pick);
    QObject::connect(results, &QListWidget::itemClicked, &dlg, pick);
    QObject::connect(list, &QListWidget::itemClicked, &dlg, [showPage, list](QListWidgetItem* item) { showPage(list->row(item)); });
    QObject::connect(list, &QListWidget::currentRowChanged, &dlg, unmark);
    constexpr int kHitRole = Qt::UserRole + 3;
    QObject::connect(search, &QLineEdit::textEdited, &dlg, [=, &settings](const QString& text) {
        filterPages(text);
        suggestions->clear();
        const QString t = text.trimmed();
        unmark();
        if (stack->currentWidget() == results) {
            if (t.isEmpty()) stack->setCurrentIndex(list->currentRow());
            else showResults(t);
        }
        if (t.isEmpty()) {
            completer->popup()->hide();
            return;
        }
        const auto add = [&](const QString& label, int page, int hit = -1) {
            auto* item = new QStandardItem(label);
            item->setData(text, Qt::UserRole + 1);
            item->setData(page, kPageRole);
            item->setData(hit, kHitRole);
            item->setEditable(false);
            suggestions->appendRow(item);
        };
        const std::vector<SettingHit> hits = settingSuggestions(settings, t);
        if (hits.empty()) add(QCoreApplication::translate("Preferences", "Aucun résultat pour « %1 »").arg(t), -2);
        else add(QCoreApplication::translate("Preferences", "%1 - voir tous les résultats").arg(t), -1);
        for (const SettingHit& h : hits) {
            const auto at = std::ranges::find(settings, h.at, &SettingHit::at);
            add(h.label, h.page, static_cast<int>(at - settings.begin()));
        }
        completer->complete();
        completer->popup()->setCurrentIndex(suggestions->index(0, 0));
    });
    QObject::connect(completer, qOverload<const QModelIndex&>(&QCompleter::activated), &dlg, [=, &settings](const QModelIndex& index) {
        const int page = index.data(kPageRole).toInt();
        if (page == -2) { // aucun résultat : rien ne change, la liste reste
            QTimer::singleShot(0, completer, [completer] { completer->complete(); });
            return;
        }
        if (page >= 0) showSetting(settings[static_cast<size_t>(index.data(kHitRole).toInt())]);
        else showResults(search->text().trimmed());
    });
    const auto step = [list, search, completer, showPage](int delta) {
        const int from = list->currentRow();
        completer->popup()->hide();
        search->clear();
        for (int k = 0; k < list->count(); ++k) list->item(k)->setHidden(false);
        showPage(std::clamp(from + delta, 0, list->count() - 1));
    };
    QObject::disconnect(previous, &QPushButton::clicked, list, nullptr);
    QObject::disconnect(next, &QPushButton::clicked, list, nullptr);
    QObject::connect(previous, &QPushButton::clicked, &dlg, [step] { step(-1); });
    QObject::connect(next, &QPushButton::clicked, &dlg, [step] { step(+1); });
    auto* prevKey = new QShortcut(QKeySequence(Qt::ALT | Qt::Key_P), &dlg);
    prevKey->setContext(Qt::WindowShortcut);
    QObject::connect(prevKey, &QShortcut::activated, previous, &QPushButton::click);
    auto* nextKey = new QShortcut(QKeySequence(Qt::ALT | Qt::Key_N), &dlg);
    nextKey->setContext(Qt::WindowShortcut);
    QObject::connect(nextKey, &QShortcut::activated, next, &QPushButton::click);

    auto* outer = new QVBoxLayout(&dlg);
    auto* top = new QHBoxLayout;
    top->addStretch();
    top->addWidget(search);
    outer->addLayout(top);
    auto* row = new QHBoxLayout;
    outer->addLayout(row, 1);
    row->addWidget(list);
    row->addWidget(new screenfit::Scroll(stack), 1); // une page plus haute que l'écran défile, la liste et les boutons restent en vue
    row->addWidget(buttons);
    QWidget::setTabOrder(search, list);
    search->setFocus();
    dlg.resize(dlg.sizeHint().expandedTo(QSize(880, 520)));
    // La boîte a la taille de la plus grande page ; sur un petit écran, seule la page montrée compte pour le défilement
    const auto onlyShown = [stack] {
        for (int i = 0; i < stack->count(); ++i) {
            const auto policy = i == stack->currentIndex() ? QSizePolicy::Preferred : QSizePolicy::Ignored;
            stack->widget(i)->setSizePolicy(stack->widget(i)->sizePolicy().horizontalPolicy(), policy);
        }
        stack->updateGeometry();
    };
    QObject::connect(stack, &QStackedWidget::currentChanged, stack, onlyShown);
    onlyShown();
    if (dlg.exec() != QDialog::Accepted) return false;
    prefs.typeUnit = typeUnit->currentData().toInt();
    prefs.legacyNewDocument = legacyNew->isChecked();
    prefs.autoUpdateDocuments = autoUpdate->isChecked();
    prefs.autoShowHome = autoHome->isChecked();
    prefs.showHomeRecentFiles = homeRecent->isChecked();
    prefs.dynamicColorSliders = dynamicSliders->isChecked();
    prefs.systemTitleBar = systemTitle->isChecked();
    prefs.showFileNameInTitle = fileTitle->isChecked();
    prefs.showMenuColors = menuColors->isChecked();
    prefs.channelsInColor = tinted->isChecked();
    prefs.outlineLayerDrags = outlined->isChecked();
    prefs.simplifiedLayerMenus = simplified->isChecked();
    prefs.autoCollapseIconPanels = autoCollapse->isChecked();
    prefs.autoShowHiddenPanels = autoShow->isChecked();
    prefs.shiftKeyForTools = shiftTools->isChecked();
    prefs.exportClipboard = exportClipboard->isChecked();
    prefs.resizeImageDuringPlace = resizeImageDuringPlace->isChecked();
    prefs.alwaysCreateSmartObjectsWhenPlacing = alwaysCreateSmartObjectsWhenPlacing->isChecked();
    prefs.skipTransformWhenPlacing = skipTransformWhenPlacing->isChecked();
    prefs.hudColorPicker = hudPicker->currentIndex();
    prefs.imageInterpolation = interpolation->currentData().toInt();
    prefs.createNewLayerWhenBrushing = brushLayer->isChecked();
    prefs.openAsTabs = openAsTabs->isChecked();
    prefs.dockFloatingWindows = docking->isChecked();
    prefs.showTooltips = tooltips->isChecked();
    prefs.quietMode = quiet->isChecked();
    prefs.richTooltips = richSaved;
    prefs.touchGestures = gestures->isChecked();
    prefs.trackpadPinch = pinch->isChecked();
    prefs.trackpadRotate = rotate->isChecked();
    prefs.springTools = spring->isChecked();
    prefs.springTimingMs = timing->value();
    prefs.largeTabs = large->isChecked();
    prefs.narrowOptions = narrow->isChecked();
    prefs.doNotAppendCopy = noCopy->isChecked();
    prefs.ignoreRotation = ignoreRotation->isChecked();
    prefs.ignoreExifProfile = ignoreExifProfile->isChecked();
    prefs.wheelZooms = wheel->isChecked();
    prefs.animatedZoom = animated->isChecked();
    prefs.flickPanning = flick->isChecked();
    prefs.overscroll = overscroll->isChecked();
    prefs.zoomResizesWindows = resizes->isChecked();
    prefs.zoomClickedToCenter = clicked->isChecked();
    prefs.arrowsRotateTip = arrows->isChecked();
    prefs.hudVariesHardness = hudHardness->isChecked();
    prefs.hudKeepsOpacity = hudOpacity->isChecked();
    prefs.tabletPressure = tablet->isChecked();
    prefs.pressureCurve = img::ResponseCurve(pressureGraph->points());
    prefs.eraserTipFromBrush = eraserTip->isChecked();
    prefs.transformationValues = values->currentData().toInt();
    prefs.showReferencePoint = reference->isChecked();
    prefs.toolGroupsOnHover = hoverGroups->isChecked();
    prefs.bundleNudges = bundle->isChecked();
    prefs.nudgeBundlePauseMs = pause->value();
    prefs.extraPluginsOn = extraOn->isChecked() && !chosenFolder.isEmpty();
    prefs.galleryMenus = galleryMenus->isChecked();
    prefs.generatorEnabled = generator->isChecked();
    prefs.extraPluginsFolder = chosenFolder;
    prefs.historyLog = logOn->isChecked();
    prefs.historyLogTo = logTo->currentIndex();
    prefs.historyLogFile = logFile->text();
    prefs.historyLogDetail = logDetail->currentIndex();
    prefs.showBrushLeash = leash->isChecked();
    prefs.brushLeashColor = leashColor->color();
    prefs.paintingCursor = paintingChoice->checkedId();
    prefs.brushTipOutline = tipOutline->currentIndex();
    prefs.showCrosshairInBrushTip = cursorChecks.cross;
    prefs.showOnlyCrosshairWhilePainting = cursorChecks.only;
    prefs.noCursorWhilePainting = cursorChecks.hide;
    prefs.brushResultPreview = result->isChecked();
    prefs.otherCursors = otherChoice->checkedId();
    prefs.brushPreviewColor = previewColor->color();
    prefs.gamutColor = gamutColor->color();
    prefs.gamutOpacity = gamutOpacity->value();
    prefs.checkerSize = checkerSize->currentIndex();
    prefs.checkerColors = checkerColors->currentData().toInt();
    prefs.recentFiles = recent->value();
    prefs.exrAcesCg = exrAcesCg->isChecked();
    prefs.lutFolder = lutFolder->text();
    prefs.imagePreviews = previews->currentIndex();
    prefs.maximizePsd = maximize->currentIndex();
    prefs.backgroundSave = background->isChecked();
    prefs.lowercaseExtension = extension->currentIndex() == 0;
    prefs.autoRecovery = recovery->isChecked();
    prefs.recoveryMinutes = recoveryEvery->currentData().toInt();
    prefs.recoverOnLaunch = recoverOnLaunch->isChecked();
    prefs.pdfDpi = pdfDpi->value();
    prefs.pdfFirstPage = pdfFirst->value();
    prefs.pdfLastPage = pdfLast->value();
    prefs.scratchFolders = disks->folders();
    prefs.scratchLimitMb = scratchLimit->value();
    prefs.memoryPercent = memoryUsage ? memoryUsage->percent() : memoryPercent->value();
    prefs.historyStates = history->value();
    prefs.cacheLevels = cacheLevels->value();
    prefs.cacheTileSize = cacheTile->currentData().toInt();
    prefs.quickFormat = quickFormat->currentIndex();
    prefs.quickTransparency = quickTransparency->isChecked();
    prefs.quickSmaller = quickSmaller->isChecked();
    prefs.quickQuality = quickQuality->value();
    prefs.quickWebpLossless = lossless->isChecked();
    prefs.quickWebpQuality = webpQuality->value();
    prefs.quickAskLocation = askLocation->isChecked();
    prefs.quickCopyright = copyrightMetadata->isChecked();
    prefs.quickSrgb = quickSrgb->isChecked();
    prefs.useGpu = gpu->isChecked();
    prefs.lowLatency = lowLatency->isChecked();
    prefs.crashReports = diagnostic->isChecked();
    prefs.language = language->currentData().toString();
    prefs.uiScale = uiScale->currentData().toInt();
    return true;
}

bool resetSavedSettings()
{
    // Ce que l'utilisateur a créé, et les fichiers récents ; les motifs et les jeux de raccourcis et de menus sont des
    // fichiers à part, que rien n'efface ici
    static const QSet<QString> kept{
        QStringLiteral("files/recent"), QStringLiteral("files/recentOpened"), QStringLiteral("prefs/userDictionary"),
        QStringLiteral("view/pixelAspects"), QStringLiteral("view/pixelAspectList"), QStringLiteral("view/pixelAspectsDeleted"), QStringLiteral("view/pixelAspectsRenamed"),
        // Les espaces de travail créés, et les prédéfinis supprimés (PhotoCraft #26020) ; sans la version de la disposition, le prochain lancement les ignorerait
        QStringLiteral("workspace/custom"), QStringLiteral("workspace/saved"), QStringLiteral("workspace/deletedBuiltin"), QStringLiteral("window/layoutVersion"),
        QStringLiteral("brushes/library"), QStringLiteral("brushes/custom"), QStringLiteral("brushes/builtinSet"),
        QStringLiteral("toolPresets/list"), QStringLiteral("toolPresets/sets"), QStringLiteral("shapes/library"), QStringLiteral("shapes/custom"),
        QStringLiteral("styles/custom"), QStringLiteral("styles/groups"), QStringLiteral("styles/order"), QStringLiteral("gradientLibrary"), QStringLiteral("gradientEmptyFolders"), QStringLiteral("gradientSameNames"),
        QStringLiteral("swatchLibrary"), QStringLiteral("new/presets"), QStringLiteral("actions/sets"), QStringLiteral("crop/presets"),
        QStringLiteral("adjust/hdrPresets"), QStringLiteral("curves/presets"), QStringLiteral("levels/presets"), QStringLiteral("exposure/presets"),
        QStringLiteral("hueSaturation/presets"), QStringLiteral("blackWhite/presets"), QStringLiteral("selectiveColor/presets"),
        QStringLiteral("channelMixer/rgb"), QStringLiteral("channelMixer/cmyk"), QStringLiteral("channelMixer/lab"),
        QStringLiteral("rawDefaults/presets"), QStringLiteral("exportAs/presets"), QStringLiteral("analysis/pointPresets"), QStringLiteral("analysis/scalePresets"), QStringLiteral("filter/lightingPresets"), QStringLiteral("type/defaultStyles")};
    QSettings settings;
    // Plus de fichiers récents que la limite d'origine : la limite reste, ou la prochaine ouverture les perdrait
    const auto recent = settings.value(QStringLiteral("files/recent")).toStringList().size();
    const QString limitKey = QStringLiteral("prefs/recentFiles");
    const int limit = settings.value(limitKey, Preferences().recentFiles).toInt();
    const bool keepLimit = std::min<qsizetype>(recent, limit) > Preferences().recentFiles;
    for (const QString& key : settings.allKeys())
        if (!kept.contains(key) && !(keepLimit && key == limitKey) && !key.startsWith(QLatin1String("swatches/"))) settings.remove(key);
    settings.sync();
    return settings.status() == QSettings::NoError;
}

void resetWarningDialogs()
{
    QSettings settings;
    // Les questions de l'enregistrement des PSD reviennent, sauf si le réglage a été changé depuis
    for (const QString& key : {QStringLiteral("imagePreviews"), QStringLiteral("maximizePsd")}) {
        const QVariant kept = settings.value(QStringLiteral("dialogs/%1Skip").arg(key));
        if (kept.isValid() && settings.value(QStringLiteral("prefs/") + key).toInt() == kept.toInt()) settings.setValue(QStringLiteral("prefs/") + key, 2);
    }
    if (settings.value(QStringLiteral("dialogs/fullScreenSkip")).toBool()) settings.setValue(QStringLiteral("dialogs/fullScreenRestored"), true);
    for (const QString& key : settings.allKeys())
        if (key.contains(QLatin1String("skip"), Qt::CaseInsensitive) || key == QLatin1String("dialogs/convertToLayersKeep")) settings.remove(key);
}
