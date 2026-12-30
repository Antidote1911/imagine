// Couches, calculs sur les images, exportation de tracés et de tables de correspondance, fusion HDR.
#include "mainwindow.h"

#include "actionrecorder.h"
#include "blendcombo.h"
#include "calculationspreview.h"
#include "canvaswidget.h"
#include "channeldialogs.h"
#include "core/applyimage.h"
#include "core/exif.h"
#include "core/hdrmerge.h"
#include "core/imagefile.h"
#include "core/pathexport.h"
#include "filebands.h"
#include "livepreview.h"
#include "mergehdr.h"
#include "session.h"
#include "startfolder.h"

#include <QApplication>
#include <QByteArray>
#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHash>
#include <QIODevice>
#include <QImage>
#include <QKeySequence>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QMessageBox>
#include <QObject>
#include <QPointer>
#include <QPushButton>
#include <QSaveFile>
#include <QScopeGuard>
#include <QSet>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QString>
#include <QStringList>
#include <QVBoxLayout>
#include <QVariant>
#include <QWidget>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <iterator>
#include <memory>
#include <numeric>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

void MainWindow::channelOptions(int index)
{
    QPointer<Session> s = idleSession();
    if (!s || index < 0 || index >= static_cast<int>(s->doc().channels.size())) return;
    const auto& channel = s->doc().channels[static_cast<size_t>(index)];
    const bool quick = channel.quickMask, selected = channel.selectedAreas;
    auto o = askChannelOptions(this, channel);
    if (!o || !s || s != idleSession()) return;
    if (o->name.empty() && !quick) o->name = s->nextChannelName().toStdString(); // nom effacé (PhotoCraft #31187)
    QString label = tr("Options de couche");
    if (quick) {
        tools_.quickMaskOptions.color = o->color;
        tools_.quickMaskOptions.opacity = o->opacity;
        tools_.quickMaskOptions.selectedAreas = o->selectedAreas;
        label = selected != o->selectedAreas ? tr("Inverser le masque") : tr("Options du mode Masque");
    }
    const std::string name = channel.name;
    const bool own = index == s->alphaRow();
    if (channel.spot && o->spot) { // ton direct resté tel : rien si rien n'a changé (PhotoCraft #32123)
        if (o->name == channel.name && o->color == channel.color && o->opacity == channel.opacity) return;
        label = tr("Options de couche de ton direct");
    }
    s->setChannelOptions(index, *o, label);
    if (quick || o->spot) return;
    rememberNewChannel(*o);
    if (!own) recorder::add({.kind = recorder::Kind::SelectChannel, .text = name});
    recorder::add({.kind = recorder::Kind::ChannelOptions, .v = {double(o->selectedAreas), o->color[0], o->color[1], o->color[2], std::round(o->opacity * 100)}, .text = o->name});
}

// Destinations de PhotoCraft (channel.duplicate) : ce document, un document ouvert de même taille, ou un nouveau, en niveaux
// de gris
std::vector<Session*> MainWindow::channelTargets(Session* from) const
{
    std::vector<Session*> out;
    for (int k = 0; k < tabs_->count(); ++k) {
        const CanvasWidget* c = canvasAt(k);
        Session* one = c ? c->session() : nullptr;
        if (!one || std::ranges::find(out, one) != out.end()) continue; // une autre vue du même document
        const img::Document &d = one->doc(), &of = from->doc();
        if (one == from || (d.width() == of.width() && d.height() == of.height() && d.color.format.mode != img::ColorMode::Bitmap)) out.push_back(one);
    }
    return out;
}

bool MainWindow::copyChannel(Session* from, int channel, const QString& name, bool invert, Session* to)
{
    auto copy = from->channelCopy(channel, name, invert);
    if (!copy) return false;
    if (to == from) return to->copiedChannel(std::move(*copy), from->isQuickMaskRow(channel));
    if (to) return to->receiveChannel(std::move(*copy));
    auto* fresh = new Session(img::channelDocument(from->doc(), copy->plane, tr("Arrière-plan").toStdString(), channel >= -1 && channel < img::panelColors(from->doc())), tr("Dupliquer la couche"));
    fresh->setUntitledName(name);
    fresh->setUnsaved(true); // jamais enregistré : le fermer demande de l'enregistrer (PhotoCraft #29523)
    addCanvas(fresh);
    return true;
}

void MainWindow::duplicateChannelDialog(int channel, const QString& name)
{
    const QPointer<Session> s = idleSession();
    if (!s || !s->canDuplicateChannel(channel)) return;
    const std::vector<Session*> open = channelTargets(s);
    const std::vector<QPointer<Session>> targets(open.begin(), open.end());
    QStringList titles;
    for (const Session* one : open) titles << one->title();
    const auto own = static_cast<int>(std::ranges::find(open, s.data()) - open.begin());
    const auto pick = askDuplicateChannel(this, name, titles, own);
    if (!pick || !s || s != idleSession()) return;
    using Op = recorder::Op;
    const bool fresh = pick->document == static_cast<int>(targets.size());
    const QPointer<Session> to = fresh ? nullptr : targets[static_cast<size_t>(pick->document)];
    if ((!fresh && !to) || !s->canDuplicateChannel(channel)) return;
    // Avant la copie, qui passe devant le masque temporaire et décale son numéro
    recorder::duplicatedChannel(*s, channel, pick->name.toStdString(), pick->invert, fresh ? Op::FreshDocument : to == s ? Op::ThisDocument : Op::OpenDocument,
                                fresh || to == s ? std::string() : to->title().toStdString());
    copyChannel(s, channel, pick->name, pick->invert, to);
}

void MainWindow::maskDisplayOptions()
{
    Session* s = currentSession();
    if (!s) return;
    const auto& c = s->doc().maskOverlayColor;
    const auto got = askMaskDisplayOptions(this, {QColor(c[0], c[1], c[2]), s->doc().maskOverlayOpacity});
    if (!got) return;
    s->setMaskOverlay(img::Rgba8{static_cast<uint8_t>(got->color.red()), static_cast<uint8_t>(got->color.green()),
                                 static_cast<uint8_t>(got->color.blue()), 255},
                      got->opacity);
    QSettings settings;
    settings.setValue(QStringLiteral("masks/overlayColor"), got->color.name());
    settings.setValue(QStringLiteral("masks/overlayOpacity"), got->opacity);
}

bool MainWindow::splitChannels()
{
    Session* s = idleSession();
    if (!s || !img::canSplit(s->doc())) return false;
    // Noms des nouveaux documents : « photo_Rouge », « photo_Alpha 1 » (PhotoCraft #27575) ; en Bichromie, non mesurée, la première lettre
    QStringList names;
    const img::ColorMode mode = s->doc().color.format.mode;
    if (mode != img::ColorMode::Multichannel)
        for (const QString& n : colorChannelNames(mode == img::ColorMode::Indexed ? img::ColorMode::Rgb : mode)) names << (mode == img::ColorMode::Duotone ? n.left(1).toUpper() : n);
    for (const img::AlphaChannel& c : s->doc().channels) names << QString::fromStdString(c.name);
    std::vector<img::Document> docs = img::splitChannels(s->doc(), tr("Arrière-plan").toStdString());
    const QString base = s->title();
    // L'original se ferme, sans rien demander : ses couches sont toutes là
    s->setUnsaved(false);
    if (!closeDocumentView(currentCanvas())) return false;
    for (size_t k = 0; k < docs.size(); ++k) {
        auto* session = new Session(std::move(docs[k]), tr("Diviser les couches"));
        session->setUntitledName(QStringLiteral("%1_%2").arg(base, names.value(static_cast<qsizetype>(k))));
        session->setUnsaved(true);
        addCanvas(session);
    }
    return true;
}

void MainWindow::mergeChannels()
{
    Session* active = idleSession();
    if (!active || !img::canMergeChannels(active->doc(), active->doc())) return;
    // Les documents ouverts en niveaux de gris de la taille de celui-ci, dans leur ordre d'ouverture : après Diviser les couches,
    // celui des couches (PhotoCraft #32095)
    QList<QPointer<CanvasWidget>> canvases;
    QStringList names;
    const auto offer = [&](CanvasWidget* c) {
        if (!img::canMergeChannels(c->session()->doc(), active->doc())) return;
        for (const auto& known : canvases)
            if (known->session() == c->session()) return; // une autre vue du même document
        canvases << c;
        names << c->session()->title();
    };
    for (CanvasWidget* c : openedCanvases()) offer(c);
    const std::optional<MergeChannels> pick = askMergeChannels(this, names);
    if (!pick) return;
    std::vector<const img::Document*> sources;
    for (const int i : pick->picks) {
        if (!canvases[i]) return; // fermé pendant la boîte
        sources.push_back(&canvases[i]->session()->doc());
    }
    std::optional<img::Document> merged = img::mergeChannels(sources, pick->mode, tr("Arrière-plan").toStdString(), "Alpha");
    if (!merged) return;
    for (const int i : pick->picks) {
        canvases[i]->session()->setUnsaved(false);
        closeDocumentView(canvases[i]);
    }
    auto* session = new Session(std::move(*merged), tr("Fusionner les couches"));
    session->setUntitledName(tr("Sans titre %1").arg(++untitledCounter_));
    session->setUnsaved(true);
    addCanvas(session);
}

