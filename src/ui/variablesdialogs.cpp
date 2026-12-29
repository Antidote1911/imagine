#include "variablesdialogs.h"

#include "session.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QEvent>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QSettings>
#include <QStackedWidget>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace {

using img::VarKind;

QString qs(const std::string& s) { return QString::fromStdString(s); }
std::string ss(const QString& s) { return s.toStdString(); }

// Les calques qu'une variable peut piloter : texte pour Remplacement de texte, pixels ou objet dynamique pour
// Remplacement des pixels, tous pour la visibilité
bool allows(const img::Layer& l, VarKind k)
{
    switch (k) {
    case VarKind::Visibility: return true;
    case VarKind::Text: return l.text != nullptr;
    case VarKind::Pixels: return l.smart != nullptr || (l.hasPixels() && !l.text && !l.shape && !l.frame);
    }
    return false;
}

int layerIndex(const img::Document& doc, uint64_t uid)
{
    for (int i = 0; i < doc.layerCount(); ++i)
        if (doc.layer(i).uid == uid) return i;
    return -1;
}

QToolButton* arrow(Qt::ArrowType a, const QString& name, const QString& tip)
{
    auto* b = new QToolButton;
    b->setArrowType(a);
    b->setObjectName(name);
    b->setToolTip(tip);
    b->setAutoRaise(true);
    return b;
}

// Aide des méthodes : une photo de 88 × 44 dans le calque de 48 × 36, au milieu d'une vue de 96 × 52 (PhotoCraft)
QPixmap methodPicture(img::PixelMethod method, qreal ratio, const QPalette& colors)
{
    QPixmap out(QSizeF(QSizeF(96, 52) * ratio).toSize());
    out.setDevicePixelRatio(ratio);
    out.fill(Qt::transparent);
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF layer(24, 8, 48, 36);
    QSizeF size(88, 44);
    if (method == img::PixelMethod::Fit) size *= std::min(layer.width() / size.width(), layer.height() / size.height());
    else if (method == img::PixelMethod::Fill) size *= std::max(layer.width() / size.width(), layer.height() / size.height());
    else if (method == img::PixelMethod::Conform) size = layer.size();
    QRectF r(QPointF(), size);
    r.moveCenter(layer.center());
    p.fillRect(r, QColor(150, 190, 225));
    p.save();
    p.setClipRect(r);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(250, 215, 90));
    p.drawEllipse(QPointF(r.x() + r.width() * 0.65, r.y() + r.height() * 0.28), r.width() * 0.08, r.height() * 0.16);
    p.setBrush(QColor(95, 125, 85));
    const auto at = [&r](double x, double y) { return QPointF(r.x() + r.width() * x, r.y() + r.height() * y); };
    p.drawPolygon(QPolygonF{at(0, 1), at(0, 0.75), at(0.3, 0.4), at(0.5, 0.7), at(0.7, 0.5), at(1, 0.8), at(1, 1)});
    p.restore();
    p.setPen(QPen(colors.color(QPalette::Highlight), 1.5));
    p.setBrush(Qt::NoBrush);
    p.drawRect(layer);
    return out;
}

} // namespace

// ------------------------------------------------------------------------------------------------------ Variables

QString VariablesDialog::tr(const char* text) { return QCoreApplication::translate("VariablesDialog", text); }

