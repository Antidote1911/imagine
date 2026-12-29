#include "appcontrol.h"

#include "canvaswidget.h"
#include "files.h"
#include "mainwindow.h"
#include "policy.h"
#include "session.h"
#include "toolcatalog.h"

#include <QApplication>
#include <QBuffer>
#include <QDir>
#include <QEventLoop>
#include <QMouseEvent>
#include <QTimer>
#include <QTransform>

namespace remote {

using cli::text;

namespace {
constexpr double kMaxRest = 30; // secondes de repos dans une demande : le client en attend 55
}

AppControl::AppControl(MainWindow& window) : QObject(&window), window_(window), player_(window) {}

bool AppControl::start(quint16 port, const Access& access, QString& announce, QString& error)
{
    Workspace files;
    if (!files.setRoots(access.readRoots, access.writeRoot, error)) return false;
    const QString token = access.serverToken(announce, error);
    if (token.isEmpty()) return false;
    desk_ = std::make_unique<Desk>(player_, files, true);
    server_ = std::make_unique<Server>(token, [this](const std::string& method, const Value& params) { return handle(method, params); });
    if (!server_->listen(port, error)) {
        server_.reset();
        return false;
    }
    announce += (announce.isEmpty() ? QString() : QStringLiteral("\n")) + QStringLiteral("control server on 127.0.0.1:%1").arg(server_->port());
    return true;
}

const std::vector<std::string>& AppControl::methods()
{
    static const std::vector<std::string> all{"app.open",      "app.save",       "app.quit",   "batch",         "engine.commands", "engine.execute", "jobs.cancel",
                                              "jobs.list",     "methods",        "session.list", "doc.inspect", "doc.select",      "ui.focus",       "ui.inspect",
                                              "ui.menu.invoke", "ui.menu.list",  "ui.pointer", "ui.resize",     "ui.screenshot",   "ui.set"};
    return all;
}

Value AppControl::inspect() const
{
    Value v = desk_->sessions();
    v.set("app", "Imagine");
    v.set("version", QCoreApplication::applicationVersion().toStdString());
    v.set("tool", catalogTools[static_cast<size_t>(window_.tools().tool)].id);
    const CanvasWidget* c = window_.currentCanvas();
    v.set("zoom", c ? Value(c->shownZoom()) : Value());
    v.set("transforming", c && c->isTransforming());
    v.set("editingText", c && c->isEditingText());
    v.set("workspace", window_.workspace().toStdString());
    v.set("width", window_.width());
    v.set("height", window_.height());
    const QWidget* modal = QApplication::activeModalWidget();
    v.set("dialog", modal ? Value(modal->windowTitle().toStdString()) : Value());
    return v;
}

Value AppControl::set(const Value& params)
{
    // Toute la demande est lue avant le premier changement
    const Fields f(params, {"tool", "zoom", "fit", "panel", "workspace"});
    const QString tool = f.string("tool"), panel = f.string("panel"), workspace = f.string("workspace");
    const auto zoom = f.number("zoom");
    const bool fit = f.flag("fit", false);
    const auto known = std::ranges::find_if(catalogTools, [&](const CatalogTool& t) { return tool == QLatin1String(t.id); });
    if (!tool.isNull() && known == std::end(catalogTools)) throw Fields::wrong("tool", text(QT_TRANSLATE_NOOP("cli", "l'identifiant d'un outil")));
    if (zoom && !(*zoom >= 0.001 && *zoom <= 320)) throw Fields::wrong("zoom", QStringLiteral("0.001 - 320"));
    if (!panel.isNull() && !window_.command(QStringLiteral("window.panel.") + panel)) throw Fields::wrong("panel", text(QT_TRANSLATE_NOOP("cli", "l'identifiant d'un panneau")));
    const QStringList spaces = QStringList{"essentials", "photography", "painting", "pixelArt", "graphicAndWeb", "motion"} + window_.customWorkspaces();
    if (!workspace.isNull() && !spaces.contains(workspace)) throw Fields::wrong("workspace", spaces.join(QStringLiteral(", ")));
    CanvasWidget* c = window_.currentCanvas();
    if ((zoom || fit) && !c) throw Refusal{kNoDocument, text(QT_TRANSLATE_NOOP("cli", "aucun document ouvert"))};
    if (!workspace.isNull()) window_.selectWorkspace(workspace);
    if (!tool.isNull()) window_.setTool(static_cast<Tool>(known - std::begin(catalogTools)));
    if (!panel.isNull()) window_.showPanel(panel);
    if (fit) window_.fitOnScreen(c, false);
    if (zoom) c->zoomToShown(*zoom, QRectF(c->rect()).center());
    return inspect();
}

// Des gestes de souris sur l'image, en pixels du document, avec l'outil choisi. wait : le pointeur repose là, le bouton comme il
// est ; un trait lissé rattrape alors le pointeur, comme sous la main
Value AppControl::pointer(const Value& params)
{
    const Fields f(params, {"events", "button", "modifiers"});
    const Value* events = f.get("events");
    if (!events || !events->isArray()) throw Fields::wrong("events", text(QT_TRANSLATE_NOOP("cli", "une liste de gestes {kind, x, y, wait}")));
    const QString button = f.get("button") ? f.string("button") : QStringLiteral("left");
    if (button != QLatin1String("left")) throw Fields::wrong("button", QStringLiteral("left")); // le bouton droit ouvre un menu qui attendrait
    Qt::KeyboardModifiers modifiers;
    if (const Value* m = f.get("modifiers")) {
        const Fields keys(*m, {"shift", "alt", "ctrl"});
        modifiers.setFlag(Qt::ShiftModifier, keys.flag("shift", false));
        modifiers.setFlag(Qt::AltModifier, keys.flag("alt", false));
        modifiers.setFlag(Qt::ControlModifier, keys.flag("ctrl", false));
    }
    struct Gesture {
        QEvent::Type type;
        QPointF at;
        double wait;
    };
    std::vector<Gesture> gestures;
    bool down = false;
    double rest = 0;
    for (const Value& e : events->items()) {
        const Fields g(e, {"kind", "x", "y", "wait"});
        const QString kind = g.get("kind") ? g.string("kind") : QStringLiteral("move");
        static const std::pair<const char*, QEvent::Type> kinds[] = {{"down", QEvent::MouseButtonPress}, {"move", QEvent::MouseMove}, {"up", QEvent::MouseButtonRelease}, {"wait", QEvent::None}};
        const auto found = std::ranges::find_if(kinds, [&](const auto& k) { return kind == QLatin1String(k.first); });
        if (found == std::end(kinds)) throw Fields::wrong("kind", QStringLiteral("down, move, up, wait"));
        const QEvent::Type type = found->second;
        const auto x = g.number("x"), y = g.number("y");
        const double wait = g.number("wait").value_or(0);
        if (!x || !y) throw Fields::wrong("x, y", text(QT_TRANSLATE_NOOP("cli", "un nombre")));
        if (!(wait >= 0 && wait <= 10) || (rest += wait) > kMaxRest) throw Fields::wrong("wait", text(QT_TRANSLATE_NOOP("cli", "de 0 à 10 secondes, 30 en tout")));
        if (type == (down ? QEvent::MouseButtonPress : QEvent::MouseButtonRelease)) throw Fields::wrong("events", text(QT_TRANSLATE_NOOP("cli", "chaque « down » suivi de son « up »")));
        if (type == QEvent::MouseButtonPress || type == QEvent::MouseButtonRelease) down = !down;
        gestures.push_back({type, {*x, *y}, wait});
    }
    if (down) throw Fields::wrong("events", text(QT_TRANSLATE_NOOP("cli", "chaque « down » suivi de son « up »")));
    const QPointer<CanvasWidget> c = window_.currentCanvas();
    if (!c) throw Refusal{kNoDocument, text(QT_TRANSLATE_NOOP("cli", "aucun document ouvert"))};
    if (QApplication::activeModalWidget() || c->pointerBusy()) throw Refusal{kDisabled, text(QT_TRANSLATE_NOOP("cli", "une boîte de dialogue ou un geste est en cours dans la fenêtre"))};
    // De l'image à la vue, rotation de la vue comprise
    const auto send = [&](const Gesture& g, Qt::MouseButtons held) {
        const QPointF o = c->unrotate({0, 0}), x = c->unrotate({1, 0}) - o, y = c->unrotate({0, 1}) - o;
        const QPointF at = QTransform(x.x(), x.y(), y.x(), y.y(), o.x(), o.y()).inverted().map(c->fromDoc(g.at));
        QMouseEvent event(g.type, at, c->mapToGlobal(at), g.type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, held, modifiers);
        QApplication::sendEvent(c, &event);
    };
    // Une question ouverte par l'outil est refusée, comme pendant une commande
    const cli::Outcome o = player_.guarded([&] {
        Qt::MouseButtons held;
        for (const Gesture& g : gestures) {
            if (!c) return;
            if (g.type == QEvent::MouseButtonPress) held = Qt::LeftButton;
            if (g.type == QEvent::MouseButtonRelease) held = Qt::NoButton;
            if (g.type != QEvent::None) send(g, held);
            if (g.wait <= 0) continue;
            QEventLoop loop;
            QTimer::singleShot(static_cast<int>(g.wait * 1000), &loop, &QEventLoop::quit);
            loop.exec();
        }
    });
    if (!o.ok) throw Refusal{kDisabled, o.why};
    Value v = Value::object();
    v.set("events", static_cast<double>(gestures.size()));
    return v;
}

Value AppControl::screenshot(const Value& params)
{
    const Fields f(params, {"path", "maxSide"});
    const QString path = f.string("path");
    const int side = f.whole("maxSide", 0, kMaxPreviewSide).value_or(0);
    for (CanvasWidget* view : window_.findChildren<CanvasWidget*>()) view->finishPicture(); // l'image du document tel qu'il est
    QImage image = window_.grab().toImage();
    if (side && std::max(image.width(), image.height()) > side) image = image.scaled(side, side, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    QByteArray png;
    QBuffer buffer(&png);
    buffer.open(QIODevice::WriteOnly);
    if (!image.save(&buffer, "PNG") || png.size() > kMaxPng) throw Refusal{kBudget, text(QT_TRANSLATE_NOOP("cli", "l'aperçu dépasse %1 octets : demandez un côté plus petit")).arg(kMaxPng)};
    Value v = Value::object();
    v.set("width", image.width());
    v.set("height", image.height());
    if (path.isNull()) {
        v.set("mime", "image/png");
        v.set("base64", png.toBase64().toStdString());
    } else {
        desk_->writePng(path, png);
        v.set("path", path.toStdString());
        v.set("bytes", static_cast<double>(png.size()));
    }
    return v;
}

Value AppControl::menus() const
{
    Value list = Value::array();
    for (const MainWindow::CommandInfo& c : window_.commandList())
        if (!c.menu.isEmpty()) list.items().push_back(cli::commandEntry(c));
    return list;
}

// Comme un clic dans le menu : la réponse vient tout de suite, et une boîte attend l'utilisateur
Value AppControl::invoke(const QString& id)
{
    QAction* action = window_.command(id);
    if (!action || !player_.knows(id)) throw Refusal{kUnknownCommand, text(QT_TRANSLATE_NOOP("cli", "commande inconnue `%1`")).arg(id)};
    img::ActionStep step;
    step.command = id.toStdString();
    if (const QString why = stepRefusal(window_, step); !why.isEmpty()) throw Refusal{kPath, why};
    if (QApplication::activeModalWidget()) throw Refusal{kDisabled, text(QT_TRANSLATE_NOOP("cli", "une boîte de dialogue ou un geste est en cours dans la fenêtre"))};
    if (const QString why = window_.waitingRefusal(id); !why.isEmpty()) throw Refusal{kDisabled, why};
    if (!action->isEnabled()) throw Refusal{kDisabled, text(QT_TRANSLATE_NOOP("cli", "indisponible actuellement"))};
    QMetaObject::invokeMethod(action, &QAction::trigger, Qt::QueuedConnection);
    Value v = Value::object();
    v.set("invoked", id.toStdString());
    return v;
}

Value AppControl::quit(const Value& params)
{
    // PhotoCraft quitte sans rien demander ; ici, perdre un travail non enregistré se dit
    const bool discard = Fields(params, {"discard"}).flag("discard", false);
    int unsaved = 0;
    for (int i = 0; i < window_.documentArea()->count(); ++i) unsaved += window_.canvasAt(i)->session()->isModified();
    if (unsaved && !discard) throw Refusal{kDisabled, text(QT_TRANSLATE_NOOP("cli", "%1 document(s) non enregistré(s) : enregistrez, ou ajoutez {\"discard\": true}")).arg(unsaved)};
    QTimer::singleShot(200, &window_, [w = &window_] { // la réponse part d'abord
        w->dropDocuments();
        w->close();
    });
    return {};
}

Value AppControl::handle(const std::string& method, const Value& given)
{
    const imageio::OwnFilesOnly closed;
    for (int i = 0; i < window_.documentArea()->count(); ++i) window_.canvasAt(i)->session()->finishLate(); // le document tel que laissé par la demande d'avant
    const Value params = given.isNull() ? Value::object() : given;
    if (!params.isObject()) throw Refusal{kInvalid, text(QT_TRANSLATE_NOOP("cli", "les paramètres sont un objet JSON"))};
    for (const char* shared : {"engine.execute", "engine.commands", "jobs.list", "jobs.cancel", "session.list", "doc.inspect", "doc.select"})
        if (method == shared) return desk_->handle(method, params);
    if (method == "app.open") return desk_->open(params);
    if (method == "app.save") return desk_->save(params);
    if (method == "app.quit") return quit(params);
    if (method == "ui.inspect") return Fields(params, {}), inspect();
    if (method == "ui.set") return set(params);
    if (method == "ui.pointer") return pointer(params);
    if (method == "ui.screenshot") return screenshot(params);
    if (method == "ui.menu.list") return Fields(params, {}), menus();
    if (method == "ui.menu.invoke") return invoke(Fields(params, {"id"}).needed("id"));
    if (method == "ui.focus") {
        Fields(params, {});
        window_.raise();
        window_.activateWindow();
        return {};
    }
    if (method == "ui.resize") {
        const Fields f(params, {"width", "height"});
        const auto w = f.whole("width", 200, 16384), h = f.whole("height", 200, 16384);
        if (!w || !h) throw Refusal{kInvalid, text(QT_TRANSLATE_NOOP("cli", "le paramètre « %1 » manque")).arg(w ? QStringLiteral("height") : QStringLiteral("width"))};
        window_.resize(*w, *h);
        return inspect();
    }
    if (method == "batch")
        return desk_->batch(params, [this](const Value& step) {
            const Fields f(step, {"command", "method", "params", "wait"});
            const Value* values = f.get("params");
            if (f.get("command")) return desk_->execute(f.string("command"), values ? *values : Value());
            const QString name = f.needed("method");
            if (name == QLatin1String("batch")) throw Refusal{kInvalid, text(QT_TRANSLATE_NOOP("cli", "un lot ne peut pas en contenir un autre"))};
            return handle(name.toStdString(), values ? *values : Value());
        });
    if (method == "methods") {
        Value v = Value::array();
        for (const std::string& m : methods()) v.items().push_back(Value(m));
        return v;
    }
    throw Refusal{kUnknownCommand, text(QT_TRANSLATE_NOOP("cli", "méthode inconnue `%1`")).arg(QString::fromStdString(method))};
}

} // namespace remote
