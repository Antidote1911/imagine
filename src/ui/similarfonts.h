// « Afficher les polices similaires » du menu des familles (PhotoCraft #17347). Pas de modèle appris : quelques caractères révélateurs
// sont dessinés dans la police de chaque famille et comparés un à un, comme pour la Correspondance de police (core/matchfont.h).
#pragma once

#include <QStringList>

#include <atomic>

namespace similarfonts {

constexpr qsizetype kMost = 20;
// Les familles installées les plus proches de reference, la plus proche d'abord, sans elle ; vide si elle n'a pas ces caractères,
// ou si cancel. Lent la première fois (quelques millisecondes par famille), gardé ensuite. Sur n'importe quel fil
QStringList nearest(const QString& reference, const std::atomic<bool>& cancel);

} // namespace similarfonts