VariablesDialog::VariablesDialog(QWidget* parent, Session* session, Page page, std::function<bool(int)> apply)
    : QDialog(parent), session_(session), apply_(std::move(apply))
{
    setObjectName(QStringLiteral("variablesDialog"));
    setWindowTitle(tr("Variables"));
    state_ = session_->doc().variables;
    {
        // Les variables dont le calque n'existe plus restent dehors, avec leurs valeurs (PhotoCraft #26707)
        std::vector<std::string> gone;
        std::erase_if(state_.defs, [&](const img::VariableDef& d) {
            if (layerIndex(session_->doc(), d.layer) >= 0) return false;
            gone.push_back(d.name);
            return true;
        });
        img::dropValues(state_, gone);
    }
    cur_ = std::clamp(state_.active, 0, std::max(0, static_cast<int>(state_.dataSets.size()) - 1));
    const img::Document& doc = session_->doc();
    layer_ = doc.activeLayer() ? doc.active() : doc.layerCount() - 1;

    auto* outer = new QHBoxLayout(this);
    auto* main = new QVBoxLayout;
    pageCombo_ = new QComboBox;
    pageCombo_->setObjectName(QStringLiteral("variablesPage"));
    pageCombo_->addItems({tr("Définir"), tr("Ensembles de données")});
    main->addWidget(pageCombo_, 0, Qt::AlignLeft);
    pages_ = new QStackedWidget;
    auto* define = new QWidget;
    auto* sets = new QWidget;
    buildDefine(define);
    buildDataSets(sets);
    pages_->addWidget(define);
    pages_->addWidget(sets);
    main->addWidget(pages_, 1);
    problem_ = new QLabel;
    problem_->setObjectName(QStringLiteral("variablesProblem"));
    problem_->setStyleSheet(QStringLiteral("color: #e0a030;"));
    problem_->setWordWrap(true);
    main->addWidget(problem_);
    outer->addLayout(main, 1);

    // Les boutons à droite, comme dans Photoshop
    auto* side = new QVBoxLayout;
    ok_ = new QPushButton(tr("OK"));
    ok_->setObjectName(QStringLiteral("variablesOk"));
    ok_->setDefault(true);
    auto* cancel = new QPushButton(tr("Annuler"));
    cancel->setObjectName(QStringLiteral("variablesCancel"));
    auto* prev = new QPushButton(tr("Précédent"));
    prev->setObjectName(QStringLiteral("variablesPrevious"));
    auto* next = new QPushButton(tr("Suivant"));
    next->setObjectName(QStringLiteral("variablesNext"));
    connect(ok_, &QPushButton::clicked, this, &QDialog::accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(prev, &QPushButton::clicked, this, [this] { setPage(Page::Define); });
    connect(next, &QPushButton::clicked, this, [this] { setPage(Page::DataSets); });
    for (QPushButton* b : {ok_, cancel}) side->addWidget(b);
    side->addSpacing(12);
    for (QPushButton* b : {prev, next}) {
        b->setAutoDefault(false);
        side->addWidget(b);
    }
    side->addStretch();
    outer->addLayout(side);
    connect(pageCombo_, &QComboBox::currentIndexChanged, this, [this](int i) {
        pages_->setCurrentIndex(i);
        if (i == 1) refreshDataSets();
        else refreshDefine();
    });
    setPage(page);
    refreshDefine();
    refreshDataSets();
}

VariablesDialog::Page VariablesDialog::page() const { return pages_->currentIndex() == 0 ? Page::Define : Page::DataSets; }

void VariablesDialog::setPage(Page p) { pageCombo_->setCurrentIndex(p == Page::Define ? 0 : 1); }

void VariablesDialog::buildDefine(QWidget* page)
{
    auto* l = new QVBoxLayout(page);
    auto* top = new QHBoxLayout;
    top->addWidget(new QLabel(tr("Calque :")));
    layerCombo_ = new QComboBox;
    layerCombo_->setObjectName(QStringLiteral("variablesLayer"));
    layerCombo_->setMinimumWidth(220);
    const img::Document& doc = session_->doc();
    for (int i = doc.layerCount() - 1; i >= 0; --i) layerCombo_->addItem(QString(doc.layer(i).depth * 2, QLatin1Char(' ')) + qs(doc.layer(i).name), i);
    connect(layerCombo_, &QComboBox::currentIndexChanged, this, [this](int row) {
        if (!syncing_ && row >= 0) selectLayer(layerCombo_->itemData(row).toInt());
    });
    top->addWidget(layerCombo_, 1);
    auto* up = arrow(Qt::LeftArrow, QStringLiteral("variablesLayerPrevious"), tr("Calque précédent"));
    auto* down = arrow(Qt::RightArrow, QStringLiteral("variablesLayerNext"), tr("Calque suivant"));
    connect(up, &QToolButton::clicked, this, [this] { layerCombo_->setCurrentIndex(std::max(0, layerCombo_->currentIndex() - 1)); });
    connect(down, &QToolButton::clicked, this, [this] { layerCombo_->setCurrentIndex(std::min(layerCombo_->count() - 1, layerCombo_->currentIndex() + 1)); });
    top->addWidget(up);
    top->addWidget(down);
    l->addLayout(top);

    auto* box = new QGroupBox(tr("Type de variable"));
    auto* g = new QVBoxLayout(box);
    const char* titles[3] = {QT_TRANSLATE_NOOP("VariablesDialog", "Visibilité"), QT_TRANSLATE_NOOP("VariablesDialog", "Remplacement de texte"),
                             QT_TRANSLATE_NOOP("VariablesDialog", "Remplacement des pixels")};
    const char* names[3] = {"Visibility", "Text", "Pixels"};
    for (int k = 0; k < 3; ++k) {
        kindRow_[k] = new QWidget;
        auto* row = new QHBoxLayout(kindRow_[k]);
        row->setContentsMargins(0, 0, 0, 0);
        kindBox_[k] = new QCheckBox(tr(titles[k]));
        kindBox_[k]->setMinimumWidth(220); // les champs Nom alignés d'une ligne à l'autre
        kindBox_[k]->setObjectName(QStringLiteral("variables%1").arg(QLatin1String(names[k])));
        kindName_[k] = new QLineEdit;
        kindName_[k]->setObjectName(QStringLiteral("variables%1Name").arg(QLatin1String(names[k])));
        const auto kind = static_cast<VarKind>(k);
        connect(kindBox_[k], &QCheckBox::toggled, this, [this, kind](bool on) {
            if (!syncing_) setKind(kind, on);
        });
        connect(kindName_[k], &QLineEdit::textEdited, this, [this, kind](const QString& t) { setName(kind, t); });
        row->addWidget(kindBox_[k]);
        row->addWidget(new QLabel(tr("Nom :")));
        row->addWidget(kindName_[k], 1);
        g->addWidget(kindRow_[k]);
    }
    // Remplacement des pixels : méthode, alignement, écrêtage
    pixelOptions_ = new QWidget;
    auto* po = new QGridLayout(pixelOptions_);
    po->setContentsMargins(24, 0, 0, 0);
    po->setColumnStretch(2, 1);
    po->addWidget(new QLabel(tr("Méthode :")), 0, 0);
    method_ = new QComboBox;
    method_->setObjectName(QStringLiteral("variablesMethod"));
    // Ordre de PhotoCraft : Adapter, Remplir, Conformer, Tel quel
    method_->addItem(tr("Adapter"), static_cast<int>(img::PixelMethod::Fit));
    method_->addItem(tr("Remplir"), static_cast<int>(img::PixelMethod::Fill));
    method_->addItem(tr("Conformer"), static_cast<int>(img::PixelMethod::Conform));
    method_->addItem(tr("Tel quel"), static_cast<int>(img::PixelMethod::AsIs));
    connect(method_, &QComboBox::currentIndexChanged, this, [this](int i) {
        if (img::VariableDef* d = defOf(VarKind::Pixels); d && !syncing_ && i >= 0) d->method = static_cast<img::PixelMethod>(method_->itemData(i).toInt());
    });
    po->addWidget(method_, 0, 1, Qt::AlignLeft);
    po->addWidget(new QLabel(tr("Alignement :")), 1, 0, Qt::AlignTop);
    auto* grid = new QWidget;
    auto* gl = new QGridLayout(grid);
    gl->setSpacing(0);
    gl->setContentsMargins(0, 0, 0, 0);
    align_ = new QButtonGroup(this);
    for (int a = 0; a < 9; ++a) {
        auto* r = new QRadioButton;
        r->setObjectName(QStringLiteral("variablesAlign%1").arg(a));
        align_->addButton(r, a);
        gl->addWidget(r, a / 3, a % 3);
    }
    connect(align_, &QButtonGroup::idClicked, this, [this](int a) {
        if (img::VariableDef* d = defOf(VarKind::Pixels)) d->align = static_cast<uint8_t>(a);
    });
    po->addWidget(grid, 1, 1, Qt::AlignLeft);
    clip_ = new QCheckBox(tr("Écrêter à la boîte englobante"));
    clip_->setObjectName(QStringLiteral("variablesClip"));
    connect(clip_, &QCheckBox::toggled, this, [this](bool on) {
        if (img::VariableDef* d = defOf(VarKind::Pixels); d && !syncing_) d->clip = on;
    });
    po->addWidget(clip_, 2, 0, 1, 2);
    g->addWidget(pixelOptions_);
    l->addWidget(box);
    // Description : ce que survole le pointeur, avec un dessin pour les méthodes
    auto* about = new QGroupBox(tr("Description"));
    auto* al = new QHBoxLayout(about);
    helpPicture_ = new QLabel;
    helpPicture_->setObjectName(QStringLiteral("variablesHelpPicture"));
    help_ = new QLabel;
    help_->setObjectName(QStringLiteral("variablesHelp"));
    help_->setWordWrap(true);
    help_->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    help_->setMinimumHeight(56);
    al->addWidget(helpPicture_, 0, Qt::AlignTop);
    al->addWidget(help_, 1);
    l->addWidget(about);
    helps_ = {{layerCombo_, tr("Calque : le calque que pilotent les variables ci-dessous.")},
              {kindBox_[0], tr("Visibilité : affiche ou masque le calque pour chaque ensemble de données.")},
              {kindBox_[1], tr("Remplacement de texte : change le texte du calque pour chaque ensemble de données.")},
              {kindBox_[2], tr("Remplacement des pixels : remplace les pixels du calque par ceux d'un fichier image pour chaque ensemble de données.")}};
    for (QLineEdit* e : kindName_) helps_.insert(e, tr("Nom : le nom de la variable, celui de sa colonne dans un fichier importé."));
    helps_.insert(method_, QString());
    for (auto it = helps_.cbegin(); it != helps_.cend(); ++it) it.key()->installEventFilter(this);
    connect(method_, &QComboBox::highlighted, this, [this](int i) { describe({}, method_->itemData(i).toInt()); });
    connect(method_, &QComboBox::activated, this, [this](int i) { describe({}, method_->itemData(i).toInt()); });
    describe({});
    l->addStretch();
}

void VariablesDialog::buildDataSets(QWidget* page)
{
    auto* l = new QVBoxLayout(page);
    noVariables_ = new QLabel(tr("Définissez d'abord au moins une variable."));
    noVariables_->setObjectName(QStringLiteral("variablesNoVariables"));
    l->addWidget(noVariables_);
    setsPane_ = new QWidget;
    auto* p = new QVBoxLayout(setsPane_);
    p->setContentsMargins(0, 0, 0, 0);
    auto* top = new QHBoxLayout;
    top->addWidget(new QLabel(tr("Ensemble de données :")));
    setCombo_ = new QComboBox;
    setCombo_->setObjectName(QStringLiteral("variablesSet"));
    setCombo_->setMinimumWidth(180);
    connect(setCombo_, &QComboBox::currentIndexChanged, this, [this](int i) {
        if (!syncing_ && i >= 0) showSet(i);
    });
    top->addWidget(setCombo_, 1);
    auto* prev = arrow(Qt::LeftArrow, QStringLiteral("variablesSetPrevious"), tr("Ensemble de données précédent"));
    auto* next = arrow(Qt::RightArrow, QStringLiteral("variablesSetNext"), tr("Ensemble de données suivant"));
    connect(prev, &QToolButton::clicked, this, [this] { showSet(std::max(0, cur_ - 1)); });
    connect(next, &QToolButton::clicked, this, [this] { showSet(std::min(static_cast<int>(state_.dataSets.size()) - 1, cur_ + 1)); });
    top->addWidget(prev);
    top->addWidget(next);
    auto* add = new QPushButton(tr("Nouveau"));
    add->setObjectName(QStringLiteral("variablesSetNew"));
    add->setToolTip(tr("Créer un ensemble de données d'après les valeurs actuelles du document"));
    add->setAutoDefault(false);
    connect(add, &QPushButton::clicked, this, [this] { newSet(); });
    setDelete_ = new QPushButton(tr("Supprimer"));
    setDelete_->setObjectName(QStringLiteral("variablesSetDelete"));
    setDelete_->setAutoDefault(false);
    connect(setDelete_, &QPushButton::clicked, this, [this] { deleteSet(); });
    top->addWidget(add);
    top->addWidget(setDelete_);
    p->addLayout(top);
    auto* form = new QFormLayout;
    setName_ = new QLineEdit;
    setName_->setObjectName(QStringLiteral("variablesSetName"));
    connect(setName_, &QLineEdit::textEdited, this, [this](const QString& t) { setSetName(t); });
    form->addRow(tr("Nom :"), setName_);
    p->addLayout(form);

    auto* box = new QGroupBox(tr("Variables"));
    auto* b = new QVBoxLayout(box);
    auto* vf = new QFormLayout;
    valueVar_ = new QComboBox;
    valueVar_->setObjectName(QStringLiteral("variablesValueName"));
    connect(valueVar_, &QComboBox::currentIndexChanged, this, [this](int i) {
        if (syncing_) return;
        if (i >= 0 && i < static_cast<int>(state_.defs.size())) chosen_ = {state_.defs[static_cast<size_t>(i)].layer, state_.defs[static_cast<size_t>(i)].kind};
        refreshDataSets();
    });
    vf->addRow(tr("Nom :"), valueVar_);
    valueEdit_ = new QStackedWidget;
    auto* vis = new QWidget;
    {
        auto* h = new QHBoxLayout(vis);
        h->setContentsMargins(0, 0, 0, 0);
        visible_ = new QRadioButton(tr("Visible"));
        visible_->setObjectName(QStringLiteral("variablesValueVisible"));
        invisible_ = new QRadioButton(tr("Invisible"));
        invisible_->setObjectName(QStringLiteral("variablesValueInvisible"));
        connect(visible_, &QRadioButton::toggled, this, [this](bool on) {
            if (!syncing_) setValue(valueVar_->currentText(), on);
        });
        h->addWidget(visible_);
        h->addWidget(invisible_);
        h->addStretch();
    }
    auto* text = new QWidget;
    {
        auto* h = new QHBoxLayout(text);
        h->setContentsMargins(0, 0, 0, 0);
        valueText_ = new QLineEdit;
        valueText_->setObjectName(QStringLiteral("variablesValueText"));
        connect(valueText_, &QLineEdit::textEdited, this, [this](const QString& t) { setValue(valueVar_->currentText(), t); });
        h->addWidget(valueText_);
    }
    auto* pixels = new QWidget;
    {
        auto* h = new QHBoxLayout(pixels);
        h->setContentsMargins(0, 0, 0, 0);
        valuePath_ = new QLineEdit;
        valuePath_->setObjectName(QStringLiteral("variablesValuePath"));
        connect(valuePath_, &QLineEdit::textEdited, this, [this](const QString& t) { setValue(valueVar_->currentText(), t); });
        auto* pick = new QPushButton(tr("Sélectionner un fichier…"));
        pick->setObjectName(QStringLiteral("variablesValueFile"));
        pick->setAutoDefault(false);
        connect(pick, &QPushButton::clicked, this, [this] {
            const QString f = QFileDialog::getOpenFileName(this, tr("Sélectionner un fichier"), QFileInfo(valuePath_->text()).absolutePath());
            if (f.isEmpty()) return;
            valuePath_->setText(f);
            setValue(valueVar_->currentText(), f);
        });
        h->addWidget(valuePath_, 1);
        h->addWidget(pick);
    }
    valueEdit_->addWidget(vis);
    valueEdit_->addWidget(text);
    valueEdit_->addWidget(pixels);
    vf->addRow(tr("Valeur :"), valueEdit_);
    b->addLayout(vf);
    table_ = new QTreeWidget;
    table_->setObjectName(QStringLiteral("variablesTable"));
    table_->setHeaderLabels({tr("Nom"), tr("Valeur"), tr("Calque")});
    table_->setRootIsDecorated(false);
    table_->setMinimumHeight(140);
    // Triée par nom, puis par la colonne cliquée ; une saisie ne déplace pas la ligne
    table_->header()->setSectionsClickable(true);
    table_->header()->setSortIndicator(0, Qt::AscendingOrder);
    table_->header()->setSortIndicatorShown(true);
    connect(table_->header(), &QHeaderView::sortIndicatorChanged, this, [this](int column, Qt::SortOrder order) { table_->sortItems(column, order); });
    connect(table_, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* it) {
        if (!syncing_ && it) valueVar_->setCurrentIndex(it->data(0, Qt::UserRole).toInt());
    });
    b->addWidget(table_, 1);
    p->addWidget(box, 1);
    auto* applyRow = new QHBoxLayout;
    applyRow->addStretch();
    auto* applyBtn = new QPushButton(tr("Appliquer"));
    applyBtn->setObjectName(QStringLiteral("variablesApply"));
    applyBtn->setAutoDefault(false);
    applyBtn->setToolTip(tr("Garder les variables et appliquer cet ensemble de données au document"));
    connect(applyBtn, &QPushButton::clicked, this, [this] { applyShown(); });
    applyRow->addWidget(applyBtn);
    p->addLayout(applyRow);
    l->addWidget(setsPane_, 1);
}