namespace {

// Les sources d'Appliquer une image et d'Opérations : les documents ouverts de la même taille et de la même profondeur, dans leur
// ordre d'ouverture, quel que soit celui des onglets (PhotoCraft calculations_documents)
std::vector<Session*> alike(const Session* s, const std::vector<CanvasWidget*>& opened)
{
    std::vector<Session*> out;
    for (CanvasWidget* c : opened)
        if (Session* o = c->session(); o->docRect().size() == s->docRect().size() && o->doc().color.format.sample == s->doc().color.format.sample &&
                                       std::ranges::find(out, o) == out.end())
            out.push_back(o);
    return out;
}

// Un filet sous « Fusionné » quand des calques le suivent
void separateMerged(QComboBox* layers)
{
    if (layers->count() > 1 && layers->itemData(0).toInt() < 0) layers->insertSeparator(1);
}

// Les rangs changent quand un onglet, un calque ou une couche disparaît. Retrouver la source par son identité.
struct ChannelChoice {
    QPointer<Session> document;
    uint64_t layer = 0;
    int channel = -1;
    QString name;

    void remember(Session* src, const QComboBox* layers, const QComboBox* channels)
    {
        document = src;
        const int index = layers->currentData().toInt();
        layer = index < 0 ? 0 : src->doc().layer(index).uid;
        channel = channels->currentData().toInt();
        name = channels->currentText();
    }

    // Faux si le document ou le calque retenu n'est plus là
    bool restoreLayer(QComboBox* layers) const
    {
        if (!document || channel < 0) return false; // rien de retenu
        if (!layer) {
            const int merged = layers->findData(-1);
            if (merged >= 0) layers->setCurrentIndex(merged);
            return merged >= 0;
        }
        for (int i = 0; i < layers->count(); ++i) {
            const int index = layers->itemData(i).isValid() ? layers->itemData(i).toInt() : -1; // un filet n'a pas de rang
            if (index >= 0 && document->doc().layer(index).uid == layer) {
                layers->setCurrentIndex(i);
                return true;
            }
        }
        return false;
    }

    void restoreChannel(QComboBox* channels) const
    {
        const int index = channels->findData(channel);
        if (index >= 0 && (channel < img::kSourceAlpha || channels->itemText(index) == name)) {
            channels->setCurrentIndex(index);
            return;
        }
        if (channel < img::kSourceAlpha) return;
        for (int i = 0; i < channels->count(); ++i)
            if (channels->itemData(i).toInt() >= img::kSourceAlpha && channels->itemText(i) == name) {
                channels->setCurrentIndex(i);
                return;
            }
    }
};

// Dans Appliquer une image, chaque document garde des choix distincts pour la source et le masque (#23604).
struct SourceChoices {
    QPointer<Session> current;
    std::vector<ChannelChoice> rows;

    ChannelChoice& select(Session* src)
    {
        current = src;
        for (auto& row : rows)
            if (row.document == src) return row;
        auto& row = rows.emplace_back();
        row.document = src;
        return row;
    }

    void remember(const QComboBox* layers, const QComboBox* channels)
    {
        std::erase_if(rows, [](const auto& row) { return !row.document; });
        for (auto& row : rows)
            if (row.document == current) row.remember(current, layers, channels);
    }
};

struct ApplyImageMemory {
    QPointer<Session> target;
    SourceChoices source, mask;
    int mode = static_cast<int>(img::BlendMode::Multiply), opacity = 100, offset = 0;
    double scale = 1;
    bool invert = false, preserve = false, masked = false, invertMask = false;
};

// Groupe « Masque… » d'Appliquer une image et d'Opérations : une case, puis Source, Calque, Couche et Inverser ; la
// couche choisie dose l'effet
struct ChannelMaskGroup {
    std::vector<Session*> sources;
    SourceChoices choices;
    bool calculations = false;
    QCheckBox *on = nullptr, *invert = nullptr;
    QComboBox *document = nullptr, *layer = nullptr, *channel = nullptr;
    QWidget* box = nullptr;

    void build(QFormLayout* form, const std::vector<Session*>& docs, const std::function<void()>& changed, Session* calculationsTarget,
               const ApplyImageMemory* last = nullptr)
    {
        calculations = calculationsTarget != nullptr;
        on = new QCheckBox(MainWindow::tr("Masque…"));
        on->setObjectName(QStringLiteral("channelMask"));
        box = new QWidget;
        auto* rows = new QFormLayout(box);
        rows->setContentsMargins(0, 0, 0, 0);
        document = new QComboBox;
        document->setObjectName(QStringLiteral("channelMaskSource"));
        for (Session* src : docs) {
            sources.push_back(src);
            document->addItem(src->title());
            if (src == calculationsTarget || (last && last->mask.current == src)) document->setCurrentIndex(document->count() - 1);
        }
        layer = new QComboBox;
        layer->setObjectName(QStringLiteral("channelMaskLayer"));
        channel = new QComboBox;
        channel->setObjectName(QStringLiteral("channelMaskChannel"));
        // Une autre source peut ajouter « Sélection » ou des couches alpha après l’ouverture.
        channel->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        channel->setMinimumContentsLength(12);
        invert = new QCheckBox(MainWindow::tr("Inverser"));
        invert->setObjectName(QStringLiteral("channelMaskInvert"));
        auto* channelRow = new QHBoxLayout;
        channelRow->addWidget(channel, 1);
        channelRow->addWidget(invert);
        rows->addRow(MainWindow::tr("Source :"), document);
        rows->addRow(MainWindow::tr("Calque :"), layer);
        rows->addRow(MainWindow::tr("Couche :"), channelRow);
        if (last) {
            choices = last->mask;
            on->setChecked(last->masked);
            invert->setChecked(last->invertMask);
        }
        form->addRow(QString(), on);
        form->addRow(QString(), box);
        box->setHidden(!on->isChecked());
        refill();
        QObject::connect(on, &QCheckBox::toggled, box, [this, changed](bool shown) {
            box->setVisible(shown);
            changed();
        });
        QObject::connect(document, &QComboBox::currentIndexChanged, box, [this, changed] {
            choices.remember(layer, channel);
            refill();
            changed();
        });
        for (QComboBox* c : {layer, channel}) QObject::connect(c, &QComboBox::currentIndexChanged, box, changed);
        QObject::connect(invert, &QCheckBox::toggled, box, changed);
    }
    void refill()
    {
        const QSignalBlocker a(layer), b(channel);
        layer->clear();
        channel->clear();
        Session* src = sources[static_cast<size_t>(std::max(0, document->currentIndex()))];
        const auto& saved = choices.select(src);
        const img::Document& d = src->doc();
        if (calculations || d.layerCount() != 1 || !d.layer(0).hasPixels()) layer->addItem(MainWindow::tr("Fusionné"), -1);
        for (int i = d.layerCount() - 1; i >= 0; --i)
            if (d.layer(i).hasPixels()) layer->addItem(QString::fromStdString(d.layer(i).name), i);
        separateMerged(layer);
        fillSourceChannels(channel, d, -1, SourceList::Weight); // pas de Transparence ici (PhotoCraft)
        if (d.hasSelection()) channel->addItem(MainWindow::tr("Sélection"), img::kSourceSelection);
        // Opérations privilégie la première couche alpha, les deux commandes la première couleur à défaut.
        const int first = channel->findData(calculations && !d.channels.empty() ? img::kSourceAlpha : 1);
        if (first >= 0) channel->setCurrentIndex(first);
        saved.restoreLayer(layer);
        saved.restoreChannel(channel);
    }
};

} // namespace

