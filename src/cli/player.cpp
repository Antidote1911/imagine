#include "player.h"

#include "actionspanel.h"
#include "args.h"
#include "canvaswidget.h"
#include "core/filtergallery.h"
#include "filebands.h"
#include "filterdialogs.h"
#include "filtergallery.h"
#include "session.h"
#include "theme.h"

#include <QApplication>
#include <QDialog>
#include <QFileDialog>
#include <QMenu>
#include <QMessageBox>
#include <QProgressDialog>
#include <QPushButton>
#include <QRegularExpression>
#include <QStatusBar>
#include <QScopeGuard>
#include <QTimer>

#include <utility>

namespace cli {

namespace {

constexpr int kTick = 200;       // ms entre deux regards sur une boîte ouverte
constexpr int kPlayedTicks = 25; // une boîte qui a reçu ses réglages finit son calcul
constexpr int kOtherTicks = 2;

QString plain(const QString& s)
{
    QString out = s;
    if (Qt::mightBeRichText(out)) out.remove(QRegularExpression(QStringLiteral("<[^>]*>")));
    return out.simplified();
}

QString messageOf(const QMessageBox* box)
{
    QStringList parts{plain(box->text()), plain(box->informativeText())};
    parts.removeAll(QString());
    return parts.join(QLatin1Char(' '));
}

} // namespace

img::ActionStep stepFor(const QString& id, const img::json::Value& params, const Place& place)
{
    img::ActionStep step;
    step.command = id.toStdString();
    step.label = step.command;
    const img::json::Value* values = &params;
    if (params.isNull() || (params.isObject() && !params.find("values")))
        if (const auto named = namedStep(id, params, place)) return *named;
    if (params.isObject()) {
        if (params.members().empty() || (!params.find("values") && !namedSchema(id).isEmpty())) return step;
        if (id == QLatin1String("actions.play")) {
            const img::json::Value* name = params.find("action");
            const img::json::Value* set = params.find("set");
            if (!name || !name->isString()) throw Error{text(QT_TRANSLATE_NOOP("cli", "« actions.play » demande {\"action\": nom}"))};
            step.command = img::kActionPhotoshopStep;
            step.values = {img::atn::value(img::atn::Op{.kind = img::atn::Op::Kind::Play, .text = img::atn::joined(name->toString(), set && set->isString() ? set->toString() : std::string())})};
            return step;
        }
        if (id == QLatin1String("actions.conditional")) { // une branche absente ou vide ne joue rien ; set vaut pour les deux
            const auto given = [&](const char* key) {
                const img::json::Value* v = params.find(key);
                return v && v->isString() ? v->toString() : std::string();
            };
            const auto branch = [&](const char* key, const char* scope) {
                const std::string action = given(key), set = given(scope);
                return action.empty() ? std::string() : img::atn::joined(action, set.empty() ? given("set") : set);
            };
            if (given("if").empty()) throw Error{text(QT_TRANSLATE_NOOP("cli", "« actions.conditional » demande {\"if\": condition}"))};
            step.command = img::kActionPhotoshopStep;
            step.values = {img::atn::value(img::atn::conditionalOp({given("if"), branch("then", "thenSet"), branch("else", "elseSet")}))};
            return step;
        }
        values = params.find("values");
        if (!values || params.members().size() > 1)
            throw Error{text(QT_TRANSLATE_NOOP("cli", "cette commande n'a pas de réglages nommés : donnez la liste des valeurs de sa boîte, dans l'ordre de ses champs ; « imagine-cli commands %1 » les montre")).arg(id)};
    }
    if (values->isNull()) return step;
    if (!values->isArray()) throw Error{text(QT_TRANSLATE_NOOP("cli", "les réglages sont une liste, dans l'ordre des champs de la boîte"))};
    for (const img::json::Value& v : values->items()) {
        if (!v.isString()) throw Error{text(QT_TRANSLATE_NOOP("cli", "chaque réglage est un texte comme \"s:4.5\" ; « imagine-cli commands %1 » les montre")).arg(id)};
        step.values.push_back(v.toString());
    }
    step.hasDialog = !step.values.empty();
    return step;
}

constexpr const char* kLater = "x:params=";

img::ActionStep laterStepFor(const QString& id, const img::json::Value& params)
{
    img::ActionStep step = stepFor(id, params);
    const bool named = params.isObject() && !params.members().empty() && !params.find("values") && !namedSchema(id).isEmpty();
    if (!named) return step;
    step = {};
    step.command = id.toStdString();
    step.label = step.command;
    step.values = {kLater + params.dump()};
    return step;
}

bool shellStep(const std::string& c)
{
    for (const char* id : {"file.save", "file.saveAs", "file.saveACopy", "file.export.exportAs", "view.fitOnScreen", "view.actualPixels", "view.zoomIn", "view.zoomOut"})
        if (c == id) return true;
    return false;
}

Player::Player()
{
    theme::apply(*qApp);
    own_ = std::make_unique<MainWindow>();
    window_ = own_.get();
    window_->resize(1280, 900);
    attach();
}

Player::Player(MainWindow& live) : window_(&live) { attach(); }

void Player::attach()
{
    qApp->installEventFilter(this);
    connect(window_->statusBar(), &QStatusBar::messageChanged, this, [this](const QString& s) {
        if (active_ && !s.isEmpty()) status_ = s;
    });
    // Ni quitter, ni imprimer : une boîte validée d'office enverrait la page à l'imprimante
    ActionsPanel* panel = window_->actionsPanel();
    panel->runCommand = [me = QPointer<Player>(this), panel, run = panel->runCommand](const QString& id) {
        if (!me || !me->active_) return run(id);
        if (me->allow) {
            img::ActionStep step;
            step.command = id.toStdString();
            if (const QString why = me->allow(step); !why.isEmpty()) {
                panel->setStepRefusal(why);
                return false;
            }
        }
        if (id != QLatin1String("file.exit") && !id.startsWith(QLatin1String("file.print"))) return run(id);
        panel->setStepRefusal(text(QT_TRANSLATE_NOOP("cli", "cette commande ne se joue pas sans fenêtre")));
        return false;
    };
    commands_ = window_->commandList();
    // Celles de photocraft-cli qui n'ont pas de commande dans la fenêtre
    commands_.push_back({QStringLiteral("select.rect"), text(QT_TRANSLATE_NOOP("cli", "Sélection rectangulaire ou elliptique")), {}, {}, false, true});
    commands_.push_back({QStringLiteral("type.setPathPlacement"), text(QT_TRANSLATE_NOOP("cli", "Placer le texte sur le tracé")), {}, {}, false, true});
    const auto& effects = img::gallery::filters();
    for (size_t i = 0; i < effects.size(); ++i)
        commands_.push_back({QStringLiteral("filter.gallery.") + QString::fromStdString(effects[i].key), galleryFilterName(static_cast<int>(i)), {}, {}, false, true});
    commands_.push_back({QStringLiteral("command.list"), text(QT_TRANSLATE_NOOP("cli", "Liste des commandes")), {}, {}, true, false});
    for (size_t i = 0; i < commands_.size(); ++i) index_.insert(commands_[i].id, i);
}

Player::~Player()
{
    qApp->removeEventFilter(this);
    if (own_) own_->dropDocuments(); // rien à enregistrer
}

const img::Document* Player::document() const
{
    const Session* s = window_->currentSession();
    return s ? &s->doc() : nullptr;
}

Place Player::place() const
{
    const auto rgb = [](const QColor& c) { return std::array<float, 3>{c.redF(), c.greenF(), c.blueF()}; };
    const ToolState& tools = window_->tools();
    return {document(), rgb(tools.foreground), rgb(tools.background)};
}

QString Player::path() const
{
    const Session* s = window_->currentSession();
    return s ? s->path() : QString();
}

Stamp Player::known(const QString& path) const
{
    const Session* s = window_->currentSession();
    return s && !s->path().isEmpty() && sameFile(s->path(), path) ? s->fileStamp() : Stamp();
}

const std::vector<MainWindow::CommandInfo>& Player::commands() { return commands_; }
bool Player::knows(const QString& id) { return index_.contains(id) || id == QLatin1String(img::kActionPhotoshopStep) || id == QLatin1String(img::kActionStopCommand); }
const MainWindow::CommandInfo* Player::command(const QString& id)
{
    const auto it = index_.constFind(id);
    return it == index_.cend() ? nullptr : &commands_[*it];
}

bool Player::nothingToDo(const img::ActionStep& step) const
{
    const img::Document* doc = document();
    return doc && img::nothingToDo(*doc, step);
}

void Player::fail(const QString& why)
{
    if (failure_.isEmpty()) failure_ = why.isEmpty() ? text(QT_TRANSLATE_NOOP("cli", "la commande n'a pas abouti")) : why;
    // Le panneau décide (un droplet peut consigner et continuer) ; sinon la lecture s'arrête là
    ActionsPanel* panel = window_->actionsPanel();
    if (!panel->playing()) return;
    if (!panel->askContinue || !panel->askContinue(why)) panel->stop();
}

Outcome Player::run(const std::function<bool()>& work)
{
    failure_.clear();
    status_.clear();
    warnings_.clear();
    active_ = true;
    // L'avis d'un dossier non mis sur disque fait partie de la réponse, au lieu de la barre d'état
    const auto shown = std::exchange(filebands::showExportNotice, [this](const QString& notice) {
        if (!warnings_.contains(notice)) warnings_ << notice;
    });
    const bool atOnce = std::exchange(filebands::noticesAtOnce, true);
    const auto restore = qScopeGuard([&] {
        filebands::showExportNotice = shown;
        filebands::noticesAtOnce = atOnce;
    });
    const bool complete = work();
    // Ce que la commande a remis à plus tard, et les boîtes qui n'attendent pas de réponse
    for (int i = 0; i < 3; ++i) QApplication::processEvents(QEventLoop::AllEvents, 50);
    for (int i = 0; i < kPlayedTicks && QApplication::activeModalWidget(); ++i) QApplication::processEvents(QEventLoop::WaitForMoreEvents, kTick);
    active_ = false;
    Outcome out;
    out.ok = complete && failure_.isEmpty();
    if (!out.ok) out.why = failure_.isEmpty() ? text(QT_TRANSLATE_NOOP("cli", "l'action s'est arrêtée")) : failure_;
    if (!out.ok) out.step = QString::fromStdString(current_.command == img::kActionPhotoshopStep ? current_.label : current_.command);
    out.warnings = warnings_;
    if (out.ok && !status_.isEmpty()) out.result.set("message", status_.toStdString());
    return out;
}

Outcome Player::play(const img::ActionStep& step)
{
    if (nothingToDo(step)) {
        Outcome out;
        out.nothing = true;
        return out;
    }
    img::ActionStep shown = step;
    if (const auto* c = command(QString::fromStdString(step.command)); c && !c->label.isEmpty()) shown.label = c->label.toStdString();
    shown.hasDialog = true; // une boîte sans réglages donnés garde ses valeurs de départ
    Outcome out = playSteps({shown});
    if (out.ok && valuesPending_ && !window_->actionsPanel()->stepValuesTaken() && !step.values.empty() && step.command != img::kActionPhotoshopStep && !step.values[0].starts_with("x:")) {
        out.ok = false;
        out.why = text(QT_TRANSLATE_NOOP("cli", "cette commande n'ouvre pas de boîte : elle ne prend pas de réglages"));
    }
    return out;
}

Outcome Player::playSteps(const std::vector<img::ActionStep>& steps)
{
    current_ = {};
    return run([&] {
        ActionsPanel* panel = window_->actionsPanel();
        panel->resolveStep = [this](const img::ActionStep& s) -> std::optional<img::ActionStep> {
            if (allow) return std::nullopt; // piloté de l'extérieur : ces réglages liraient un fichier avant tout contrôle
            if (s.values.size() != 1 || !s.values[0].starts_with(kLater) || !s.enabled) return std::nullopt;
            img::ActionStep now;
            try {
                now = stepFor(QString::fromStdString(s.command), *img::json::parse(s.values[0].substr(std::char_traits<char>::length(kLater))), place());
            } catch (const Error& e) {
                now = s;
                now.enabled = false;
                current_ = s;
                fail(e.message);
            }
            return now;
        };
        panel->skipStep = [this, panel](const img::ActionStep& s) {
            const auto ops = s.command == img::kActionPhotoshopStep ? img::atn::ops(s.values) : std::vector<img::atn::Op>{};
            if ((ops.size() == 1 && ops[0].kind == img::atn::Op::Kind::Save) || nothingToDo(s)) return true;
            current_ = s;
            valuesPending_ = true;
            if (const QString why = allow ? allow(s) : QString(); !why.isEmpty()) {
                fail(why);
                panel->stop();
                return true;
            }
            setFilterSeedOverride(stepSeed(s));
            window_->setDisplaceMap(stepMap(s));
            return false;
        };
        panel->askContinue = [this](const QString& why) {
            if (failure_.isEmpty()) failure_ = why;
            return false;
        };
        panel->stopMessage = [this](const QString& message, bool allow) {
            if (allow) warnings_ << message;
            else failure_ = message.isEmpty() ? text(QT_TRANSLATE_NOOP("cli", "l'action s'est arrêtée")) : message;
            return allow;
        };
        const bool ok = panel->playSteps(steps);
        if (Session* s = window_->currentSession()) s->finishLate(); // les cartes liées suivent la dernière étape
        setFilterSeedOverride({});
        window_->setDisplaceMap({});
        panel->resolveStep = nullptr;
        panel->skipStep = nullptr;
        panel->askContinue = nullptr;
        panel->stopMessage = nullptr;
        return ok;
    });
}

Outcome Player::playAction(int set, int action)
{
    // Les étapes Enregistrer et d'affichage sont ôtées des actions elles-mêmes, y compris celles que d'autres jouent
    const auto& sets = window_->actionsPanel()->sets();
    const std::string name = sets[static_cast<size_t>(set)].actions[static_cast<size_t>(action)].name;
    img::ActionStep call;
    call.command = img::kActionPhotoshopStep;
    call.label = name;
    call.values = {img::atn::value(img::atn::Op{.kind = img::atn::Op::Kind::Play, .text = img::atn::joined(name, sets[static_cast<size_t>(set)].name)})};
    return playSteps({call});
}

Outcome Player::guarded(const std::function<void()>& work)
{
    current_ = {};
    valuesPending_ = false;
    return run([&] {
        work();
        return true;
    });
}

std::optional<Player::Fields> Player::fields(const QString& id)
{
    std::optional<Fields> found;
    describing_ = &found;
    img::ActionStep step;
    step.command = id.toStdString();
    step.label = step.command;
    playSteps({step});
    describing_ = nullptr;
    return found;
}

bool Player::eventFilter(QObject* watched, QEvent* event)
{
    if (!active_ || event->type() != QEvent::Show || !watched->isWidgetType()) return false;
    if (auto* menu = qobject_cast<QMenu*>(watched)) {
        QTimer::singleShot(0, menu, [this, menu] {
            menu->close();
            fail(text(QT_TRANSLATE_NOOP("cli", "la commande ouvre un menu")));
        });
        return false;
    }
    auto* d = qobject_cast<QDialog*>(watched);
    if (!d || qobject_cast<QProgressDialog*>(d)) return false;
    if (describing_) {
        QTimer::singleShot(0, d, [this, d] {
            if (describing_ && !*describing_ && !qobject_cast<QMessageBox*>(d) && !qobject_cast<QFileDialog*>(d)) {
                Fields f;
                ActionsPanel::captureDialog(d, f.values, f.details);
                *describing_ = std::move(f);
            }
            d->reject();
        });
        return false;
    }
    // Des réglages d'un autre genre que les champs de la boîte : refusés, le panneau s'arrêterait au premier sans le dire
    const bool checked = valuesPending_ && !qobject_cast<QMessageBox*>(d) && !qobject_cast<QFileDialog*>(d);
    if (checked) valuesPending_ = false;
    QTimer::singleShot(0, d, [this, d, checked] {
        if (checked)
            if (const QString why = mismatch(d); !why.isEmpty()) {
                fail(why);
                d->reject();
                return;
            }
        answer(d);
    });
    return false;
}

QString Player::mismatch(QDialog* d) const
{
    std::vector<std::string> given = current_.values;
    if (stepSeed(current_) || stepMap(current_)) given.pop_back();
    if (given.empty() || given[0].starts_with("x:") || (given.size() == 1 && given[0].starts_with("l:"))) return {};
    Fields f;
    ActionsPanel::captureDialog(d, f.values, f.details);
    if (f.values.size() == 1 && f.values[0].starts_with("l:{")) return {}; // une boîte qui garde tout son état dans un texte
    if (given.size() > f.values.size())
        return text(QT_TRANSLATE_NOOP("cli", "%1 réglages donnés, la boîte n'en a que %2")).arg(given.size()).arg(f.values.size());
    for (size_t i = 0; i < given.size(); ++i) {
        if (given[i] == "-") continue;
        const bool prefixed = given[i].size() >= 2 && given[i][1] == ':';
        if (prefixed && (f.values[i] == "-" || given[i][0] == f.values[i][0])) continue;
        return text(QT_TRANSLATE_NOOP("cli", "le réglage n° %1, « %2 », ne convient pas à son champ (valeur de départ : « %3 »)"))
            .arg(i + 1).arg(QString::fromStdString(given[i]), QString::fromStdString(f.values[i]));
    }
    return {};
}

void Player::answer(QDialog* d)
{
    if (!d->isVisible()) return;
    if (auto* box = qobject_cast<QMessageBox*>(d)) {
        const QString message = messageOf(box);
        // Dans la fenêtre de l'utilisateur, refuser est Annuler : une boîte seulement fermée peut valoir Ne pas enregistrer
        if (!own_ && (box->button(QMessageBox::Discard) || box->icon() == QMessageBox::Warning || box->icon() == QMessageBox::Critical)) {
            fail(message);
            if (QAbstractButton* cancel = box->button(QMessageBox::Cancel)) cancel->click();
            else box->reject();
            return;
        }
        if (box->icon() == QMessageBox::Warning || box->icon() == QMessageBox::Critical) {
            fail(message);
            box->reject();
            return;
        }
        if (!message.isEmpty()) warnings_ << message;
        // La réponse proposée ; un document à fermer n'est pas enregistré
        QAbstractButton* choice = box->button(QMessageBox::Discard);
        if (!choice) choice = box->defaultButton();
        if (!choice && !box->buttons().isEmpty()) choice = box->buttons().front();
        if (choice) choice->click();
        else box->accept();
        return;
    }
    if (qobject_cast<QFileDialog*>(d)) {
        fail(text(QT_TRANSLATE_NOOP("cli", "la commande demande un fichier : elle ne se joue pas sans fenêtre")));
        d->reject();
        return;
    }
    watch(d);
}

// Le panneau a posé les réglages et validé la boîte ; si elle reste, elle attend une réponse que personne ne donnera
void Player::watch(QDialog* d)
{
    auto* timer = new QTimer(d);
    timer->setInterval(kTick);
    connect(timer, &QTimer::timeout, d, [this, d, timer, ticks = 0]() mutable {
        if (!d->isVisible()) {
            timer->stop();
            timer->deleteLater();
            return;
        }
        if (QApplication::activeModalWidget() && QApplication::activeModalWidget() != d && d->isModal()) return; // une autre par-dessus
        if (++ticks < (d->property("playedValues").toBool() ? kPlayedTicks : kOtherTicks)) return;
        fail(text(QT_TRANSLATE_NOOP("cli", "la boîte « %1 » attend une réponse")).arg(d->windowTitle()));
        d->reject();
        if (d->isVisible()) d->hide();
    });
    timer->start();
}

} // namespace cli
