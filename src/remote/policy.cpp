#include "policy.h"

#include "args.h"
#include "core/color.h"
#include "core/json.h"
#include "mainwindow.h"
#include "session.h"

#include <QRegularExpression>
#include <string_view>

namespace remote {

namespace {

bool oneOf(const QString& id, std::initializer_list<const char*> ids)
{
    return std::ranges::any_of(ids, [&](const char* s) { return id == QLatin1String(s); });
}

// Un chemin absolu, un dossier personnel ou une adresse ; anywhere : le moindre séparateur, là où un texte n'a pas sa place
bool looksLikePath(const QString& s, bool anywhere)
{
    static const QRegularExpression start(QStringLiteral("^\\s*(/|\\\\\\\\|~|[A-Za-z]:[/\\\\]|file:)"));
    return start.match(s).hasMatch() || (anywhere && (s.contains(u'/') || s.contains(u'\\')));
}
bool holdsPath(const img::json::Value& v, bool anywhere)
{
    if (v.isString()) return looksLikePath(QString::fromStdString(v.toString()), anywhere);
    if (v.isArray()) return std::ranges::any_of(v.items(), [&](const auto& x) { return holdsPath(x, anywhere); });
    return v.isObject() && std::ranges::any_of(v.members(), [&](const auto& m) { return holdsPath(m.second, anywhere); });
}

} // namespace

bool commandAllowed(const QString& id)
{
    if (id.startsWith(QLatin1String("file.")))
        return oneOf(id, {"file.new", "file.close", "file.closeAll", "file.closeOthers", "file.fileInfo", "file.automate.fitImage", "file.automate.conditionalModeChange",
                          "file.automate.cropAndStraightenPhotos", "file.scripts.flattenAllLayerEffects", "file.scripts.flattenAllMasks", "file.scripts.deleteAllEmptyLayers"});
    if (id.startsWith(QLatin1String("layer.smartObjects.")))
        return id.startsWith(QLatin1String("layer.smartObjects.stackMode.")) ||
               oneOf(id, {"layer.smartObjects.convertToSmartObject", "layer.smartObjects.newSmartObjectViaCopy", "layer.smartObjects.editContents", "layer.smartObjects.resetTransform",
                          "layer.smartObjects.convertToLayers", "layer.smartObjects.rasterize"});
    // Les préférences, les réglages qui en tiennent lieu, et les profils installés
    for (const char* prefix : {"edit.preferences.", "edit.presets.", "plugins."})
        if (id.startsWith(QLatin1String(prefix))) return false;
    if (oneOf(id, {"edit.colorSettings", "edit.keyboardShortcuts", "edit.menus", "edit.toolbar", "edit.customizeSaveFormats", "view.proofSetup.custom", "layer.quickExportAsPng", "layer.exportAs",
                   "layer.videoLayers.newVideoLayerFromFile", "layer.videoLayers.replaceFootage", "layer.videoLayers.reloadFrame", "panel.actions.play",
                   "type.saveDefaultTypeStyles", "panel.toolPresets.reset", "panel.toolPresets.printSize", "panel.toolPresets.typeSize"}) || // ceux-ci demandent un fichier
        id.startsWith(QLatin1String("type.languageOptions.")))
        return false;
    // Les bibliothèques lues ou écrites dans un fichier
    if (id.startsWith(QLatin1String("panel."))) {
        const QString last = id.section(u'.', -1);
        for (const char* verb : {"import", "export", "load", "save", "replace"})
            if (last.startsWith(QLatin1String(verb))) return false;
    }
    return true;
}

QString commandRefusal(const QString& id)
{
    return cli::text(QT_TRANSLATE_NOOP("cli", "la commande « %1 » sort des dossiers accordés ou change les préférences : elle est fermée au pilotage ; les fichiers passent par les méthodes de document")).arg(id);
}

QString paramsRefusal(const QString& id, const img::json::Value& params)
{
    // Un nom de fichier sans dossier compte aussi : il se lirait dans le dossier courant
    const auto given = [&](const char* key) {
        const img::json::Value* file = params.isObject() ? params.find(key) : nullptr;
        return file && !(file->isNull() || (file->isString() && file->toString().empty()));
    };
    return given("file") || given("mapPath") || holdsPath(params, false) ? commandRefusal(id) : QString();
}

QString stepRefusal(const MainWindow& window, const img::ActionStep& step)
{
    const QString id = QString::fromStdString(step.command);
    if (!commandAllowed(id)) return commandRefusal(id);
    if (step.command == img::kActionPhotoshopStep || (!step.values.empty() && step.values[0].starts_with("x:"))) {
        using Kind = img::atn::Op::Kind;
        for (const img::atn::Op& op : img::atn::ops(step.values)) {
            const QString text = QString::fromStdString(op.text);
            // Toute étape qui lit ou écrit un fichier, à compléter avec chaque nouveau genre d'étape à chemin
            const bool files = op.kind == Kind::Save || op.kind == Kind::Open || op.kind == Kind::Batch || op.kind == Kind::VideoFile || op.kind == Kind::PlaceFile || op.kind == Kind::SmartFile || op.kind == Kind::WebFile || (op.kind == Kind::Close && op.v[0] != 0);
            const bool profile = op.kind == Kind::ConvertProfile && !img::IccProfile::builtin(op.text); // un autre nom se lirait dans le dossier courant
            if (files || profile || (op.kind == Kind::ScreenView && !commandAllowed(text))) return commandRefusal(id);
        }
    }
    const bool files = oneOf(id, {"image.adjustments.colorLookup", "layer.newAdjustmentLayer.colorLookup", "filter.distort.displace", "filter.lensCorrection", "edit.assignProfile", "edit.convertToProfile"});
    for (const std::string& value : step.values) {
        // Réglages lus au moment de jouer l'étape, carte de Dispersion : écrits à la main, ils désigneraient un fichier
        if (value.starts_with("x:params=")) return commandRefusal(id);
        if (constexpr std::string_view map = "x:map="; value.starts_with(map)) {
            const auto from = img::json::parse(value.substr(map.size()));
            if (!from || from->find("path")) return commandRefusal(id);
        }
        if (value.starts_with("x:")) continue;
        const QString s = QString::fromStdString(value).mid(value.size() > 1 && value[1] == ':' ? 2 : 0);
        const auto state = s.startsWith(u'{') || s.startsWith(u'[') ? img::json::parse(s.toStdString()) : std::nullopt; // une boîte qui garde son état dans un texte
        if (state ? holdsPath(*state, files) : looksLikePath(s, files)) return commandRefusal(id);
    }
    const Session* session = window.currentSession();
    if (!session) return {};
    const img::Document& doc = session->doc();
    // Le fichier lié s'ouvrirait, où qu'il soit : son chemin est une donnée du document
    if (id == QLatin1String("layer.smartObjects.editContents") && doc.hasActive() && doc.layer(doc.active()).smart &&
        (!doc.layer(doc.active()).smart->linkedPath.empty() || doc.layer(doc.active()).smart->raw))
        return commandRefusal(id);
    // Un ensemble de données qui remplace des pixels lit les images qu'il nomme
    if ((id == QLatin1String("image.applyDataSet") || id == QLatin1String("image.variables.dataSets")) &&
        std::ranges::any_of(doc.variables.defs, [](const img::VariableDef& d) { return d.kind == img::VarKind::Pixels; }))
        return commandRefusal(id);
    return {};
}

} // namespace remote