void MainWindow::applyImageDialog()
{
    Session* s = idleSession();
    if (!s) return;
    const Session::ImageApplied through(s);
    if (!canPaint(s) || !s->paintTarget() || s->refusedBeforeClip()) return;
    auto last = property("applyImage").value<ApplyImageMemory>();
    const bool gray = s->grayTarget(); // masque de fusion ou couche alpha : une seule couche
    const img::PixelFormat format = s->doc().color.format;
    const std::vector<Session*> sources = alike(s, openedCanvases());
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Appliquer une image"));
    auto* root = new QVBoxLayout(&dlg);
    auto* sourceBox = new QGroupBox(tr("Source"));
    auto* sourceForm = new QFormLayout(sourceBox);
    auto* document = new QComboBox;
    document->setObjectName(QStringLiteral("applySource"));
    for (Session* src : sources) document->addItem(src->title());
    // Seule la même cible retrouve son document source, à condition qu'il soit toujours compatible.
    auto active = std::find(sources.begin(), sources.end(), last.source.current.data());
    if (last.target != s || active == sources.end()) active = std::find(sources.begin(), sources.end(), s);
    document->setCurrentIndex(static_cast<int>(active - sources.begin()));
    auto* layer = new QComboBox;
    layer->setObjectName(QStringLiteral("applyLayer"));
    auto* channel = new QComboBox;
    channel->setObjectName(QStringLiteral("applyChannel"));
    auto* invert = new QCheckBox(tr("Inverser"));
    invert->setObjectName(QStringLiteral("applyInvert"));
    const auto fillChannels = [&] {
        fillSourceChannels(channel, sources[static_cast<size_t>(std::max(0, document->currentIndex()))]->doc(), layer->currentData().toInt(), SourceList::Image);
    };
    const auto fillLayers = [&] {
        const QSignalBlocker a(layer), b(channel);
        layer->clear();
        channel->clear();
        Session* src = sources[static_cast<size_t>(std::max(0, document->currentIndex()))];
        // Un calque seul est la seule source : Fusionné le doublerait (PhotoCraft apply_image_layer_entries)
        if (src->doc().layerCount() != 1 || !src->doc().layer(0).hasPixels()) layer->addItem(tr("Fusionné"), -1);
        for (int i = src->doc().layerCount() - 1; i >= 0; --i)
            if (src->doc().layer(i).hasPixels()) layer->addItem(QString::fromStdString(src->doc().layer(i).name), i);
        const auto& saved = last.source.select(src);
        saved.restoreLayer(layer);
        fillChannels();
        saved.restoreChannel(channel);
    };
    fillLayers();
    connect(layer, &QComboBox::currentIndexChanged, &dlg, fillChannels); // avant l'aperçu, branché plus bas
    sourceForm->addRow(tr("Source :"), document);
    sourceForm->addRow(tr("Calque :"), layer);
    auto* channelRow = new QHBoxLayout;
    channelRow->addWidget(channel, 1);
    channelRow->addWidget(invert);
    sourceForm->addRow(tr("Couche :"), channelRow);
    const QString targetName = s->alphaTarget() >= 0 ? QString::fromStdString(s->doc().channels[static_cast<size_t>(s->alphaTarget())].name)
                               : gray               ? tr("%1, masque de fusion").arg(QString::fromStdString(s->doc().activeLayer()->name))
                                                    : QStringLiteral("%1, %2").arg(QString::fromStdString(s->doc().activeLayer()->name), compositeChannelName(format.mode));
    auto* target = new QLabel(QStringLiteral("%1 (%2)").arg(s->title(), targetName));
    auto* blendBox = new QGroupBox;
    auto* blendForm = new QFormLayout(blendBox);
    auto* mode = new QComboBox;
    mode->setObjectName(QStringLiteral("applyMode"));
    fillBlendModes(mode);
    // Pas de Fondu ni de modes de couleur ; Ajout et Soustraction après Mélange maximal, comme dans Photoshop. Couleur plus
    // foncée et plus claire comparent des pixels RVB : ni en CMJN ni en Lab, sauf sur une seule couche (PhotoCraft)
    const bool wholeTarget = !gray && s->allColorsTargeted();
    const bool wholeRefused = wholeTarget && format.colors() > 1 && format.mode != img::ColorMode::Rgb;
    for (int k = mode->count() - 1; k >= 0; --k) {
        const QVariant d = mode->itemData(k);
        if (!d.isValid()) continue;
        const auto m = static_cast<img::BlendMode>(d.toInt());
        if (m == img::BlendMode::Dissolve || m == img::BlendMode::Hue || m == img::BlendMode::Saturation || m == img::BlendMode::Color ||
            m == img::BlendMode::Luminosity ||
            ((m == img::BlendMode::DarkerColor || m == img::BlendMode::LighterColor) && wholeRefused))
            mode->removeItem(k);
    }
    while (mode->count() && !mode->itemData(mode->count() - 1).isValid()) mode->removeItem(mode->count() - 1);
    const int hardMix = mode->findData(static_cast<int>(img::BlendMode::HardMix));
    mode->insertItem(hardMix + 1, tr("Ajout"), 1000);
    mode->insertItem(hardMix + 2, tr("Soustraction"), 1001);
    selectBlendMode(mode, img::BlendMode::Multiply);
    auto* opacity = new QSpinBox;
    opacity->setObjectName(QStringLiteral("applyOpacity"));
    opacity->setRange(0, 100);
    opacity->setValue(100);
    opacity->setSuffix(QStringLiteral(" %"));
    auto* scale = new QDoubleSpinBox;
    scale->setRange(1, 2);
    scale->setDecimals(3);
    scale->setValue(1);
    auto* offset = new QSpinBox;
    offset->setRange(-255, 255);
    auto* preserve = new QCheckBox(tr("Conserver la transparence"));
    preserve->setObjectName(QStringLiteral("applyPreserve"));
    const bool single = !s->allColorsTargeted() && std::has_single_bit(s->colorTarget());
    preserve->setEnabled(!gray && !s->doc().activeLayer()->background && !single);
    preserve->setChecked(preserve->isEnabled() && (last.preserve || s->doc().activeLayer()->transparencyLocked()));
    std::function<void()> update;
    ChannelMaskGroup mask;
    auto* scaleRow = new QHBoxLayout;
    auto* scaleLabel = new QLabel(tr("Échelle :"));
    auto* offsetLabel = new QLabel(tr("Décalage :"));
    scaleRow->addWidget(scaleLabel);
    scaleRow->addWidget(scale);
    scaleRow->addWidget(offsetLabel);
    scaleRow->addWidget(offset);
    blendForm->addRow(tr("Cible :"), target);
    blendForm->addRow(tr("Fusion :"), mode);
    blendForm->addRow(tr("Opacité :"), opacity);
    blendForm->addRow(QString(), scaleRow);
    blendForm->addRow(QString(), preserve);
    mask.build(blendForm, sources, [&update] { update(); }, nullptr, &last);
    auto* previewBox = new QCheckBox(tr("Aperçu"));
    previewBox->setChecked(true);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    root->addWidget(sourceBox);
    root->addWidget(blendBox);
    root->addWidget(previewBox);
    root->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    invert->setChecked(last.invert);
    if (const int i = mode->findData(last.mode); i >= 0) mode->setCurrentIndex(i);
    opacity->setValue(last.opacity);
    scale->setValue(last.scale);
    offset->setValue(last.offset);
    const auto blending = [&] {
        img::ApplyBlend b;
        const int d = mode->currentData().toInt();
        b.kind = d == 1000 ? img::ApplyBlend::Kind::Add : d == 1001 ? img::ApplyBlend::Kind::Subtract : img::ApplyBlend::Kind::Mode;
        if (d < 1000) b.mode = static_cast<img::BlendMode>(d);
        b.scale = static_cast<float>(scale->value());
        b.offset = static_cast<float>(offset->value());
        return b;
    };
    // L'aperçu change le calque, qui peut être sa propre source : les sources se lisent dans les documents d'avant lui, une fois
    // par choix, dans le fil du calcul
    QHash<const Session*, std::shared_ptr<const img::Document>> snapshots;
    const auto snapshot = [&](const Session* from) {
        auto& copy = snapshots[from];
        if (!copy) copy = std::make_shared<const img::Document>(from->doc());
        return copy;
    };
    snapshot(s);
    struct Source {
        img::CalculationSource from;
        std::once_flag read;
        img::SourcePlanes planes;                 // sur un calque
        std::vector<std::array<float, 3>> single; // sur un masque ou une couche alpha
        std::vector<float> weight;                // « Masque… »
    };
    const auto chosen = [&](std::shared_ptr<Source>& kept, const Session* from, const QComboBox* l, const QComboBox* c, const QCheckBox* inverted) {
        const img::CalculationSource now{snapshot(from), l->currentData().toInt(), c->currentData().toInt(), inverted->isChecked()};
        if (kept && kept->from == now) return kept;
        kept = std::make_shared<Source>();
        kept->from = now;
        return kept;
    };
    std::shared_ptr<Source> sourceKept, maskKept;
    const auto filter = [&]() -> Session::Filter {
        const auto source = chosen(sourceKept, sources[static_cast<size_t>(std::max(0, document->currentIndex()))], layer, channel, invert);
        img::ApplyBlend b = blending();
        if (!wholeTarget && b.mode == img::BlendMode::DarkerColor) b.mode = img::BlendMode::Darken;
        if (!wholeTarget && b.mode == img::BlendMode::LighterColor) b.mode = img::BlendMode::Lighten;
        const float op = static_cast<float>(opacity->value()) / 100.0f;
        const auto weight = mask.on->isChecked() ? chosen(maskKept, mask.sources[static_cast<size_t>(std::max(0, mask.document->currentIndex()))], mask.layer, mask.channel, mask.invert) : nullptr;
        const auto weights = [weight]() -> const std::vector<float>* {
            if (!weight) return nullptr;
            std::call_once(weight->read, [&f = *weight] { f.weight = img::grayPlane(*f.from.doc, f.from.layer, f.from.channel, f.from.invert); });
            return &weight->weight;
        };
        const bool keep = gray || preserve->isChecked() || s->doc().activeLayer()->transparencyLocked() || s->doc().activeLayer()->pixelsLocked() || s->doc().activeLayer()->background;
        const int w = s->doc().width();
        if (gray) {
            return [source, b, op, keep, w, ink = s->spotTarget(), weights](img::Plane& plane, const img::Rect& area, const img::Mask& sel) {
                std::call_once(source->read, [&f = *source] {
                    const std::vector<float> one = img::maskSource(*f.from.doc, f.from.layer, f.from.channel, f.from.invert);
                    f.single.resize(one.size());
                    for (size_t i = 0; i < one.size(); ++i) f.single[i].fill(one[i]);
                });
                return img::applyImage(plane, area, sel, source->single, w, b, op, keep, weights(), true, ink);
            };
        }
        return [source, color = s->doc().color, b, op, keep, w, weights](img::Plane& plane, const img::Rect& area, const img::Mask& sel) {
            std::call_once(source->read, [&f = *source] { f.planes = img::sourcePlanes(*f.from.doc, f.from.layer, f.from.channel, f.from.invert); });
            return img::applyImage(plane, color, area, sel, source->planes, w, b, op, keep, weights());
        };
    };
    LivePreview live(&dlg, s, currentCanvas());
    const auto show = [&] {
        const Session::Filter full = filter();
        if (!live.request({full})) s->previewFilter(full);
    };
    update = [&] {
        const bool addSub = mode->currentData().toInt() >= 1000;
        for (QWidget* widget : std::initializer_list<QWidget*>{scaleLabel, scale, offsetLabel, offset}) widget->setVisible(addSub);
        if (previewBox->isChecked()) return show();
        live.stop();
        s->hidePreview();
    };
    connect(document, &QComboBox::currentIndexChanged, &dlg, [&] {
        last.source.remember(layer, channel);
        fillLayers();
        update();
    });
    for (QComboBox* c : {layer, channel, mode}) connect(c, &QComboBox::currentIndexChanged, &dlg, update);
    for (QCheckBox* c : {invert, preserve, previewBox}) connect(c, &QCheckBox::toggled, &dlg, update);
    connect(opacity, &QSpinBox::valueChanged, &dlg, update);
    connect(offset, &QSpinBox::valueChanged, &dlg, update);
    connect(scale, &QDoubleSpinBox::valueChanged, &dlg, update);
    // OK attend le résultat complet sans bloquer la fenêtre ; Annuler reste possible
    bool closing = false;
    connect(&live, &LivePreview::idle, &dlg, [&] {
        if (closing) dlg.accept();
    });
    connect(buttons, &QDialogButtonBox::accepted, &dlg, [&] {
        if (closing) return;
        if (!previewBox->isChecked()) show();
        if (!live.started() || live.settled()) return dlg.accept();
        closing = true;
        for (QWidget* box : std::initializer_list<QWidget*>{sourceBox, blendBox, previewBox, buttons->button(QDialogButtonBox::Ok)}) box->setEnabled(false);
        dlg.setCursor(Qt::BusyCursor);
        live.hurry();
    });
    update();
    const bool accepted = dlg.exec() == QDialog::Accepted;
    const bool complete = live.complete(); // l'aperçu des derniers réglages est le résultat
    live.stop();
    if (accepted) {
        if (!complete) s->previewFilter(filter());
        s->endPreview(true, tr("Appliquer une image"));
        last.target = s;
        last.source.remember(layer, channel);
        mask.choices.remember(mask.layer, mask.channel);
        last.mask = std::move(mask.choices);
        last.masked = mask.on->isChecked();
        last.invertMask = mask.invert->isChecked();
        last.invert = invert->isChecked();
        last.mode = mode->currentData().toInt();
        last.opacity = opacity->value();
        last.scale = scale->value();
        last.offset = offset->value();
        if (preserve->isEnabled()) last.preserve = preserve->isChecked();
        setProperty("applyImage", QVariant::fromValue(last));
    } else {
        s->endPreview(false, QString());
    }
}