void VariablesDialog::describe(const QString& text, int method)
{
    QString shown = text;
    switch (method) {
    case int(img::PixelMethod::Fit): shown = tr("Adapter : met toute l'image à l'échelle dans le calque sans changer ses proportions."); break;
    case int(img::PixelMethod::Fill): shown = tr("Remplir : met l'image à l'échelle en gardant ses proportions pour couvrir le calque. Des pixels peuvent dépasser de ses bords."); break;
    case int(img::PixelMethod::AsIs): shown = tr("Tel quel : garde la taille d'origine de l'image, même si elle dépasse du calque."); break;
    case int(img::PixelMethod::Conform): shown = tr("Conformer : étire l'image à la largeur et à la hauteur exactes du calque."); break;
    default: break;
    }
    if (shown.isEmpty()) shown = tr("Avec les variables, chaque ensemble de données commande la visibilité, le texte ou les pixels de remplacement d'un calque.");
    help_->setText(shown);
    helpPicture_->setVisible(method >= 0);
    if (method >= 0) helpPicture_->setPixmap(methodPicture(static_cast<img::PixelMethod>(method), devicePixelRatioF(), palette()));
}

bool VariablesDialog::eventFilter(QObject* o, QEvent* e)
{
    if (e->type() == QEvent::Enter && helps_.contains(o)) describe(helps_.value(o), o == method_ ? method_->currentData().toInt() : -1);
    else if (e->type() == QEvent::Leave && helps_.contains(o)) describe({});
    return QDialog::eventFilter(o, e);
}

