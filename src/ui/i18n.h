// Langue de l'interface : français (langue des sources) ou anglais (translations/imagine_en.ts).
#pragma once

#include <QString>

class QApplication;

namespace i18n {

// Langue en cours : « fr » ou « en ». Fixée au démarrage ; le français par défaut (tests).
QString language();
bool english();
void setLanguage(const QString& code);

// Langue proposée au premier lancement : le français si le système est en français, sinon l'anglais.
QString systemLanguage();

// Langue enregistrée dans les préférences (prefs/language), sinon celle du système.
QString savedLanguage();

// Installe les traducteurs de la langue enregistrée : textes d'Imagine en anglais, ou textes de Qt et des
// panneaux ancrables en français.
void install(QApplication& app);

} // namespace i18n