namespace {

// Les réglages validés suivent le document ouvert. Les indices d’onglet, de calque et de couche peuvent changer.
struct CalculationMemory {
    std::array<ChannelChoice, 2> sources;
    std::array<bool, 2> invert{};
    int opacity = 100, offset = 0, result = 0;
    double scale = 1;
};

} // namespace

void MainWindow::calculationsDialog()
{
    Session* s = idleSession();
    if (!s) return;
    const std::vector<Session*> sources = alike(s, openedCanvases());
    auto kept = s->property("calculations").value<CalculationMemory>();
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Opérations"));
    auto* root = new QVBoxLayout(&dlg);
    // Deux groupes Source 1 et Source 2 : Source, Calque, Couche, Inverser
    struct SourceRow {
        QComboBox *document, *layer, *channel;
        QCheckBox* invert;
    };
    std::array<SourceRow, 2> rows{};
    for (int k = 0; k < 2; ++k) {
        auto* box = new QGroupBox(tr("Source %1").arg(k + 1));
        auto* form = new QFormLayout(box);
        SourceRow& r = rows[static_cast<size_t>(k)];
        r.document = new QComboBox;
        r.document->setObjectName(QStringLiteral("calcSource%1").arg(k + 1));
        for (Session* src : sources) r.document->addItem(src->title());
        r.document->setCurrentIndex(static_cast<int>(std::find(sources.begin(), sources.end(), s) - sources.begin()));
        r.layer = new QComboBox;
        r.layer->setObjectName(QStringLiteral("calcLayer%1").arg(k + 1));
        r.channel = new QComboBox;
        r.channel->setObjectName(QStringLiteral("calcChannel%1").arg(k + 1));
        r.invert = new QCheckBox(tr("Inverser"));
        r.invert->setObjectName(QStringLiteral("calcInvert%1").arg(k + 1));
        // Tous les calques sauf les groupes : un calque sans pixels a son masque et sa transparence. Fusionné ne double pas un
        // calque unique ; Source 2 part du calque actif (PhotoCraft #14520).
        const auto refill = [&r, &sources, k] {
            Session* src = sources[static_cast<size_t>(std::max(0, r.document->currentIndex()))];
            const img::Document& d = src->doc();
            const QSignalBlocker block(r.layer);
            r.layer->clear();
            if (d.layerCount() != 1 || !d.layer(0).hasPixels()) r.layer->addItem(tr("Fusionné"), -1);
            if (d.color.format.mode != img::ColorMode::Multichannel) // son image est dans ses encres
                for (int i = d.layerCount() - 1; i >= 0; --i)
                    if (!d.isGroup(i)) r.layer->addItem(QString::fromStdString(d.layer(i).name), i);
            if (r.layer->count() == 0) r.layer->addItem(tr("Fusionné"), -1);
            separateMerged(r.layer);
            const int active = k == 1 ? r.layer->findData(d.activeOrNone()) : -1;
            r.layer->setCurrentIndex(std::max(0, active));
            r.channel->clear();
            fillSourceChannels(r.channel, d, r.layer->currentData().toInt(), SourceList::Gray);
        };
        refill();
        connect(r.document, &QComboBox::currentIndexChanged, &dlg, refill);
        connect(r.layer, &QComboBox::currentIndexChanged, &dlg, [&r, &sources] {
            fillSourceChannels(r.channel, sources[static_cast<size_t>(std::max(0, r.document->currentIndex()))]->doc(), r.layer->currentIndex() < 0 ? -1 : r.layer->currentData().toInt(), SourceList::Gray);
        });
        const auto& saved = kept.sources[static_cast<size_t>(k)];
        // Document fermé ou calque supprimé : la source entière repart de ses valeurs par défaut (PhotoCraft #14520)
        if (const auto it = std::find(sources.begin(), sources.end(), saved.document.data()); it != sources.end()) {
            r.document->setCurrentIndex(static_cast<int>(it - sources.begin()));
            if (saved.restoreLayer(r.layer)) {
                saved.restoreChannel(r.channel);
                r.invert->setChecked(kept.invert[static_cast<size_t>(k)]);
            } else {
                r.document->setCurrentIndex(static_cast<int>(std::find(sources.begin(), sources.end(), s) - sources.begin()));
                refill();
            }
        }
        form->addRow(tr("Source :"), r.document);
        form->addRow(tr("Calque :"), r.layer);
        auto* channelRow = new QHBoxLayout;
        channelRow->addWidget(r.channel, 1);
        channelRow->addWidget(r.invert);
        form->addRow(tr("Couche :"), channelRow);
        root->addWidget(box);
    }
    auto* blendBox = new QWidget;
    auto* blendForm = new QFormLayout(blendBox);
    auto* mode = new QComboBox;
    mode->setObjectName(QStringLiteral("calcMode"));
    fillBlendModes(mode);
    for (int k = mode->count() - 1; k >= 0; --k) {
        const QVariant d = mode->itemData(k);
        if (!d.isValid()) continue;
        const auto m = static_cast<img::BlendMode>(d.toInt());
        if (m == img::BlendMode::Dissolve || m == img::BlendMode::Hue || m == img::BlendMode::Saturation || m == img::BlendMode::Color ||
            m == img::BlendMode::Luminosity || m == img::BlendMode::DarkerColor || m == img::BlendMode::LighterColor)
            mode->removeItem(k);
    }
    while (mode->count() && !mode->itemData(mode->count() - 1).isValid()) mode->removeItem(mode->count() - 1);
    const int hardMix = mode->findData(static_cast<int>(img::BlendMode::HardMix));
    mode->insertItem(hardMix + 1, tr("Ajout"), 1000);
    mode->insertItem(hardMix + 2, tr("Soustraction"), 1001);
    selectBlendMode(mode, img::BlendMode::Multiply);
    // Seule la fusion est commune aux documents (#14531).
    const auto lastBlend = property("calculationsBlend");
    if (lastBlend.isValid()) mode->setCurrentIndex(mode->findData(lastBlend));
    auto* opacity = new QSpinBox;
    opacity->setObjectName(QStringLiteral("calcOpacity"));
    opacity->setRange(0, 100);
    opacity->setValue(kept.opacity);
    opacity->setSuffix(QStringLiteral(" %"));
    auto* scale = new QDoubleSpinBox;
    scale->setObjectName(QStringLiteral("calcScale"));
    scale->setRange(1, 2);
    scale->setDecimals(3);
    scale->setValue(kept.scale);
    auto* offset = new QSpinBox;
    offset->setObjectName(QStringLiteral("calcOffset"));
    offset->setRange(-255, 255);
    offset->setValue(kept.offset);
    ChannelMaskGroup mask;
    auto* result = new QComboBox;
    result->setObjectName(QStringLiteral("calcResult"));
    // L'ordre de Photoshop ; la donnée est la destination d'applyCalculations (PhotoCraft)
    result->addItem(tr("Nouveau document"), 1);
    result->addItem(tr("Nouvelle couche"), 0);
    result->addItem(tr("Sélection"), 2);
    result->setCurrentIndex(result->findData(kept.result));
    blendForm->addRow(tr("Fusion :"), mode);
    blendForm->addRow(tr("Opacité :"), opacity);
    blendForm->addRow(tr("Échelle :"), scale);
    blendForm->addRow(tr("Décalage :"), offset);
    std::function<void()> update;
    mask.build(blendForm, sources, [&update] { update(); }, s);
    blendForm->addRow(tr("Résultat :"), result);
    root->addWidget(blendBox); // Fusion, Opacité, Masque et Résultat sous les deux sources, comme dans Photoshop
    const auto showScale = [&] {
        const bool addSub = mode->currentData().toInt() >= 1000;
        if (!addSub) {
            scale->setValue(1);
            offset->setValue(0);
        }
        for (QWidget* widget : std::initializer_list<QWidget*>{scale, offset}) {
            widget->setVisible(addSub);
            if (QWidget* label = blendForm->labelForField(widget)) label->setVisible(addSub);
        }
    };
    connect(mode, &QComboBox::currentIndexChanged, &dlg, showScale);
    showScale();
    auto* previewBox = new QCheckBox(tr("Aperçu"));
    previewBox->setObjectName(QStringLiteral("calcPreview"));
    previewBox->setChecked(true);
    previewBox->setShortcut(QKeySequence(Qt::ALT | Qt::Key_P));
    root->addWidget(previewBox);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    root->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    // Le masque a sa propre liste de documents. Deux sources du même document partagent leur instantané.
    QHash<Session*, std::shared_ptr<const img::Document>> snapshots;
    const auto source = [&](const auto& row, const std::vector<Session*>& documents) {
        Session* src = documents[static_cast<size_t>(row.document->currentIndex())];
        auto& copy = snapshots[src];
        if (!copy) copy = std::make_shared<const img::Document>(src->doc());
        return img::CalculationSource{copy, row.layer->currentData().toInt(), row.channel->currentData().toInt(), row.invert->isChecked()};
    };
    CalculationsPreview preview(currentCanvas(), [&] {
        img::Calculation request;
        for (size_t i = 0; i < rows.size(); ++i) request.sources[i] = source(rows[i], sources);
        if (mask.on->isChecked()) request.mask = source(mask, mask.sources);
        const int d = mode->currentData().toInt();
        auto& b = request.blend;
        b.kind = d == 1000 ? img::ApplyBlend::Kind::Add : d == 1001 ? img::ApplyBlend::Kind::Subtract : img::ApplyBlend::Kind::Mode;
        if (d < 1000) b.mode = static_cast<img::BlendMode>(d);
        b.scale = static_cast<float>(scale->value());
        b.offset = static_cast<float>(offset->value());
        request.opacity = static_cast<float>(opacity->value()) / 100.f;
        return request;
    });
    update = [&] { preview.update(previewBox->isChecked()); };
    for (const auto& r : rows) {
        for (QComboBox* box : {r.document, r.layer, r.channel}) connect(box, &QComboBox::currentIndexChanged, &dlg, update);
        connect(r.invert, &QCheckBox::toggled, &dlg, update);
    }
    connect(mode, &QComboBox::currentIndexChanged, &dlg, update);
    connect(opacity, &QSpinBox::valueChanged, &dlg, update);
    connect(scale, &QDoubleSpinBox::valueChanged, &dlg, update);
    connect(offset, &QSpinBox::valueChanged, &dlg, update);
    connect(previewBox, &QCheckBox::toggled, &dlg, update);
    update();
    if (dlg.exec() != QDialog::Accepted) return;
    auto values = preview.takeResult();
    if (values.empty()) {
        QMessageBox::warning(this, tr("Opérations"), tr("Impossible de calculer la couche résultat."));
        return;
    }
    for (size_t i = 0; i < rows.size(); ++i) {
        const auto& r = rows[i];
        kept.sources[i].remember(sources[static_cast<size_t>(r.document->currentIndex())], r.layer, r.channel);
        kept.invert[i] = r.invert->isChecked();
    }
    kept.opacity = opacity->value();
    kept.scale = scale->value();
    kept.offset = offset->value();
    kept.result = result->currentData().toInt();
    if (kept.result != 1 && !s->applyCalculations(values, kept.result)) return;
    s->setProperty("calculations", QVariant::fromValue(kept));
    setProperty("calculationsBlend", mode->currentData());
    if (kept.result != 1) return;
    // Dans le document Multicouche, « Alpha 1 » contient la quantité d’encre noire, complément du ton calculé.
    img::Document doc(s->doc().width(), s->doc().height());
    doc.color.format = {img::ColorMode::Multichannel, s->doc().color.format.sample};
    doc.resolution = s->doc().resolution;
    doc.addLayer(tr("Arrière-plan").toStdString());
    doc.layer(0).background = true;
    auto& ink = doc.channels.emplace_back();
    ink.name = tr("Alpha %1").arg(1).toStdString();
    ink.color = {0, 0, 0};
    ink.opacity = 0;
    ink.spot = ink.visible = true;
    for (float& v : values) v = 1.f - v;
    img::writeCoverage(ink.plane.pixels, doc.color.format.sample, doc.bounds(), values.data());
    auto* session = new Session(std::move(doc), tr("Opérations"));
    session->setUnsaved(true); // jamais enregistré : le fermer demande de l'enregistrer (PhotoCraft #29212)
    session->setUntitledName(tr("Sans titre %1").arg(++untitledCounter_));
    addCanvas(session);
}