img::VariableDef* VariablesDialog::defOf(VarKind kind)
{
    if (layer_ < 0 || layer_ >= session_->doc().layerCount()) return nullptr;
    const uint64_t uid = session_->doc().layer(layer_).uid;
    for (img::VariableDef& d : state_.defs)
        if (d.layer == uid && d.kind == kind) return &d;
    return nullptr;
}

QString VariablesDialog::freshName() const
{
    for (int n = static_cast<int>(state_.defs.size()) + 1;; ++n) {
        const std::string name = "var" + std::to_string(n);
        if (!state_.def(name)) return qs(name);
    }
}

void VariablesDialog::selectLayer(int index)
{
    layer_ = index;
    refreshDefine();
}

void VariablesDialog::setKind(VarKind kind, bool on)
{
    if (layer_ < 0) return;
    const img::Layer& l = session_->doc().layer(layer_);
    if (!allows(l, kind)) return;
    img::VariableDef* d = defOf(kind);
    if (on && !d) {
        img::VariableDef nd;
        nd.name = ss(freshName());
        nd.layer = l.uid;
        nd.kind = kind;
        state_.defs.push_back(nd);
    } else if (!on && d) {
        const std::string name = d->name;
        if (chosen_ == std::pair{d->layer, d->kind}) chosen_.reset();
        std::erase_if(state_.defs, [&](const img::VariableDef& x) { return &x == d; });
        for (img::DataSet& set : state_.dataSets) std::erase_if(set.values, [&](const img::DataValue& v) { return v.variable == name; });
    }
    refreshDefine();
}

void VariablesDialog::setName(VarKind kind, const QString& name)
{
    img::VariableDef* d = defOf(kind);
    if (!d) return;
    const std::string before = d->name, after = ss(name);
    d->name = after;
    // Les valeurs des ensembles suivent leur variable
    for (img::DataSet& set : state_.dataSets)
        for (img::DataValue& v : set.values)
            if (v.variable == before) v.variable = after;
    problem_->setText(problem());
    ok_->setEnabled(problem().isEmpty());
}

