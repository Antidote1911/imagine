// Panneaux Styles de caractères et Styles de paragraphes, comme ceux de PhotoCraft (core/textstyles.h) : la liste des
// styles (en tête « Aucun » ou « Style de paragraphe de base »), le style du texte choisi, suivi de « + » s'il est
// remplacé. Un clic applique le style en gardant les remplacements, Alt + clic les efface (sans calque de texte : aux
// réglages de l'outil Texte) ; un double clic ouvre les options du style, sous la liste pour un paragraphe, dans une boîte pour
// un style de caractère (PhotoCraft #28050) ; chaque ligne dit si le
// style fixe ce réglage ou en hérite ; en bas Effacer le remplacement, Redéfinir, Créer, Supprimer.
#pragma once

#include "core/textlayer.h"

#include <QPointer>
#include <QWidget>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

class QCheckBox;
class QDialog;
class QGridLayout;
class QLineEdit;
class QListWidget;
class QMenu;
class QToolButton;
class Session;
struct ToolState;
namespace img {
struct TextStyle;
struct TextStyles;
}

class TextStylesPanel : public QWidget {
    Q_OBJECT
public:
    TextStylesPanel(ToolState* tools, bool paragraph, QWidget* parent = nullptr);
    ~TextStylesPanel() override;
    void setSession(Session* session);
    void refresh();

    // Texte en cours de saisie : applique le style et rend vrai ; les caractères sélectionnés, dont la liste montre le style
    struct Editing {
        std::function<bool(const std::string& name, bool clear)> apply;
        std::function<bool()> clearOverrides;
        std::function<std::optional<img::TextContent>()> text;
        std::function<bool()> selected; // des caractères sont sélectionnés
        std::function<bool()> whole;    // tout le texte l'est
    };
    void setEditing(Editing e) { editing_ = std::move(e); }

    QListWidget* list() const { return list_; }
    void applyStyle(const std::string& name, bool clear = false);
    void clearOverride();
    void redefine();
    void createStyle();
    void deleteSelected();
    void loadStyles(); // menu du panneau : ceux d'un PSD ou d'un PSB
    void loadStylesFrom(const QString& path);
    // Des styles à charger portent des noms que le document a déjà : text le dit, fresh compte les autres, effect ce que font les
    // boutons. Remplacer est le choix par défaut
    enum class Duplicates : uint8_t { Replace, Skip, Cancel };
    static Duplicates askDuplicates(QWidget* parent, const QString& title, const QString& text, int fresh, const QString& effect);
    // Ces styles du document prennent ces réglages, et le texte qui les utilise suit, en une étape
    static bool replaceStyles(Session& session, bool paragraph, const std::vector<img::TextStyle>& with, const QString& label);
    void editOptions(const std::string& name); // sous la liste, ou dans une boîte ; « Aucun » n'en a pas
    void closeOptions(); // la boîte d'un style de caractère : comme Annuler
    QWidget* options() const { return options_; }
    void duplicateSelected();
    void fillMenu(QMenu& menu);
    std::function<void(QMenu&)> menuTail; // les commandes de la fenêtre, à la fin du menu du panneau

signals:
    void toolTextChanged(); // les réglages de l'outil Texte ont pris un style

    void message(const QString& text);

private:
    std::string selectedName() const;
    std::vector<std::string> selectedNames() const; // Ctrl ou Maj + clic en choisit plusieurs, pour Supprimer (PhotoCraft #31492)
    void updateButtons();
    std::vector<int> textLayers() const;
    std::vector<img::TextContent> texts() const; // le texte visé : les caractères en cours de saisie, sinon les calques
    void buildOptions();
    void showOptions();
    QWidget* buildDialog(const std::vector<QGridLayout*>& pages); // Options de style de caractère
    void acceptDialog();
    void endDialog(); // rend le document d'avant l'aperçu
    void showPreview();
    const img::TextStyles& shownStyles() const; // ceux du document, ou la copie que modifie la boîte
    double textPoints() const; // les styles gardent des pixels, comme les textes du document ; leurs champs montrent des points
    bool styleUsed(const std::string& name, bool active) const; // par un texte du document, ou du seul calque actif
    bool atCaret() const;
    void renameSelected(); // le nom se change dans sa ligne (PhotoCraft #27589)
    bool inNamedParagraphStyles(const std::vector<int>& layers) const;
    void changeOptions(const std::function<void(img::TextStyle&)>& change);

    ToolState* tools_;
    bool paragraph_;
    Editing editing_;
    Session* session_ = nullptr;
    QListWidget* list_ = nullptr;
    QWidget* options_ = nullptr;
    QLineEdit* name_ = nullptr;
    QPointer<QLineEdit> rename_;
    std::vector<std::function<void()>> fillRows_; // chaque ligne reprend l'état du style
    std::optional<std::string> open_;             // style dont les options sont ouvertes
    struct Pending;                               // la boîte d'un style de caractère en modifie une copie
    std::unique_ptr<Pending> pending_;
    QDialog* dialog_ = nullptr;
    QListWidget* pageList_ = nullptr;
    QCheckBox* preview_ = nullptr;
    bool filling_ = false;
    QToolButton *clear_ = nullptr, *redefine_ = nullptr, *new_ = nullptr, *delete_ = nullptr;
    bool overridden_ = false;
    bool oneStyle_ = false;    // il n'en a qu'un, ou aucun
    bool redefinable_ = false; // le texte visé a partout le même style nommé
};
