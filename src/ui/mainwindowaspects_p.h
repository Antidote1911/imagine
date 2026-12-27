// Formats des pixels prédéfinis et enregistrés, communs aux documents et au menu Affichage.
#pragma once

#include <QLocale>
#include <QSettings>
#include <algorithm>
#include <cmath>
#include <utility>

namespace mainwindow {

// Affichage › Format des pixels : préréglages de Photoshop (largeur d'un pixel pour une hauteur de 1)
inline constexpr std::pair<const char*, double> kPixelAspects[] = {
    {"view.pixelAspectRatio.square", 1.0},
    {"view.pixelAspectRatio.d1DvNtsc", 0.9091},
    {"view.pixelAspectRatio.d1DvPal", 1.0940},
    {"view.pixelAspectRatio.d1DvNtscWidescreen", 1.2121},
    {"view.pixelAspectRatio.hdv1080", 1.3333},
    {"view.pixelAspectRatio.d1DvPalWidescreen", 1.4587},
    {"view.pixelAspectRatio.anamorphic2To1", 2.0},
    {"view.pixelAspectRatio.dvcproHd1080", 1.5},
};
inline constexpr const char* kSquareAspect = "view.pixelAspectRatio.square";

inline bool sameAspect(double a, double b) { return std::abs(a - b) < 0.0005; }

// La liste des formats de pixels, d'après les réglages : les préréglages supprimés, ceux que l'utilisateur a renommés, et les
// formats enregistrés dans l'ordre où ils sont arrivés. Elle est tenue par facteur : deux entrées peuvent porter le même
// nom (PhotoCraft #27908). « view/pixelAspects », l'ancienne table par nom, est écrite aussi : une version précédente la lit,
// et ce qu'elle y change l'emporte.
struct AspectList {
    QStringList deleted;
    QVariantMap renamed;
    QList<std::pair<QString, double>> saved;

    static AspectList load()
    {
        const QSettings st;
        AspectList l;
        l.deleted = st.value(QStringLiteral("view/pixelAspectsDeleted")).toStringList();
        l.renamed = st.value(QStringLiteral("view/pixelAspectsRenamed")).toMap();
        for (const QVariant& v : st.value(QStringLiteral("view/pixelAspectList")).toList())
            if (const QVariantList e = v.toList(); e.size() == 2) l.saved.append({e[0].toString(), e[1].toDouble()});
        const QVariantMap byName = st.value(QStringLiteral("view/pixelAspects")).toMap();
        if (l.byName() != byName) {
            l.saved.clear();
            for (auto it = byName.begin(); it != byName.end(); ++it) l.saved.append({it.key(), it.value().toDouble()});
        }
        return l;
    }
    QVariantMap byName() const
    {
        QVariantMap m;
        for (const auto& [name, ratio] : saved) m.insert(name, ratio);
        return m;
    }
    void store() const
    {
        QSettings st;
        QVariantList list;
        for (const auto& [name, ratio] : saved) list.append(QVariant(QVariantList{name, ratio}));
        const auto put = [&st](const char* key, const QVariant& v, bool empty) {
            if (empty) st.remove(QLatin1String(key));
            else st.setValue(QLatin1String(key), v);
        };
        put("view/pixelAspectList", list, saved.isEmpty());
        put("view/pixelAspects", byName(), saved.isEmpty());
        put("view/pixelAspectsDeleted", deleted, deleted.isEmpty());
        put("view/pixelAspectsRenamed", renamed, renamed.isEmpty());
    }
    bool shows(const char* id) const { return QLatin1String(id) == QLatin1String(kSquareAspect) || !deleted.contains(QLatin1String(id)); }
    // Un facteur déjà listé donne ce nom à son entrée, préréglages compris, sans la déplacer ; un nouveau va à la fin. Les
    // pixels carrés gardent leur nom : le facteur 1 a son entrée à part
    void keep(const QString& name, double ratio)
    {
        if (std::ranges::any_of(saved, [&](const auto& e) { return e.first == name && sameAspect(e.second, ratio); })) return;
        if (!sameAspect(ratio, 1)) {
            for (const auto& [id, factor] : kPixelAspects)
                if (sameAspect(factor, ratio) && shows(id)) {
                    renamed.insert(QLatin1String(id), name);
                    return;
                }
            for (auto& e : saved)
                if (sameAspect(e.second, ratio)) {
                    e.first = name;
                    return;
                }
        }
        saved.append({name, ratio});
    }
    static QString label(const QString& name, double ratio) { return QStringLiteral("%1 (%2)").arg(name, QLocale().toString(ratio, 'g', 6)); }
};

} // namespace mainwindow