QString VariablesDialog::problem() const
{
    for (size_t i = 0; i < state_.defs.size(); ++i) {
        if (state_.defs[i].name.empty()) return tr("Un nom de variable ne peut pas être vide.");
        for (size_t j = 0; j < i; ++j)
            if (state_.defs[j].name == state_.defs[i].name) return tr("Le nom de variable « %1 » est déjà utilisé.").arg(qs(state_.defs[i].name));
    }
    for (size_t i = 0; i < state_.dataSets.size(); ++i) {
        if (state_.dataSets[i].name.empty()) return tr("Un nom d'ensemble de données ne peut pas être vide.");
        for (size_t j = 0; j < i; ++j)
            if (state_.dataSets[j].name == state_.dataSets[i].name) return tr("Le nom d'ensemble de données « %1 » est déjà utilisé.").arg(qs(state_.dataSets[i].name));
    }
    return {};
}

void VariablesDialog::refreshDefine()
{
    syncing_ = true;
    const img::Document& doc = session_->doc();
    for (int row = 0; row < layerCombo_->count(); ++row)
        if (layerCombo_->itemData(row).toInt() == layer_) layerCombo_->setCurrentIndex(row);
    const bool has = layer_ >= 0 && layer_ < doc.layerCount();
    for (int k = 0; k < 3; ++k) {
        const auto kind = static_cast<VarKind>(k);
        const bool shown = has && allows(doc.layer(layer_), kind);
        kindRow_[k]->setVisible(shown);
        const img::VariableDef* d = defOf(kind);
        kindBox_[k]->setChecked(d != nullptr);
        kindName_[k]->setEnabled(d != nullptr);
        kindName_[k]->setText(d ? qs(d->name) : QString());
    }
    const img::VariableDef* px = defOf(VarKind::Pixels);
    pixelOptions_->setVisible(has && allows(doc.layer(layer_), VarKind::Pixels));
    pixelOptions_->setEnabled(px != nullptr);
    if (px) {
        method_->setCurrentIndex(method_->findData(static_cast<int>(px->method)));
        align_->button(px->align)->setChecked(true);
        clip_->setChecked(px->clip);
    } else {
        method_->setCurrentIndex(0);
        align_->button(4)->setChecked(true);
        clip_->setChecked(false);
    }
    syncing_ = false;
    problem_->setText(problem());
    ok_->setEnabled(problem().isEmpty());
}

void VariablesDialog::fillValues()
{
    // Chaque ensemble a une valeur par variable : celle du document pour une variable ajoutée depuis
    const img::Document& doc = session_->doc();
    for (img::DataSet& set : state_.dataSets) {
        std::erase_if(set.values, [&](const img::DataValue& v) { return !state_.def(v.variable); });
        for (const img::VariableDef& d : state_.defs) {
            img::DataValue* v = nullptr;
            for (img::DataValue& x : set.values)
                if (x.variable == d.name) v = &x;
            if (v && v->kind == d.kind) continue;
            img::DataValue nv;
            nv.variable = d.name;
            nv.kind = d.kind;
            const int i = layerIndex(doc, d.layer);
            if (i >= 0) {
                nv.visible = doc.layer(i).visible;
                if (d.kind == VarKind::Text && doc.layer(i).text) nv.text = doc.layer(i).text->text;
            }
            if (v) *v = nv;
            else set.values.push_back(nv);
        }
    }
}

// Une valeur dans la table : la première ligne d'un texte, le premier dossier et le nom d'un fichier (PhotoCraft)
static QString valueSummary(VarKind kind, const QString& text)
{
    if (kind != VarKind::Pixels) return text.section(QRegularExpression(QStringLiteral("[\\r\\n]")), 0, 0);
    const auto slash = [](QChar c) { return c == QLatin1Char('/') || c == QLatin1Char('\\'); };
    const auto first = std::find_if(text.begin(), text.end(), slash) - text.begin();
    const auto last = text.size() - 1 - (std::find_if(text.rbegin(), text.rend(), slash) - text.rbegin());
    return first < last ? text.left(first + 1) + QStringLiteral("...") + text.mid(last) : text;
}

void VariablesDialog::refreshDataSets()
{
    fillValues();
    syncing_ = true;
    const bool any = !state_.defs.empty();
    noVariables_->setVisible(!any);
    setsPane_->setVisible(any);
    cur_ = std::clamp(cur_, 0, std::max(0, static_cast<int>(state_.dataSets.size()) - 1));
    setCombo_->clear();
    for (const img::DataSet& s : state_.dataSets) setCombo_->addItem(qs(s.name));
    setCombo_->setCurrentIndex(state_.dataSets.empty() ? -1 : cur_);
    const img::DataSet* set = state_.dataSets.empty() ? nullptr : &state_.dataSets[static_cast<size_t>(cur_)];
    setName_->setEnabled(set);
    setName_->setText(set ? qs(set->name) : QString());
    setDelete_->setEnabled(set);
    valueVar_->clear();
    for (const img::VariableDef& d : state_.defs) valueVar_->addItem(qs(d.name));
    const img::Document& doc = session_->doc();
    table_->clear();
    // La variable choisie le reste sous un autre nom et après la suppression d'une autre ; la sienne supprimée, la première ligne
    // de la table la remplace (PhotoCraft)
    QTreeWidgetItem* row = nullptr;
    for (const img::VariableDef& d : state_.defs) {
        const img::DataValue* v = set ? set->get(d.name) : nullptr;
        QString value;
        if (v) value = d.kind == VarKind::Visibility ? (v->visible ? tr("Visible") : tr("Invisible")) : valueSummary(d.kind, qs(v->text));
        const int i = layerIndex(doc, d.layer);
        auto* it = new QTreeWidgetItem(table_, {qs(d.name), value, i >= 0 ? qs(doc.layer(i).name) : QString()});
        it->setData(0, Qt::UserRole, static_cast<int>(&d - state_.defs.data()));
        if (chosen_ == std::pair{d.layer, d.kind}) row = it;
    }
    table_->sortItems(table_->header()->sortIndicatorSection(), table_->header()->sortIndicatorOrder());
    if (!row) row = table_->topLevelItem(0);
    const img::VariableDef* chosen = row ? &state_.defs[static_cast<size_t>(row->data(0, Qt::UserRole).toInt())] : nullptr;
    if (chosen) {
        chosen_ = {chosen->layer, chosen->kind};
        table_->setCurrentItem(row);
        valueVar_->setCurrentIndex(row->data(0, Qt::UserRole).toInt());
    }
    valueEdit_->setEnabled(set && chosen);
    if (chosen) {
        valueEdit_->setCurrentIndex(static_cast<int>(chosen->kind));
        const img::DataValue* v = set ? set->get(chosen->name) : nullptr;
        visible_->setChecked(!v || v->visible);
        invisible_->setChecked(v && !v->visible);
        valueText_->setText(v ? qs(v->text) : QString());
        valuePath_->setText(v ? qs(v->text) : QString());
    }
    syncing_ = false;
    problem_->setText(problem());
    ok_->setEnabled(problem().isEmpty());
}

