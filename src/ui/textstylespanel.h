// Panneaux Styles de caractères et Styles de paragraphes, comme ceux de Photoshop (core/textstyles.h) : la liste
// des styles (en tête « Aucun » ou « Style de paragraphe de base »), le style du calque de texte actif choisi et
// suivi de « + » s'il est remplacé ; un clic applique le style aux calques de texte sélectionnés (sans calque de
// texte : aux réglages de l'outil Texte) ; un double clic ouvre les options ; en bas Effacer le remplacement,
// Redéfinir le style d'après la sélection, Créer un style, Supprimer le style.
#pragma once

#include "core/textlayer.h"

#include <QWidget>
#include <functional>
#include <optional>
#include <string>

class QListWidget;
class QMenu;
class QToolButton;
class Session;
struct ToolState;
namespace img {
struct TextStyle;
}

class TextStylesPanel : public QWidget {
    Q_OBJECT
public:
    TextStylesPanel(ToolState* tools, bool paragraph, QWidget* parent = nullptr);
    void setSession(Session* session);
    void refresh();

    // Texte en cours de saisie : applique le style et rend vrai ; les caractères sélectionnés, dont la liste montre le style
    struct Editing {
        std::function<bool(const std::string& name)> apply;
        std::function<std::optional<img::TextContent>()> text;
    };
    void setEditing(Editing e) { editing_ = std::move(e); }

    QListWidget* list() const { return list_; }
    void applyStyle(const std::string& name);
    void clearOverride();
    void redefine();
    void createStyle();
    void deleteSelected();
    void editOptions(const std::string& name);
    void duplicateSelected();
    void fillMenu(QMenu& menu); // lignes du menu du panneau (PhotoCraft, TextStylesPanel::panel_rows)

    // La boîte des options d'un style ; faux si annulée
    static bool askOptions(QWidget* parent, bool paragraph, img::TextStyle& style, bool basic);

signals:
    void toolTextChanged(); // les réglages de l'outil Texte ont pris un style

private:
    std::string selectedName() const;
    std::vector<int> textLayers() const;

    ToolState* tools_;
    bool paragraph_;
    Editing editing_;
    Session* session_ = nullptr;
    QListWidget* list_ = nullptr;
    QToolButton *clear_ = nullptr, *redefine_ = nullptr, *new_ = nullptr, *delete_ = nullptr;
};