// Les tracés enregistrés d'abord, puis le tracé de travail (PhotoCraft #13776)
static std::vector<int> illustratorOrder(const img::Document& d)
{
    std::vector<int> order(d.paths.size());
    std::iota(order.begin(), order.end(), 0);
    std::ranges::stable_partition(order, [&](int i) { return !d.paths[static_cast<size_t>(i)].work; });
    return order;
}

int MainWindow::illustratorPathChoice() const
{
    const Session* s = currentSession();
    if (!s) return 0;
    const std::vector<int> order = illustratorOrder(s->doc());
    if (const auto at = std::ranges::find(order, s->activePath()); at != order.end()) return 2 + static_cast<int>(at - order.begin());
    return s->activePath() == Session::kLayerPath && s->hasLayerPath() ? 2 + static_cast<int>(order.size()) : 1;
}

QStringList MainWindow::illustratorPathChoices() const
{
    Session* s = currentSession();
    QStringList out{tr("Limites du document")};
    if (!s) return out;
    QStringList paths;
    for (const int i : illustratorOrder(s->doc())) paths << QString::fromStdString(s->doc().paths[static_cast<size_t>(i)].name);
    if (const QString layer = s->layerPathName(); !layer.isEmpty()) paths << layer;
    if (!paths.isEmpty()) out << tr("Tous les tracés") << paths; // sans tracé, les limites seules (PhotoCraft #13776)
    return out;
}