void VariablesDialog::showSet(int index)
{
    if (index < 0 || index >= static_cast<int>(state_.dataSets.size())) return;
    cur_ = index;
    refreshDataSets();
}

void VariablesDialog::newSet()
{
    // Un nouvel ensemble prend les valeurs actuelles du document (Photoshop)
    std::string name;
    for (size_t n = state_.dataSets.size() + 1;; ++n) {
        name = ss(tr("Ensemble de données %1").arg(n));
        if (std::none_of(state_.dataSets.begin(), state_.dataSets.end(), [&](const img::DataSet& d) { return d.name == name; })) break;
    }
    state_.dataSets.push_back({name, {}});
    cur_ = static_cast<int>(state_.dataSets.size()) - 1;
    refreshDataSets();
}

void VariablesDialog::deleteSet()
{
    if (state_.dataSets.empty()) return;
    state_.dataSets.erase(state_.dataSets.begin() + cur_);
    if (state_.active == cur_) state_.active = -1;
    else if (state_.active > cur_) --state_.active;
    refreshDataSets();
}

void VariablesDialog::setSetName(const QString& name)
{
    if (state_.dataSets.empty()) return;
    state_.dataSets[static_cast<size_t>(cur_)].name = ss(name);
    syncing_ = true;
    setCombo_->setItemText(cur_, name);
    syncing_ = false;
    problem_->setText(problem());
    ok_->setEnabled(problem().isEmpty());
}

void VariablesDialog::setValue(const QString& variable, bool visible)
{
    if (state_.dataSets.empty()) return;
    for (img::DataValue& v : state_.dataSets[static_cast<size_t>(cur_)].values)
        if (v.variable == ss(variable)) v.visible = visible;
    refreshDataSets();
}

void VariablesDialog::setValue(const QString& variable, const QString& text)
{
    if (state_.dataSets.empty()) return;
    for (img::DataValue& v : state_.dataSets[static_cast<size_t>(cur_)].values)
        if (v.variable == ss(variable)) v.text = ss(text);
    // La table suit sans perdre la saisie en cours
    for (int r = 0; r < table_->topLevelItemCount(); ++r)
        if (QTreeWidgetItem* it = table_->topLevelItem(r); it->text(0) == variable) {
            const img::VariableDef* d = state_.def(ss(variable));
            it->setText(1, valueSummary(d ? d->kind : VarKind::Text, text));
        }
}

void VariablesDialog::applyShown()
{
    if (!problem().isEmpty() || state_.dataSets.empty()) return;
    fillValues();
    session_->setVariables(state_);
    if (apply_ && apply_(cur_)) state_.active = cur_;
}

void VariablesDialog::accept()
{
    if (!problem().isEmpty()) return;
    fillValues();
    session_->setVariables(state_, true); // OK ajoute son état même sans changement
    QDialog::accept();
}

// ----------------------------------------------------------------------------------------- Appliquer l'ensemble

bool ApplyDataSetDialog::rememberedPreview_ = false;

QString ApplyDataSetDialog::tr(const char* text) { return QCoreApplication::translate("ApplyDataSetDialog", text); }

