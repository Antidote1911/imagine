#pragma once
// Champ d'opacité des boîtes Remplir, Contour et Atténuer
#include <QCoreApplication>
#include <QFocusEvent>
#include <QKeyEvent>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QSpinBox>
#include <QStringList>
#include <QTimer>

#include <algorithm>
#include <cmath>

// Opacité de Remplir et de Contour, règles de PhotoCraft (#14649, #17483, #17484, #19862) : un pourcentage entier de 1 à
// 100. En quittant le champ, une fraction ou une valeur hors de la plage est arrondie ou bornée, avec une alerte au nom de
// la boîte ; Entrée la laisse alors ouverte. Sans aucun chiffre, la valeur d'avant revient sans alerte.
// undotted : le champ d'Atténuer, de 0 à 100, qui lit une fraction sans sa virgule, 12,3 pour 123 (PhotoCraft #13811)
class OpacityField final : public QSpinBox {
public:
    explicit OpacityField(int value, bool undotted = false) : undotted_(undotted)
    {
        setObjectName(QStringLiteral("blendOpacity"));
        setRange(undotted ? 0 : 1, 100);
        setSuffix(QStringLiteral(" %"));
        setValue(value);
    }

protected:
    QValidator::State validate(QString& text, int& pos) const override
    {
        // Seuls les chiffres, la virgule décimale et le signe moins entrent dans le champ
        const QString allowed = QLocale().decimalPoint() + QLatin1Char('-') + suffix();
        for (qsizetype i = text.size(); i-- > 0;)
            if (!(text[i] >= QLatin1Char('0') && text[i] <= QLatin1Char('9')) && !allowed.contains(text[i])) {
                text.remove(i, 1);
                if (pos > i) --pos;
            }
        QString copy = text;
        int cursor = pos;
        return QSpinBox::validate(copy, cursor) == QValidator::Acceptable ? QValidator::Acceptable : QValidator::Intermediate;
    }
    void focusOutEvent(QFocusEvent* event) override
    {
        submit();
        QSpinBox::focusOutEvent(event);
    }
    void keyPressEvent(QKeyEvent* event) override
    {
        if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && !submit()) return;
        QSpinBox::keyPressEvent(event);
    }

private:
    bool undotted_;

    bool submit()
    {
        if (!lineEdit()->isModified()) return true;
        lineEdit()->setModified(false);
        const QString decimal = QLocale().decimalPoint();
        QString typed;
        for (const QChar c : cleanText())
            if ((c >= QLatin1Char('0') && c <= QLatin1Char('9')) || decimal.contains(c)) typed += c;
        if (undotted_) typed.remove(decimal);
        QStringList parts = typed.split(decimal);
        if (parts.join(QString()).isEmpty()) {
            setValue(value());
            return true;
        }
        // Une seconde virgule finit le nombre et fait oublier la fraction ; la valeur compte quand même comme inexacte
        const bool cut = parts.size() > 2;
        const double sign = undotted_ && cleanText().trimmed().startsWith(QLatin1Char('-')) ? -1 : 1;
        const double number = sign * (parts[0] + QLatin1Char('.') + (cut || parts.size() < 2 ? QString() : parts[1])).toDouble();
        const int kept = static_cast<int>(std::clamp(std::floor(number + 0.5), double(minimum()), double(maximum())));
        setValue(kept);
        if (!cut && number == kept) return true;
        const QString text = QCoreApplication::translate("OptionsBar", "Un entier compris entre %1 et %2 est requis. La valeur la plus proche a été insérée.")
                                 .arg(minimum()).arg(maximum());
        QTimer::singleShot(0, this, [this, text] {
            if (!window()->isVisible()) return;
            auto* box = new QMessageBox(QMessageBox::Warning, window()->windowTitle(), text, QMessageBox::Ok, window());
            box->setObjectName(QStringLiteral("opacityWarning"));
            box->setAttribute(Qt::WA_DeleteOnClose);
            box->open();
        });
        return false;
    }
};
