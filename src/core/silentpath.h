// Un fichier ou un dossier nommé par un réglage peut être sur un serveur éteint, que le système attend une vingtaine de secondes
// (PhotoCraft #33076 : crates/engine-core/src/silent_path.rs)
#pragma once

#include <chrono>
#include <functional>
#include <string>

namespace img::silentpath {

// Le chemin se lit-il sans longue attente ? Vrai aussi s'il n'existe pas. La question part dans un fil à part et s'attend
// brièvement ; un chemin resté muet est faux aussitôt aux appels suivants, et redemandé toutes les 30 s.
bool answers(const std::string& path, std::chrono::milliseconds wait = std::chrono::seconds(2));

// Attend le chemin aussi longtemps que le système, sauf s'il a déjà répondu : ce qui écrit un résultat d'après lui ne doit pas y
// mettre le réglage de départ qui le remplace
void waitFor(const std::string& path);

// Prévenu, depuis un autre fil, quand un chemin resté muet répond enfin ; une fonction vide retire celle du propriétaire
void onLateAnswer(const void* owner, std::function<void()> tell);

// Pour les essais : la question posée au système (vide : le fichier existe-t-il ?)
void setProbe(std::function<bool(const std::string&)> probe);

} // namespace img::silentpath
