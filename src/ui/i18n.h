// Langue de l'interface : français (langue des sources), anglais (translations/imagine_en.ts), ou l'une des langues de
// PhotoCraft (translations/languages, tirées de l'anglais ; un texte sans traduction reste en anglais).
#pragma once

#include <QString>
#include <QTranslator>

#include <vector>

class QApplication;

namespace i18n {

// Langue en cours : « fr », « en », « de », « pt-br »… Fixée au démarrage ; le français par défaut (tests).
QString language();
bool english(); // textes de référence en anglais : toute langue autre que le français
void setLanguage(const QString& code);

struct Language {
    QString code, name; // son nom dans sa propre langue
};
// L'ordre de la liste des préférences : l'anglais, puis les autres d'après leur nom, sans tenir compte des accents
const std::vector<Language>& languages();
// La langue proposée pour une étiquette de langue du système (« pt_PT.UTF-8 », « zh-TW ») ; vide si aucune ne convient
QString fromTag(const QString& tag);
QLocale locale(const QString& code); // nombres et dates, toujours en chiffres latins

// Le libellé avec sa lettre d'accès (Alt), celle du français ou de l'anglais ; 0 : aucune. Une autre langue n'en reçoit pas.
QString withAccessKey(const QString& label, char french, char english);

// Langue proposée au premier lancement : la première langue du système qu'Imagine propose, sinon l'anglais.
QString systemLanguage();

// Langue enregistrée dans les préférences (prefs/language), sinon celle du système.
QString savedLanguage();

// Un texte anglais dans la langue en cours, ou lui-même ; le texte rendu dure autant que le programme.
const char* fromEnglish(const char* text);
// Le texte anglais d'un texte montré dans la langue en cours ; vide s'il n'est pas au catalogue (français et anglais compris)
QString englishOf(const QString& shown);

// Les textes d'Imagine dans une langue de PhotoCraft : le texte anglais, puis sa traduction.
class CatalogTranslator : public QTranslator {
public:
    explicit CatalogTranslator(const QString& code, QObject* parent = nullptr);
    QString translate(const char* context, const char* sourceText, const char* disambiguation, int n) const override;
    bool isEmpty() const override { return false; }

private:
    QString code_;
    QTranslator english_;
};

// Rang de la forme d'un pluriel pour ce nombre, dans l'ordre des catalogues (règles CLDR)
int pluralForm(const QString& code, int n);

// Installe les traducteurs de la langue enregistrée : textes d'Imagine, puis textes de Qt et des panneaux ancrables.
void install(QApplication& app);

} // namespace i18n
