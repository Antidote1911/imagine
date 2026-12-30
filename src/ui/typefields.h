// Champs communs au panneau Caractère et à la barre d'options des outils Texte.
#pragma once

#include <QDoubleSpinBox>
#include <QFontComboBox>
#include <QString>
#include <QStringList>

#include <atomic>
#include <functional>
#include <optional>
#include <thread>

class QCheckBox;
class QLabel;
class QComboBox;
class QCompleter;
class QWidget;
struct ToolState;

namespace TypeFields {

struct SizeEntry {
    std::optional<double> points;
    QString warning;
    void warn(QWidget* parent) const;
};

// Les mesures de texte restent en points. L'unité ne change que leur affichage et la saisie sans suffixe.
struct Units {
    int kind = 0; // 0 points, 1 pixels, 2 millimètres
    double dpi = 72;
    double points = 72; // points par pouce : 72, ou 72,27 (Préférences › Unités et règles › Taille Point/Pica)
    double scale() const;
    QString suffix() const;
    QString format(double points) const;
    void choices(QComboBox* box, int first, double maximum) const;
    std::optional<double> readLength(const QComboBox* box) const;
    // cents : au centième de point avant le contrôle des bornes, comme le montre la barre d'options (PhotoCraft #28398)
    SizeEntry readSize(const QComboBox* box, bool cents = false) const;
    double atEnd(double length, double low, double high) const;
    SizeEntry outOfRange(double points = 0, double low = 0.01, double high = 1296) const; // la borne la plus proche et son alerte
    bool operator==(const Units&) const = default;
};

QString invalidEntry(const QString& low, const QString& high); // « Saisie numérique incorrecte… »
QString rangeWarning(const QString& low, const QString& high); // « Une valeur comprise entre… »

// Un champ où tout se tape : un nombre hors plage donne la borne la plus proche et l'alerte le dit, une fois (PhotoCraft #17864)
class LimitSpin final : public QDoubleSpinBox {
public:
    bool alertUnit = true;     // l'alerte nomme l'unité des bornes
    bool alerts = true;        // sinon la borne se pose sans un mot
    bool alertEmpty = false;   // un champ vidé reprend sa valeur et l'alerte le dit
    mutable bool owed = false; // une alerte attend d'être montrée
    std::optional<double> least; // la borne du bas quand le minimum ne montre qu'un champ vide
    QValidator::State validate(QString& text, int& pos) const override;
    void fixup(QString& text) const override;

private:
    void warn(const QString& warning) const;
    std::optional<double> outside(QString text) const;
};

// La police du texte visé manque : sa famille et son style se montrent entre crochets (PhotoCraft #18327) ; pas les réglages de
// l'outil, ni un choix qui mêle des polices
bool missingFont(const ToolState& tools);
QString familyText(const ToolState& tools, const QString& family); // vide : plusieurs familles
void showMissingStyle(QComboBox* box, const ToolState& tools);     // le style entre crochets, sans rien d'autre à choisir

// Le menu des familles : les dernières choisies en tête, la plus récente d'abord, et chacune encore à sa place plus bas
// (PhotoCraft #9160, #17343). Les lignes de tête n'existent que le temps du menu
// La frappe cherche une police : une liste « Famille Style » où chaque mot tapé se trouve. Une ligne choisie donne les deux ;
// Entrée prend la première, ou la famille seule quand son nom est tapé en entier (PhotoCraft #17345)
class FamilyBox final : public QFontComboBox {
public:
    explicit FamilyBox(QWidget* parent = nullptr);
    ~FamilyBox() override;
    void showPopup() override;
    void hidePopup() override;
    std::function<void(const QString& family, const QString& style)> facePicked; // un choix de la recherche
    QCompleter* search() const { return search_; }
    static QStringList foundFaces(const QString& typed); // « Famille\tStyle »

protected:
    bool event(QEvent* e) override;
    bool eventFilter(QObject* o, QEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;
    void wheelEvent(QWheelEvent* e) override;
    void focusOutEvent(QFocusEvent* e) override;

private:
    void dropRecents();
    void showHead(const QStringList& families); // des lignes de tête, sous un trait
    void showRecents();
    void placeLine();
    void showSimilar(bool on);
    void stopSearch();
    static void noteRecent(const QString& family);
    void pickFace(const QString& face);
    bool enterPicks(); // Entrée après une frappe
    QCompleter* search_;
    bool typed_ = false; // le texte du champ est une recherche
    bool edited_ = false; // le prochain changement du champ vient de la frappe
    QString before_; // la famille montrée avant la recherche : une frappe sans réponse la rend
    QStringList recents_; // les lignes de tête du moment
    // Afficher les polices similaires (PhotoCraft #17347) : à la famille survolée en dernier, sinon à celle du texte. La liste ne
    // montre alors qu'elles, jusqu'à la fermeture du menu
    QCheckBox* similar_;
    QLabel* similarTo_;
    QString under_;
    bool onlyHead_ = false; // les autres lignes sont masquées
    std::thread finder_;
    int searches_ = 0; // la réponse d'une recherche remplacée ne compte pas
    std::atomic<bool> cancel_{false};
    QWidget* foot_;       // la case, sous la liste
    QWidget* line_;       // le trait qui les sépare de la liste
    bool stepping_ = false; // une flèche ou la molette passe d'une famille à l'autre : ce n'est pas un choix
};

// Le survol ne valide rien. Une famille vide met fin à l'aperçu.
void watchFamily(QFontComboBox* box, std::function<void()> restore, std::function<void(const QString&)> preview);

} // namespace TypeFields