ApplyDataSetDialog::ApplyDataSetDialog(QWidget* parent, const QStringList& names, int selected, std::function<void(int)> preview,
                                       std::function<bool(int)> apply)
    : QDialog(parent), previewFn_(std::move(preview)), applyFn_(std::move(apply))
{
    setObjectName(QStringLiteral("applyDataSetDialog"));
    setWindowTitle(tr("Appliquer l'ensemble de données"));
    auto* outer = new QHBoxLayout(this);
    auto* left = new QVBoxLayout;
    left->addWidget(new QLabel(tr("Ensemble de données :")));
    list_ = new QListWidget;
    list_->setObjectName(QStringLiteral("applyDataSetList"));
    list_->addItems(names);
    list_->setCurrentRow(std::clamp(selected, 0, std::max(0, static_cast<int>(names.size()) - 1)));
    connect(list_, &QListWidget::currentRowChanged, this, [this] { showPreview(); });
    // Un double-clic applique la ligne
    connect(list_, &QListWidget::itemActivated, this, [this] { accept(); });
    left->addWidget(list_, 1);
    outer->addLayout(left, 1);
    auto* side = new QVBoxLayout;
    auto* applyBtn = new QPushButton(tr("Appliquer"));
    applyBtn->setObjectName(QStringLiteral("applyDataSetApply"));
    applyBtn->setDefault(true);
    auto* cancel = new QPushButton(tr("Annuler"));
    cancel->setObjectName(QStringLiteral("applyDataSetCancel"));
    connect(applyBtn, &QPushButton::clicked, this, &QDialog::accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    preview_ = new QCheckBox(tr("&Aperçu"));
    preview_->setObjectName(QStringLiteral("applyDataSetPreview"));
    preview_->setChecked(rememberedPreview_);
    connect(preview_, &QCheckBox::toggled, this, [this] { showPreview(); });
    side->addWidget(applyBtn);
    side->addWidget(cancel);
    side->addSpacing(8);
    side->addWidget(preview_);
    side->addStretch();
    outer->addLayout(side);
    resize(380, 280);
    showPreview();
}

ApplyDataSetDialog::~ApplyDataSetDialog() = default;

int ApplyDataSetDialog::selected() const { return list_->currentRow(); }
void ApplyDataSetDialog::select(int index) { list_->setCurrentRow(index); }
bool ApplyDataSetDialog::previewing() const { return preview_->isChecked(); }
void ApplyDataSetDialog::setPreview(bool on) { preview_->setChecked(on); }

void ApplyDataSetDialog::showPreview()
{
    if (previewFn_) previewFn_(preview_->isChecked() ? list_->currentRow() : -1);
}

void ApplyDataSetDialog::done(int r)
{
    if (previewFn_) previewFn_(-1); // l'aperçu est retiré avant d'appliquer : un seul état, comme sans aperçu
    if (r == QDialog::Accepted) {
        rememberedPreview_ = preview_->isChecked();
        if (applyFn_ && list_->currentRow() >= 0) applyFn_(list_->currentRow());
    } else {
        rememberedPreview_ = false; // décochée après Annuler
    }
    QDialog::done(r);
}

// -------------------------------------------------------------------------------------------------- Importer

QString ImportDataSetDialog::tr(const char* text) { return QCoreApplication::translate("ImportDataSetDialog", text); }

ImportDataSetDialog::ImportDataSetDialog(QWidget* parent) : QDialog(parent)
{
    setObjectName(QStringLiteral("importDataSetDialog"));
    setWindowTitle(tr("Importer un ensemble de données"));
    auto* main = new QVBoxLayout(this);
    auto* box = new QGroupBox(tr("Options d'importation"));
    auto* b = new QVBoxLayout(box);
    auto* fileRow = new QHBoxLayout;
    auto* pick = new QPushButton(tr("Sélectionner un fichier…"));
    pick->setObjectName(QStringLiteral("importDataSetFile"));
    pick->setAutoDefault(false);
    pathLabel_ = new QLabel;
    pathLabel_->setObjectName(QStringLiteral("importDataSetPath"));
    pathLabel_->setMinimumWidth(240);
    connect(pick, &QPushButton::clicked, this, [this] {
        const QString f = QFileDialog::getOpenFileName(this, tr("Sélectionner un fichier"), QFileInfo(path_).absolutePath(),
                                                       tr("Fichiers de texte (*.txt *.csv *.tsv);;Tous les fichiers (*)"));
        if (!f.isEmpty()) setPath(f);
    });
    fileRow->addWidget(pick);
    fileRow->addWidget(pathLabel_, 1);
    b->addLayout(fileRow);
    auto* enc = new QHBoxLayout;
    enc->addWidget(new QLabel(tr("Codage :")));
    encoding_ = new QComboBox;
    encoding_->setObjectName(QStringLiteral("importDataSetEncoding"));
    const char* names[] = {QT_TRANSLATE_NOOP("ImportDataSetDialog", "Automatique"), QT_TRANSLATE_NOOP("ImportDataSetDialog", "Occidental (ISO Latin 1)"),
                           QT_TRANSLATE_NOOP("ImportDataSetDialog", "Occidental (Mac OS Roman)"), QT_TRANSLATE_NOOP("ImportDataSetDialog", "Unicode (UTF-8)"),
                           QT_TRANSLATE_NOOP("ImportDataSetDialog", "Unicode (UTF-16)"), QT_TRANSLATE_NOOP("ImportDataSetDialog", "Natif (CJK)")};
    for (int i = 0; i < 6; ++i) {
        encoding_->addItem(tr(names[i]), i);
        if (i == 0 || i == 2 || i == 4) encoding_->insertSeparator(encoding_->count());
    }
    enc->addWidget(encoding_, 1);
    b->addLayout(enc);
    firstColumn_ = new QCheckBox(tr("Utiliser la première colonne pour les noms d'ensemble de données"));
    firstColumn_->setObjectName(QStringLiteral("importDataSetFirstColumn"));
    replace_ = new QCheckBox(tr("Remplacer les ensembles de données existants"));
    replace_->setObjectName(QStringLiteral("importDataSetReplace"));
    b->addWidget(firstColumn_);
    b->addWidget(replace_);
    main->addWidget(box);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    ok_ = buttons->button(QDialogButtonBox::Ok);
    ok_->setText(tr("OK"));
    ok_->setObjectName(QStringLiteral("importDataSetOk"));
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("Annuler"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    main->addWidget(buttons);
    // Les réglages de la fois précédente
    QSettings st;
    setPath(st.value(QStringLiteral("dataSets/importPath")).toString());
    setEncoding(static_cast<img::DataEncoding>(st.value(QStringLiteral("dataSets/importEncoding"), 0).toInt()));
    setOptions(st.value(QStringLiteral("dataSets/firstColumn"), false).toBool(), st.value(QStringLiteral("dataSets/replace"), true).toBool());
}

void ImportDataSetDialog::setPath(const QString& path)
{
    path_ = path;
    pathLabel_->setText(path.isEmpty() ? tr("Aucun fichier n'a été sélectionné") : QDir::toNativeSeparators(path));
    pathLabel_->setToolTip(path);
    ok_->setEnabled(!path.trimmed().isEmpty());
}

img::DataEncoding ImportDataSetDialog::encoding() const { return static_cast<img::DataEncoding>(encoding_->currentData().toInt()); }

void ImportDataSetDialog::setEncoding(img::DataEncoding e) { encoding_->setCurrentIndex(std::max(0, encoding_->findData(static_cast<int>(e)))); }

img::DataImportOptions ImportDataSetDialog::options() const
{
    img::DataImportOptions o;
    o.replace = replace_->isChecked();
    o.firstColumnNames = firstColumn_->isChecked();
    return o;
}

void ImportDataSetDialog::setOptions(bool firstColumnNames, bool replace)
{
    firstColumn_->setChecked(firstColumnNames);
    replace_->setChecked(replace);
}

void ImportDataSetDialog::accept()
{
    QSettings st;
    st.setValue(QStringLiteral("dataSets/importPath"), path_);
    st.setValue(QStringLiteral("dataSets/importEncoding"), static_cast<int>(encoding()));
    st.setValue(QStringLiteral("dataSets/firstColumn"), firstColumn_->isChecked());
    st.setValue(QStringLiteral("dataSets/replace"), replace_->isChecked());
    QDialog::accept();
}

QString dataImportProblemText(const img::DataImportProblem& p)
{
    using K = img::DataImportProblem::Kind;
    QString why; // les phrases de Photoshop (PhotoCraft #21725)
    switch (p.kind) {
    case K::EmptyFile: why = ImportDataSetDialog::tr("Le fichier est vide : il n'a pas de première ligne de noms de variables."); break;
    case K::TooManyNames: why = ImportDataSetDialog::tr("Il y a trop de noms de variables dans la première ligne du fichier texte."); break;
    case K::TooFewNames: why = ImportDataSetDialog::tr("Il n'y a pas assez de noms de variables dans la première ligne du fichier texte."); break;
    case K::UnknownName: why = ImportDataSetDialog::tr("Le nom « %1 » n'est pas une variable du document actif.").arg(QString::fromStdString(p.name)); break;
    case K::DuplicateName: why = ImportDataSetDialog::tr("« %1 » apparaît plusieurs fois dans la première ligne.").arg(QString::fromStdString(p.name)); break;
    case K::MissingValue: why = ImportDataSetDialog::tr("L'ensemble de données %1 est incomplet.").arg(p.set); break;
    case K::ExtraValues: why = ImportDataSetDialog::tr("Trop de valeurs sont indiquées pour l'ensemble de données %1.").arg(p.set); break;
    }
    return ImportDataSetDialog::tr("Impossible de lire le contenu du fichier en tant qu'ensemble de données.") + QLatin1Char(' ') + why;
}

// -------------------------------------------------------------------------------------------------- Exporter

QString ExportDataSetsDialog::tr(const char* text) { return QCoreApplication::translate("ExportDataSetsDialog", text); }

ExportDataSetsDialog::ExportDataSetsDialog(QWidget* parent) : QDialog(parent)
{
    setObjectName(QStringLiteral("exportDataSetsDialog"));
    setWindowTitle(tr("Exporter les ensembles de données sous forme de fichiers"));
    auto* main = new QVBoxLayout(this);
    auto* dest = new QGroupBox(tr("Destination"));
    auto* d = new QHBoxLayout(dest);
    auto* pick = new QPushButton(tr("Sélectionner le dossier…"));
    pick->setObjectName(QStringLiteral("exportDataSetsFolder"));
    pick->setAutoDefault(false);
    folderLabel_ = new QLabel;
    folderLabel_->setObjectName(QStringLiteral("exportDataSetsPath"));
    folderLabel_->setMinimumWidth(260);
    connect(pick, &QPushButton::clicked, this, [this] {
        const QString dir = QFileDialog::getExistingDirectory(this, tr("Sélectionner le dossier"), folder_);
        if (!dir.isEmpty()) setFolder(dir);
    });
    d->addWidget(pick);
    d->addWidget(folderLabel_, 1);
    main->addWidget(dest);
    auto* naming = new QGroupBox(tr("Dénomination des fichiers"));
    auto* f = new QFormLayout(naming);
    pattern_ = new QLineEdit;
    pattern_->setObjectName(QStringLiteral("exportDataSetsNaming"));
    pattern_->setToolTip(tr("{name} : nom de l'ensemble de données ; {index} : rang sur trois chiffres ; {number}, {paddedNumber} : "
                            "numéro de l'ensemble ; {document} : nom du document"));
    f->addRow(tr("Nom de fichier :"), pattern_);
    extension_ = new QComboBox;
    extension_->setObjectName(QStringLiteral("exportDataSetsExtension"));
    extension_->addItems({QStringLiteral(".psd"), QStringLiteral(".PSD")});
    f->addRow(tr("Extension :"), extension_);
    auto* compat = new QHBoxLayout;
    windows_ = new QCheckBox(tr("Windows"));
    windows_->setObjectName(QStringLiteral("exportDataSetsWindows"));
    mac_ = new QCheckBox(tr("Mac OS"));
    mac_->setObjectName(QStringLiteral("exportDataSetsMac"));
    unix_ = new QCheckBox(tr("Unix"));
    unix_->setObjectName(QStringLiteral("exportDataSetsUnix"));
#ifdef Q_OS_WIN
    windows_->setChecked(true);
    windows_->setEnabled(false); // cochée et grisée sous Windows (PhotoCraft)
#endif
    compat->addWidget(windows_);
    compat->addWidget(mac_);
    compat->addWidget(unix_);
    compat->addStretch();
    f->addRow(tr("Compatibilité :"), compat);
    main->addWidget(naming);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    ok_ = buttons->button(QDialogButtonBox::Ok);
    ok_->setText(tr("OK"));
    ok_->setObjectName(QStringLiteral("exportDataSetsOk"));
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("Annuler"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    main->addWidget(buttons);
    QSettings st;
    setFolder(st.value(QStringLiteral("dataSets/exportFolder")).toString());
    setNaming(st.value(QStringLiteral("dataSets/exportNaming"), QStringLiteral("{name}")).toString(), st.value(QStringLiteral("dataSets/exportUpper"), false).toBool(),
              windows_->isChecked() || st.value(QStringLiteral("dataSets/exportWindows"), false).toBool(), st.value(QStringLiteral("dataSets/exportMac"), false).toBool(),
              st.value(QStringLiteral("dataSets/exportUnix"), false).toBool());
}

void ExportDataSetsDialog::setFolder(const QString& dir)
{
    folder_ = dir;
    folderLabel_->setText(dir.isEmpty() ? tr("Aucun dossier n'a été sélectionné") : QDir::toNativeSeparators(dir));
    ok_->setEnabled(!dir.trimmed().isEmpty());
}

img::DataExportNaming ExportDataSetsDialog::naming() const
{
    img::DataExportNaming n;
    n.pattern = pattern_->text().isEmpty() ? std::string("{name}") : pattern_->text().toStdString();
    n.upperExtension = extension_->currentIndex() == 1;
    n.unix = unix_->isChecked(); // seule Unix change les noms (les espaces deviennent des traits d'union)
    return n;
}

void ExportDataSetsDialog::setNaming(const QString& pattern, bool upperExtension, bool windows, bool mac, bool unix)
{
    pattern_->setText(pattern);
    extension_->setCurrentIndex(upperExtension ? 1 : 0);
    if (windows_->isEnabled()) windows_->setChecked(windows);
    mac_->setChecked(mac);
    unix_->setChecked(unix);
}

void ExportDataSetsDialog::remember() const
{
    QSettings st;
    st.setValue(QStringLiteral("dataSets/exportFolder"), folder_);
    st.setValue(QStringLiteral("dataSets/exportNaming"), pattern_->text());
    st.setValue(QStringLiteral("dataSets/exportUpper"), extension_->currentIndex() == 1);
    st.setValue(QStringLiteral("dataSets/exportWindows"), windows_->isChecked());
    st.setValue(QStringLiteral("dataSets/exportMac"), mac_->isChecked());
    st.setValue(QStringLiteral("dataSets/exportUnix"), unix_->isChecked());
}
