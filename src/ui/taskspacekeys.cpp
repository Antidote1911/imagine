#include "taskspacekeys.h"

#include "theme.h"
#include "toolstate.h"

#include <QCoreApplication>
#include <QKeySequence>
#include <QSettings>

namespace taskspaces {

const std::vector<Key>& all()
{
    static const std::vector<Key> keys{
        {"selectMask.quick", "selectMask", QT_TRANSLATE_NOOP("ShortcutsDialog", "Outil Sélection rapide"), "W Shift+W", true, int(Tool::QuickSelection)},
        {"selectMask.object", "selectMask", QT_TRANSLATE_NOOP("ShortcutsDialog", "Outil Sélection d'objet"), "W Shift+W", true, int(Tool::ObjectSelection)},
        {"selectMask.refine_edge", "selectMask", QT_TRANSLATE_NOOP("ShortcutsDialog", "Outil Pinceau Améliorer le contour"), "R", true},
        {"selectMask.brush", "selectMask", QT_TRANSLATE_NOOP("ShortcutsDialog", "Outil Pinceau"), "B", true, int(Tool::Brush)},
        {"selectMask.lasso", "selectMask", QT_TRANSLATE_NOOP("ShortcutsDialog", "Outil Lasso"), "L Shift+L", true, int(Tool::Lasso)},
        {"selectMask.polygonal_lasso", "selectMask", QT_TRANSLATE_NOOP("ShortcutsDialog", "Outil Lasso polygonal"), "L Shift+L", true, int(Tool::PolygonLasso)},
        {"selectMask.hand", "selectMask", QT_TRANSLATE_NOOP("ShortcutsDialog", "Outil Main"), "H", true, int(Tool::Hand)},
        {"selectMask.zoom", "selectMask", QT_TRANSLATE_NOOP("ShortcutsDialog", "Outil Zoom"), "Z", true, int(Tool::Zoom)},
        {"selectMask.smaller", "selectMask", QT_TRANSLATE_NOOP("ShortcutsDialog", "Pinceau plus petit"), "["},
        {"selectMask.larger", "selectMask", QT_TRANSLATE_NOOP("ShortcutsDialog", "Pinceau plus grand"), "]"},
        {"selectMask.toggle_mode", "selectMask", QT_TRANSLATE_NOOP("ShortcutsDialog", "Ajouter ou soustraire"), "E"},
        {"maskView.onion_skin", "selectMask", QT_TRANSLATE_NOOP("ShortcutsDialog", "Pelure d'oignon"), "O"},
        {"maskView.marching_ants", "selectMask", QT_TRANSLATE_NOOP("ShortcutsDialog", "Tracés de sélection"), "M"},
        {"maskView.overlay", "selectMask", QT_TRANSLATE_NOOP("ShortcutsDialog", "Incrustation"), "V"},
        {"maskView.on_black", "selectMask", QT_TRANSLATE_NOOP("ShortcutsDialog", "Sur fond noir"), "A"},
        {"maskView.on_white", "selectMask", QT_TRANSLATE_NOOP("ShortcutsDialog", "Sur fond blanc"), "T"},
        {"maskView.black_and_white", "selectMask", QT_TRANSLATE_NOOP("ShortcutsDialog", "Noir et blanc"), "K"},
        {"maskView.on_layers", "selectMask", QT_TRANSLATE_NOOP("ShortcutsDialog", "Sur les calques"), "Y"},
        {"maskView.next_view", "selectMask", QT_TRANSLATE_NOOP("ShortcutsDialog", "Affichage suivant"), "F"},
        {"maskView.show_edge", "selectMask", QT_TRANSLATE_NOOP("ShortcutsDialog", "Afficher le contour"), "J"},
        {"maskView.show_original", "selectMask", QT_TRANSLATE_NOOP("ShortcutsDialog", "Afficher l'original"), "P"},
        {"maskView.hide_view", "selectMask", QT_TRANSLATE_NOOP("ShortcutsDialog", "Masquer l'affichage (touche maintenue)"), "X"},
        {"fill.sampling_brush", "fill", QT_TRANSLATE_NOOP("ShortcutsDialog", "Outil Brosse d'échantillonnage"), "B", true},
        {"fill.lasso", "fill", QT_TRANSLATE_NOOP("ShortcutsDialog", "Outil Lasso"), "L", true, int(Tool::Lasso)},
        {"fill.hand", "fill", QT_TRANSLATE_NOOP("ShortcutsDialog", "Outil Main"), "H", true, int(Tool::Hand)},
        {"fill.zoom", "fill", QT_TRANSLATE_NOOP("ShortcutsDialog", "Outil Zoom"), "Z", true, int(Tool::Zoom)},
        {"fill.smaller", "fill", QT_TRANSLATE_NOOP("ShortcutsDialog", "Pinceau plus petit"), "["},
        {"fill.larger", "fill", QT_TRANSLATE_NOOP("ShortcutsDialog", "Pinceau plus grand"), "]"},
        {"fill.cycle_tool_mode", "fill", QT_TRANSLATE_NOOP("ShortcutsDialog", "Mode suivant de l'outil"), "E"},
        {"fill.hide_tint", "fill", QT_TRANSLATE_NOOP("ShortcutsDialog", "Masquer la zone d'échantillonnage"), "Ctrl+H"},
    };
    return keys;
}

const Key* find(const QString& id)
{
    for (const Key& k : all())
        if (id == QLatin1String(k.id)) return &k;
    return nullptr;
}

QStringList defaults(const Key& key) { return QString::fromLatin1(key.keys).split(u' '); }

QString path(const Key& key)
{
    const bool mask = qstrcmp(key.scope, "selectMask") == 0;
    return QStringList{QCoreApplication::translate("ShortcutsDialog", "Espaces de travail"),
                       mask ? QCoreApplication::translate("ShortcutsDialog", "Sélectionner et masquer") : QCoreApplication::translate("ShortcutsDialog", "Remplissage d'après le contenu"),
                       key.tool ? QCoreApplication::translate("ShortcutsDialog", "Outils") : QCoreApplication::translate("ShortcutsDialog", "Propriétés et options d'outil")}
        .join(u'/');
}

Keymap::Keymap(const char* scope)
{
    const QSettings settings;
    for (const Key& k : all()) {
        if (qstrcmp(k.scope, scope) != 0) continue;
        const QString id = QLatin1String(k.id);
        const auto usual = defaults(k);
        const auto bound = QStringList{settings.value(QStringLiteral("shortcuts/") + id, usual.first()).toString()} +
                           settings.value(QStringLiteral("alternateShortcuts/") + id, usual.mid(1)).toStringList();
        for (const QString& text : bound) {
            const auto seq = QKeySequence::fromString(text, QKeySequence::PortableText);
            if (seq.count() != 1) continue;
            keys_.emplace_back(seq[0], id);
            if (!first_.contains(id)) first_.insert(id, theme::shownKeys(seq));
        }
    }
}

QStringList Keymap::commands(int key, Qt::KeyboardModifiers mods) const
{
    QStringList found;
    const auto look = [&](Qt::KeyboardModifiers m) {
        const QKeyCombination wanted(m, static_cast<Qt::Key>(key));
        for (const auto& [combination, id] : keys_)
            if (combination == wanted && !found.contains(id)) found << id;
    };
    mods &= ~Qt::KeypadModifier;
    look(mods);
    if (found.isEmpty() && mods == Qt::ShiftModifier) look(Qt::NoModifier);
    return found;
}

QString Keymap::shown(const char* id) const { return first_.value(QLatin1String(id)); }

QString Keymap::caption(const QString& text, const char* id) const
{
    const QString key = shown(id);
    return key.isEmpty() ? text : QStringLiteral("%1 (%2)").arg(text, key);
}

} // namespace taskspaces