bool MainWindow::exportPathsToIllustrator(int choice, const QString& file)
{
    Session* s = currentSession();
    if (!s) return false;
    const img::Document& d = s->doc();
    std::vector<const img::Path*> paths;
    const img::Layer* active = d.activeLayer();
    const img::Path* layerPath = active && active->vmask ? &active->vmask->path : nullptr;
    if (choice == 1) { // Tous les tracés : ceux du panneau, puis celui du calque actif
        for (const img::NamedPath& p : d.paths) paths.push_back(&p.path);
        if (layerPath) paths.push_back(layerPath);
    } else if (choice >= 2 && choice - 2 < static_cast<int>(d.paths.size())) {
        paths.push_back(&d.paths[static_cast<size_t>(illustratorOrder(d)[static_cast<size_t>(choice - 2)])].path);
    } else if (choice == 2 + static_cast<int>(d.paths.size()) && layerPath) {
        paths.push_back(layerPath);
    }
    const std::string text = img::pathsToIllustrator(paths, QFileInfo(file).fileName().toStdString(), d.width(), d.height(), d.resolution);
    QFile f(file);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    if (f.write(text.data(), static_cast<qint64>(text.size())) != static_cast<qint64>(text.size())) return false;
    filebands::exported(file);
    return true;
}

namespace {
constexpr struct {
    const char* extension;
    img::LutExportFormat format;
} lutFormats[] = {{"3DL", img::LutExportFormat::ThreeDl}, {"CUBE", img::LutExportFormat::Cube},
                  {"CSP", img::LutExportFormat::Csp}, {"ICC", img::LutExportFormat::Icc}};

std::optional<img::LutExportFormat> lutFormat(const QString& suffix)
{
    for (const auto& f : lutFormats)
        if (suffix.compare(QLatin1String(f.extension), Qt::CaseInsensitive) == 0) return f.format;
    return std::nullopt;
}
} // namespace

