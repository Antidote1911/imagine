// Motifs de l'application (intégrés, puis ceux de « Utiliser comme motif ») et leur liste par groupes : panneau
// Motifs, sélecteurs de motif de la barre d'options et de la boîte Remplir.
#pragma once

#include "core/pattern.h"

#include <QIcon>
#include <QObject>
#include <QTreeWidget>

#include <functional>

class QMenu;
class QMimeData;

// Bibliothèque commune à toutes les fenêtres ; les motifs ajoutés vont dans le dernier groupe, « Mes motifs »
class PatternLibrary : public QObject {
    Q_OBJECT
public:
    static PatternLibrary& instance();
    const std::vector<img::PatternGroup>& groups() const { return groups_; }
    const img::Pattern* find(const std::string& name) const;
    // Juste après le motif d'identifiant after, dans son groupe ; sans lui, à la fin de « Mes motifs ». Rend son identifiant
    std::string add(img::Pattern pattern, const std::string& after = {});
    // Gestionnaire des paramètres prédéfinis : les motifs numérotés dans l'ordre de la liste, groupes à la suite ; un
    // groupe vidé disparaît
    QStringList names() const;
    void rename(int index, const QString& name);
    void remove(int index);
    void removeSelected(const QList<int>& indices);
    int moveGroup(int group, int before); // son nouveau rang, −1 si rien ne bouge
    void reset();
    void appendDefaults(); // remet les motifs intégrés qui manquent, dans leurs groupes
    void reload(); // relire la bibliothèque sur disque
    bool importFile(const QString& path, QString& error);
    bool exportFile(const QString& path, const QList<int>& indices, QString& error) const;
    bool askImport(QWidget* parent);
    void askExport(QWidget* parent, const QList<int>& indices) const;

signals:
    void changed();
    void renamed(const img::Pattern& previous, const QString& name);
    void storageError(const QString& message);

private:
    PatternLibrary();
    bool save() const;
    std::vector<img::PatternGroup> groups_;
};

// Un carreau dans sa forme, centré (PhotoCraft #31105) ; tiled : un champ fermé, rempli du motif répété
QIcon patternIcon(const img::Pattern& pattern, QSize size, bool tiled = false);

class PatternPicker : public QTreeWidget {
    Q_OBJECT
public:
    explicit PatternPicker(QWidget* parent = nullptr);
    void choose(int group, int index); // pour les tests
    void showPattern(const img::Pattern& pattern); // le sélectionne dans la liste, sans rien émettre
    void enableLibraryActions(); // panneau Motifs
    void fillMenu(QMenu& menu);
    void offerNew(std::function<bool()> enabled) { canDefine_ = std::move(enabled); } // « Nouveau motif… » : Utiliser comme motif
    void deleteSelected(); // après question
    bool hasSelectedPatterns() const { return !selectedPatterns().isEmpty(); }
    std::string selectedId() const; // du seul motif choisi, vide sinon
    // Panneau Motifs : un motif se glisse sur l'image, qui le dépose (CanvasWidget, Session::dropPattern)
    static constexpr const char* kMime = "application/x-imagine-pattern";
    static const img::Pattern* presetFromMime(const QMimeData* data);

signals:
    void chosen(const img::Pattern& pattern);
    void newRequested();

protected:
    QStringList mimeTypes() const override;
    bool dropMimeData(QTreeWidgetItem* parent, int index, const QMimeData* data, Qt::DropAction action) override;
    QMimeData* mimeData(const QList<QTreeWidgetItem*>& items) const override;

private:
    bool event(QEvent* e) override;
    bool libraryActions_ = false;
    std::function<bool()> canDefine_;
    void rebuild();
    QList<int> selectedPatterns() const;
    void renameSelected();
};