void MainWindow::exportColorLookupDialog()
{
    QPointer<Session> s = idleSession();
    if (!s) return;
    if (const auto why = img::lutExportError(s->doc()); !why.empty()) {
        QMessageBox::information(this, tr("Exporter les tables de correspondance des couleurs"), QString::fromStdString(why));
        return;
    }
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Exporter les tables de correspondance des couleurs"));
    auto* form = new QFormLayout(&dlg);
    form->setSizeConstraint(QLayout::SetFixedSize);
    const auto defaultName = QFileInfo(s->title()).completeBaseName();
    auto* description = new QLineEdit(defaultName);
    description->setMinimumWidth(280);
    description->setObjectName(QStringLiteral("lutDescription"));
    QSettings settings;
    auto* copyright = new QLineEdit(settings.value(QStringLiteral("lut/copyright")).toString());
    copyright->setObjectName(QStringLiteral("lutCopyright"));
    form->addRow(tr("Description :"), description);
    form->addRow(tr("Copyright :"), copyright);
    auto* scope = new QComboBox;
    scope->setObjectName(QStringLiteral("lutScope"));
    scope->addItem(s->doc().color.format.mode == img::ColorMode::Rgb ? tr("Tous les calques visibles") : tr("Tous les réglages visibles du premier niveau"));
    scope->addItem(tr("Réglages sélectionnés"));
    if (!img::lutLayers(s->doc(), img::LutScope::Selected).empty()) scope->setCurrentIndex(1);
    else if (auto* model = qobject_cast<QStandardItemModel*>(scope->model())) model->item(1)->setEnabled(false);
    form->addRow(tr("Portée :"), scope);
    const auto selectedScope = [scope] { return scope->currentIndex() == 1 ? img::LutScope::Selected : img::LutScope::All; };
    auto* quality = new QGroupBox(tr("Qualité"));
    auto* ql = new QFormLayout(quality);
    // Une fraction saisie reste affichée, et la table n'en prend que la partie entière (PhotoCraft #13749)
    class GridField final : public QDoubleSpinBox {
    public:
        QString textFromValue(double v) const override { return locale().toString(v, 'g', 6); }
        int points() const { return static_cast<int>(value()); }
    };
    auto* grid = new GridField;
    grid->setObjectName(QStringLiteral("lutGrid"));
    grid->setGroupSeparatorShown(false);
    grid->setDecimals(2);
    grid->setRange(7, 256);
    grid->setValue(settings.value(QStringLiteral("lut/grid"), 32).toDouble());
    ql->addRow(tr("Points de grille :"), grid);
    form->addRow(quality);
    auto* formats = new QGroupBox(tr("Formats"));
    auto* fl = new QHBoxLayout(formats);
    const auto saved = settings.value(QStringLiteral("lut/formats"), QStringList{QStringLiteral("CUBE")}).toStringList();
    QList<QCheckBox*> choices;
    for (const auto& format : lutFormats) {
        const auto ext = QString::fromLatin1(format.extension);
        auto* box = new QCheckBox(ext == QLatin1String("ICC") ? tr("Profil ICC") : ext);
        box->setObjectName(QStringLiteral("lutFormat") + ext);
        box->setChecked(saved.contains(ext));
        choices.push_back(box);
        fl->addWidget(box);
    }
    form->addRow(formats);
    auto* hint = new QLabel;
    hint->setObjectName(QStringLiteral("lutHint"));
    hint->setWordWrap(true);
    form->addRow(hint);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    const auto selected = [&]() {
        QStringList checked;
        for (int i = 0; i < choices.size(); ++i)
            if (choices[i]->isChecked()) checked << QString::fromLatin1(lutFormats[i].extension);
        return checked;
    };
    const auto refresh = [&] {
        const auto checked = selected();
        const bool iccOnly = checked.size() == 1 && checked.first() == QLatin1String("ICC");
        const int n = iccOnly ? std::min(grid->points(), 255) : grid->points();
        const bool fits = s && img::lutGridFits(s->doc(), n, selectedScope());
        const bool spatial = s && img::lutReadsNeighbours(s->doc(), selectedScope());
        buttons->button(QDialogButtonBox::Ok)->setEnabled(!checked.isEmpty() && fits && !spatial);
        QStringList notes;
        if (spatial) notes << tr("Une table de correspondance des couleurs ne peut pas contenir un calque Clarté et correction du voile : masquez-le, puis exportez à nouveau.");
        if (!fits) notes << tr("L’image est trop petite pour cette grille. Réduisez le nombre de points ou agrandissez l’image.");
        if (checked.contains(QStringLiteral("3DL")))
            notes << tr("Certains lecteurs 3DL éclaircissent ou refusent les tables sombres. Pour ces tables, choisissez CUBE ou CSP.");
        if (checked.contains(QStringLiteral("ICC")) && grid->points() == 256)
            notes << tr("Le profil ICC utilisera 255 points par axe.");
        if (s && !img::lutGrainLayers(s->doc(), selectedScope()).empty()) notes << tr("Une table ne peut pas garder le grain : il en sera absent.");
        hint->setText(notes.join(QLatin1Char('\n')));
        hint->setVisible(!notes.isEmpty());
        dlg.adjustSize();
    };
    for (auto* box : choices) connect(box, &QCheckBox::toggled, &dlg, refresh);
    connect(grid, &QDoubleSpinBox::valueChanged, &dlg, refresh);
    connect(scope, &QComboBox::currentIndexChanged, &dlg, refresh);
    refresh();
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted) return;
    const auto checked = selected();
    if (checked.isEmpty()) return;
    // Un seul nom, avec ou sans suffixe. Les points du nom de base sont conservés.
    const QDir dir(lastFolder());
    auto name = QFileInfo(description->text()).fileName();
    if (name.isEmpty()) name = defaultName;
    const auto suffix = QFileInfo(name).suffix();
    if (lutFormat(suffix)) name.chop(suffix.size() + 1);
    QStringList patterns;
    for (const auto& ext : checked) patterns << QStringLiteral("*.") + ext << QStringLiteral("*.") + ext.toLower();
    const auto filter = checked.join(QStringLiteral(", ")) + QStringLiteral(" (") + patterns.join(QLatin1Char(' ')) + QLatin1Char(')');
    const auto file = QFileDialog::getSaveFileName(this, dlg.windowTitle(), dir.filePath(name + QLatin1Char('.') + checked.first()),
                                                   filter, nullptr, QFileDialog::DontConfirmOverwrite);
    if (file.isEmpty()) return;
    const auto selectedSuffix = QFileInfo(file).suffix().toUpper();
    const auto base = lutFormat(selectedSuffix) ? file.chopped(selectedSuffix.size() + 1) : file;
    QStringList files, existing;
    for (const auto& ext : checked) {
        const auto target = ext == selectedSuffix ? file : base + QLatin1Char('.') + ext;
        files << target;
        if (QFileInfo::exists(target)) existing << QFileInfo(target).fileName();
    }
    if (!existing.isEmpty()) {
        const auto message = tr("Remplacer les fichiers existants ?\n%1").arg(existing.join(QLatin1Char('\n')));
        if (QMessageBox::question(this, dlg.windowTitle(), message, QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
    }
    if (!s || idleSession() != s) return;
    QString failed;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const bool ok = exportColorLookup(files, grid->points(), description->text(), copyright->text(), &failed, selectedScope());
    QApplication::restoreOverrideCursor();
    if (!ok) {
        QMessageBox::warning(this, tr("Imagine"), tr("Impossible d'enregistrer « %1 ».").arg(QFileInfo(failed).fileName()));
        return;
    }
    settings.setValue(QStringLiteral("lut/copyright"), copyright->text());
    settings.setValue(QStringLiteral("lut/grid"), grid->value());
    settings.setValue(QStringLiteral("lut/formats"), checked);
    settings.setValue(QStringLiteral("files/lastDir"), QFileInfo(file).absolutePath());
}

bool MainWindow::exportColorLookup(const QStringList& files, int gridPoints, const QString& description, const QString& copyright,
                                   QString* failed, img::LutScope scope)
{
    Session* s = currentSession();
    if (failed) *failed = files.value(0);
    if (!s || files.isEmpty() || !img::lutExportError(s->doc()).empty() || img::lutReadsNeighbours(s->doc(), scope)) return false;
    // Préparer tous les fichiers temporaires avant de remplacer la première destination.
    struct Output {
        img::LutExportFormat format;
        std::unique_ptr<QSaveFile> file;
    };
    std::vector<Output> outputs;
    QSet<QString> seen;
    for (const auto& path : files) {
        if (failed) *failed = path;
        const QFileInfo info(path);
        const auto format = lutFormat(info.suffix());
        const auto key = info.exists() ? info.canonicalFilePath() : info.absoluteFilePath();
        if (!format || info.isDir() || seen.contains(key)) return false;
        seen.insert(key);
        auto file = std::make_unique<QSaveFile>(path);
        if (!file->open(QIODevice::WriteOnly)) return false;
        outputs.push_back({*format, std::move(file)});
    }
    const int n = std::clamp(gridPoints, 2, 256);
    const img::LutMetadata meta{description.toStdString(), copyright.toStdString()};
    img::LutTable table;
    int current = 0;
    try {
        for (const auto& [format, file] : outputs) {
            if (failed) *failed = file->fileName();
            // À 256 points seul le profil ICC demande une seconde grille.
            const int side = format == img::LutExportFormat::Icc ? std::min(n, 255) : n;
            if (current != side) {
                table = img::LutTable{};
                table = img::bakeLut(s->doc(), side, scope);
                current = side;
            }
            const auto write = [&](std::string_view block) {
                return file->write(block.data(), qint64(block.size())) == qint64(block.size());
            };
            if (!img::writeLut(format, table, side, meta, write)) return false;
        }
    } catch (const std::bad_alloc&) {
        return false;
    }
    for (auto& out : outputs) {
        if (failed) *failed = out.file->fileName();
        if (!out.file->commit()) return false;
        filebands::exported(out.file->fileName());
    }
    if (failed) failed->clear();
    return true;
}

// ---------------------------------------------------------------- Fusion HDR Pro

bool MainWindow::loadHdrSources(const QStringList& paths, std::vector<HdrSourceImage>& out, QString& error)
{
    out.clear();
    if (paths.size() < 2) {
        error = tr("La fusion HDR Pro demande au moins deux expositions.");
        return false;
    }
    for (const QString& path : paths) {
        img::Document doc;
        QString why;
        if (!readDocument(path, doc, {}, &why)) {
            if (readStopped_) error.clear();
            else error = tr("« %1 » n'a pas pu être lu :\n%2").arg(QFileInfo(path).fileName(), why);
            return false;
        }
        HdrSourceImage s;
        s.path = path;
        s.name = QFileInfo(path).fileName();
        s.width = doc.width();
        s.height = doc.height();
        // Valeurs RVBA droites de l'image fusionnée, telles que dans le document (lumière linéaire en 32 bits)
        const img::Rect b = doc.bounds();
        s.px.resize(static_cast<size_t>(b.w) * b.h);
        if (doc.color.format.plainRgb8()) {
            std::vector<uint8_t> buf(s.px.size() * 4);
            doc.composite(b, buf.data(), static_cast<std::ptrdiff_t>(b.w) * 4);
            for (size_t i = 0; i < s.px.size(); ++i) {
                const float a = buf[i * 4 + 3] / 255.f;
                for (int c = 0; c < 3; ++c) s.px[i][c] = a > 0 ? std::min(buf[i * 4 + c] / 255.f / a, 1.f) : 0;
                s.px[i][3] = a;
            }
        } else {
            doc.compositeNative(b, reinterpret_cast<float*>(s.px.data()));
        }
        QFile f(path);
        if (f.open(QIODevice::ReadOnly)) {
            const QByteArray bytes = f.readAll();
            const img::CameraInfo info = img::readCameraInfo(reinterpret_cast<const uint8_t*>(bytes.constData()), static_cast<size_t>(bytes.size()));
            if (const double factor = info.exposureFactor(); factor > 0 && std::isfinite(factor)) s.exifEv = std::log2(factor);
        }
        // Aperçu (au plus 220 points de côté) et luminosité moyenne, pour Définir l'IL manuellement
        const bool linear = img::linearLight(doc.color.format);
        const int side = 220;
        const double scale = std::min(1.0, side / static_cast<double>(std::max({b.w, b.h, 1})));
        const int pw = std::max(1, static_cast<int>(std::lround(b.w * scale))), ph = std::max(1, static_cast<int>(std::lround(b.h * scale)));
        s.preview = QImage(pw, ph, QImage::Format_RGBA8888);
        double sum = 0;
        for (int y = 0; y < ph; ++y)
            for (int x = 0; x < pw; ++x) {
                const auto& q = s.px[static_cast<size_t>(std::min(y * b.h / ph, b.h - 1)) * b.w + std::min(x * b.w / pw, b.w - 1)];
                const auto clip = [](float v) { return std::isfinite(v) ? std::clamp(v, 0.f, 1.f) : 0.f; };
                const float r = clip(q[0]), g = clip(q[1]), bl = clip(q[2]);
                sum += 0.2126 * r + 0.7152 * g + 0.0722 * bl;
                const auto shown = [&](float v) { return static_cast<int>(std::lround((linear ? img::linearToSrgb(v) : v) * 255)); };
                s.preview.setPixelColor(x, y, QColor(shown(r), shown(g), shown(bl), static_cast<int>(std::lround(clip(q[3]) * 255))));
            }
        s.brightness = sum / (static_cast<double>(pw) * ph);
        out.push_back(std::move(s));
    }
    for (const HdrSourceImage& s : out)
        if (s.width != out[0].width || s.height != out[0].height) {
            error = tr("Les images à fusionner doivent avoir la même taille");
            return false;
        }
    return true;
}

CanvasWidget* MainWindow::mergeToHdr(std::vector<HdrSourceImage> sources, bool align, const std::optional<std::vector<double>>& manual,
                                     const mergehdr::Settings& initial, QString& error, bool interactive)
{
    namespace hdr = img::hdr;
    if (sources.size() < 2) {
        error = tr("La fusion HDR Pro demande au moins deux expositions.");
        return nullptr;
    }
    const int w = sources[0].width, h = sources[0].height;
    std::vector<const std::vector<hdr::Px>*> refs;
    for (const auto& s : sources) refs.push_back(&s.px);
    // Expositions : données, sinon l'EXIF de toutes les sources, sinon estimées sur les pixels
    std::vector<double> exposures;
    if (manual) {
        if (manual->size() != sources.size()) {
            error = tr("Il faut un IL par image.");
            return nullptr;
        }
        for (double ev : *manual) exposures.push_back(std::pow(2.0, ev));
    } else if (std::ranges::all_of(sources, [](const auto& s) { return s.exifEv.has_value(); })) {
        for (const auto& s : sources) exposures.push_back(std::pow(2.0, *s.exifEv));
    } else {
        exposures = hdr::estimateExposures(refs);
    }
    if (std::ranges::any_of(exposures, [](double e) { return !(std::isfinite(e) && e > 0); })) {
        error = tr("Les expositions doivent être positives.");
        return nullptr;
    }
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const auto restoreCursor = qScopeGuard([] { QApplication::restoreOverrideCursor(); });
    // Alignement (bitmaps à seuil médian de Ward) sur l'exposition du milieu, d'après une copie grise réduite
    std::vector<size_t> order(sources.size());
    std::iota(order.begin(), order.end(), 0);
    std::ranges::stable_sort(order, [&](size_t a, size_t b) { return exposures[a] < exposures[b]; });
    const size_t mid = order[order.size() / 2];
    if (align) {
        const int k = std::max(1, (std::max(w, h) + 1535) / 1536);
        const int sw = (w + k - 1) / k, sh = (h + k - 1) / k;
        const auto grey = [&](const std::vector<hdr::Px>& im) {
            std::vector<float> g(static_cast<size_t>(sw) * sh), c(g.size());
            for (size_t i = 0; i < im.size(); ++i) {
                const size_t j = static_cast<size_t>(static_cast<int>(i / w) / k) * sw + static_cast<int>(i % w) / k;
                g[j] += (54 * im[i][0] + 183 * im[i][1] + 19 * im[i][2]) / 256;
                c[j] += 1;
            }
            for (size_t j = 0; j < g.size(); ++j) g[j] /= std::max(c[j], 1.f);
            return g;
        };
        const std::vector<float> ref = grey(sources[mid].px);
        for (size_t i = 0; i < sources.size(); ++i) {
            if (i == mid) continue;
            const auto [dx, dy] = hdr::mtbOffset(sw, sh, ref, grey(sources[i].px), 5);
            if (dx != 0 || dy != 0) sources[i].px = hdr::shift(sources[i].px, w, h, dx * k, dy * k);
        }
    }
    auto settings = initial;
    if (interactive) {
        mergehdr::Preview preview(w, h, refs, exposures);
        QApplication::restoreOverrideCursor();
        MergeHdrSettingsDialog dlg(this, settings, &preview);
        const int result = dlg.exec();
        QApplication::setOverrideCursor(Qt::WaitCursor);
        if (result != QDialog::Accepted) {
            error.clear();
            return nullptr;
        }
        settings = dlg.settings();
        settings.save();
    }
    hdr::MergeOptions options;
    options.exposures = exposures;
    options.removeGhosts = settings.removeGhosts;
    hdr::Merged merged = hdr::merge(w, h, refs, options);
    std::vector<hdr::Px>& px = merged.px;
    img::SampleType depth = img::SampleType::F32;
    if (settings.mode != 32) {
        hdr::toneMap(px, w, h, settings.tone);
        depth = settings.mode == 8 ? img::SampleType::U8 : img::SampleType::U16;
    }
    // Le résultat est opaque : un vrai arrière-plan
    img::FlatImage flat;
    if (!flat.allocate(w, h, {img::ColorMode::Rgb, depth})) {
        error = tr("Image trop grande.");
        return nullptr;
    }
    for (size_t i = 0; i < flat.pixels(); ++i) {
        for (int c = 0; c < 3; ++c) img::writeSample(flat.at(i), depth, c, depth == img::SampleType::F32 ? px[i][c] : std::clamp(px[i][c], 0.f, 1.f));
        img::writeSample(flat.at(i), depth, 3, 1.f);
    }
    if (depth == img::SampleType::F32) {
        flat.icc = img::IccProfile::builtin("linear-srgb")->bytes();
    } else {
        // Le profil de la première source
        img::Document first;
        if (readDocument(sources[0].path, first) && first.color.profile && first.color.format.mode == img::ColorMode::Rgb) flat.icc = first.color.profile->bytes();
    }
    const std::string background = tr("Arrière-plan").toStdString();
    img::Document doc = img::documentFromFlat(flat, background, background);
    auto* session = new Session(std::move(doc), tr("Fusion HDR Pro"));
    session->setUnsaved(true); // jamais enregistré : le fermer demande de l'enregistrer (PhotoCraft #29212)
    session->setUntitledName(tr("Sans titre_HDR%1").arg(++untitledCounter_));
    return addCanvas(session);
}

void MainWindow::mergeToHdrPro()
{
    // 1. Les fichiers sources
    QStringList paths = mergeHdrPaths_;
    bool align = QSettings().value(QStringLiteral("mergeHdr/align"), true).toBool();
    const bool asks = paths.isEmpty();
    std::vector<HdrSourceImage> sources;
    QString error;
    for (;;) {
        HdrSourcesDialog dlg(this, tabs_->count() > 0, [this] {
            // Seulement les documents enregistrés et inchangés depuis
            QStringList saved;
            bool skipped = false;
            for (int t = 0; t < tabs_->count(); ++t)
                if (auto* c = canvasAt(t)) {
                    if (c->session()->path().isEmpty() || c->session()->isModified()) skipped = true;
                    else saved << c->session()->path();
                }
            return std::pair{saved, skipped};
        });
        if (asks) {
            dlg.addFiles(paths);
            if (dlg.exec() != QDialog::Accepted) return;
            paths = dlg.files();
            align = dlg.align();
        }
        QApplication::setOverrideCursor(Qt::WaitCursor);
        const bool loaded = loadHdrSources(paths, sources, error);
        QApplication::restoreOverrideCursor();
        if (loaded) break;
        if (error.isEmpty()) return; // Annuler
        QMessageBox::warning(this, tr("Fusion HDR Pro"), error);
        // Toutes lues, mais de tailles différentes : la boîte revient avec la même liste (PhotoCraft #22453)
        if (!asks || sources.size() != static_cast<size_t>(paths.size())) return;
    }
    // 2. Une source sans données d'exposition : Définir l'IL manuellement
    std::optional<std::vector<double>> evs = mergeHdrEvs_;
    if (!evs && !std::ranges::all_of(sources, [](const auto& s) { return s.exifEv.has_value(); })) {
        std::vector<HdrManualEvDialog::Source> shown;
        for (const auto& s : sources) shown.push_back({s.name, s.preview, s.brightness});
        HdrManualEvDialog dlg(this, std::move(shown));
        if (dlg.exec() != QDialog::Accepted) return;
        evs = dlg.evs();
    }
    // 3. L'aperçu et le document final utilisent les mêmes expositions et le même alignement.
    const auto settings = mergehdr::Settings::load();
    CanvasWidget* made = mergeToHdr(std::move(sources), align, evs, settings, error, mergeHdrPaths_.isEmpty());
    if (!made && !error.isEmpty()) QMessageBox::warning(this, tr("Fusion HDR Pro"), error);
}
