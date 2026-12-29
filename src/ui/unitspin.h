#pragma once

#include "preferences.h"
#include "toolstate.h"

#include <QDoubleSpinBox>
#include <QLineEdit>
#include <QLocale>

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <optional>
#include <utility>

// Un champ où une longueur tapée (« 40px », « 2 in », « 5cm ») se convertit à la résolution du document ; il garde son unité :
// des pixels, ou des % d'un côté (PhotoCraft #6293, #8719). La valeur exacte est gardée derrière l'arrondi affiché
class UnitSpin final : public QDoubleSpinBox {
public:
    std::function<double()> resolution; // pixels par pouce ; 72 sans elle
    std::function<double()> side;       // champ en % : les pixels de 100 %
    std::function<double()> whole;      // champ en pixels : ceux de 100 %, quand un pourcentage tapé y est permis
    bool trimmed = false;               // sans les zéros de la fin
    bool blank = false;                 // le champ grisé ne montre rien
    std::function<void(int)> unitTyped; // une valeur tapée avec une autre unité que celle montrée
    // Champ en pixels : l'unité montrée (Preferences::unitPixels ; 6 : % de whole). La valeur reste en pixels
    void setUnit(int unit)
    {
        unit_ = std::clamp(unit, 0, 6);
        setSuffix(unit_ == 6 ? QStringLiteral(" %") : CropSettings::unitSuffix(unit_));
        setSingleStep(side ? 1 : per() * (unit_ == 1 ? 0.1 : 1));
    }
    int unit() const { return unit_; }
    bool keepsPercent = false; // un pourcentage tapé reste en %, une autre unité tapée ensuite l'y remplace
    void showDecimals(int decimals) { shown_ = decimals; }
    bool sums = false;                  // un calcul sur des longueurs s'y tape aussi (PhotoCraft #10440)

    // Le résultat d'un calcul tapé, en pixels ; un champ en % d'un côté n'en lit que les nombres (PhotoCraft #2252)
    std::optional<double> calculated(const QString& text) const { return side ? std::nullopt : sum(text); }

    explicit UnitSpin(int decimals) : shown_(decimals)
    {
        setDecimals(6);
        connect(lineEdit(), &QLineEdit::textEdited, this, [this](const QString& text) { typed_ = typedUnit(text); }); // le champ réécrit ensuite son texte
        connect(this, &QAbstractSpinBox::editingFinished, this, [this] {
            const auto typed = std::exchange(typed_, std::nullopt);
            if (keepsPercent && typed && *typed != unit_ && (*typed == 6 || unit_ == 6)) setUnit(*typed);
            if (unitTyped && typed) unitTyped(*typed);
        });
    }
    QString textFromValue(double v) const override
    {
        if (blank) return {};
        QLocale numbers = locale();
        numbers.setNumberOptions(QLocale::OmitGroupSeparator);
        QString text = numbers.toString(v / per(), 'f', unit_ ? std::max(shown_, Preferences::unitDecimals(unit_)) : shown_);
        while (trimmed && text.contains(numbers.decimalPoint()) && (text.endsWith(QLatin1Char('0')) || text.endsWith(numbers.decimalPoint()))) text.chop(1);
        return text;
    }

protected:
    QValidator::State validate(QString& text, int& pos) const override
    {
        if (length(text)) return QValidator::Acceptable;
        const auto state = QDoubleSpinBox::validate(text, pos);
        return state == QValidator::Invalid ? QValidator::Intermediate : state;
    }
    double valueFromText(const QString& text) const override
    {
        if (number(text) == textFromValue(value())) return value(); // l'arrondi laissé tel quel ne change rien
        const auto v = length(text);
        return std::clamp(v ? *v : QDoubleSpinBox::valueFromText(text) * per(), minimum(), maximum());
    }

private:
    int shown_, unit_ = 0;
    std::optional<int> typed_; // l'unité tapée en dernier
    double per() const // les pixels d'une unité montrée
    {
        if (side || !unit_) return 1;
        const double px = Preferences::unitPixels(unit_, whole ? whole() : 0, std::max(1.0, resolution ? resolution() : 72.0));
        return std::abs(px) > 1e-9 ? px : 1;
    }
    struct Term {
        double value;
        int unit; // de CropSettings, -1 : un nombre seul, kPercent : une part de l'image
    };
    static constexpr int kPercent = 100;
    std::optional<double> toPixels(const Term& t) const
    {
        if (t.unit == kPercent) return whole ? std::optional(t.value * whole() / 100) : std::nullopt;
        return t.unit < 0 ? t.value * per() : t.value * Preferences::unitPixels(t.unit, 0, std::max(1.0, resolution ? resolution() : 72.0));
    }
    static std::optional<Term> term(QString text)
    {
        text = text.trimmed();
        const bool percent = text.endsWith(QLatin1Char('%'));
        const CropLength l = CropSettings::parseLength(percent ? text.chopped(1) : text, -1);
        if (std::isnan(l.value) || (percent && l.unit >= 0)) return std::nullopt;
        return Term{l.value, percent ? kPercent : l.unit};
    }
    // « 100% / 3 », « 100% - 50px », « 1in + 10 » : × et ÷ d'abord, par un nombre seul ; un nombre ajouté ou retiré prend l'unité
    // du premier. nullopt : pas un calcul
    std::optional<double> sum(QString text) const
    {
        if (const QString own = suffix(); !own.isEmpty() && text.endsWith(own)) text.chop(own.size());
        text = text.trimmed();
        QList<QChar> ops;
        QStringList parts{QString()};
        for (const QChar c : std::as_const(text)) {
            const bool sign = c == QLatin1Char('+') || c == QLatin1Char('-'), blank = parts.back().trimmed().isEmpty();
            if ((sign && !blank) || c == QLatin1Char('*') || c == QLatin1Char('/')) {
                ops << c;
                parts << QString();
            } else {
                parts.back() += c;
            }
        }
        if (ops.isEmpty()) return std::nullopt;
        const auto first = term(parts.front());
        if (!first) return std::nullopt;
        double total = 0, sign = 1;
        Term now = *first;
        const auto close = [&] {
            if (now.unit < 0) now.unit = first->unit;
            const auto px = toPixels(now);
            total += px ? sign * *px : std::numeric_limits<double>::quiet_NaN();
        };
        for (qsizetype i = 0; i < ops.size(); ++i) {
            const auto next = term(parts[i + 1]);
            if (!next) return std::nullopt;
            if (ops[i] == QLatin1Char('*')) {
                if (now.unit >= 0 && next->unit >= 0) return std::nullopt;
                now = {now.value * next->value, std::max(now.unit, next->unit)};
            } else if (ops[i] == QLatin1Char('/')) {
                if (next->unit >= 0 || next->value == 0) return std::nullopt;
                now.value /= next->value;
            } else {
                close();
                sign = ops[i] == QLatin1Char('-') ? -1 : 1;
                now = *next;
            }
        }
        close();
        return std::isfinite(total) ? std::optional(total) : std::nullopt;
    }
    std::optional<int> typedUnit(const QString& text) const
    {
        std::optional<int> unit;
        length(text, &unit);
        return unit;
    }
    QString number(const QString& text) const // sans l'unité du champ, que la sélection laisse derrière ce qui est tapé
    {
        const QString t = text.trimmed(), own = suffix().trimmed();
        return !own.isEmpty() && t.endsWith(own) ? t.chopped(own.size()).trimmed() : t;
    }
    std::optional<double> length(const QString& text, std::optional<int>* unit = nullptr) const // la valeur du champ, si une unité est tapée
    {
        if (sums)
            if (const auto v = sum(text)) return v;
        if (const QString n = number(text); whole && n.endsWith(QLatin1Char('%'))) {
            const CropLength part = CropSettings::parseLength(n.chopped(1), 0);
            if (std::isnan(part.value)) return std::nullopt;
            if (unit) *unit = 6;
            return shown(part.value * whole() / 100);
        }
        CropLength l = CropSettings::parseLength(number(text), -1);
        if (l.unit < 0) l = CropSettings::parseLength(text, -1); // « 40px » dans un champ en pixels
        if (l.unit < 0 || std::isnan(l.value)) return std::nullopt;
        if (unit) *unit = l.unit;
        return shown(l.value * Preferences::unitPixels(l.unit, 0, std::max(1.0, resolution ? resolution() : 72.0)));
    }
    std::optional<double> shown(double px) const // ces pixels, dans l'unité du champ
    {
        if (!side) return px;
        const double full = std::abs(side());
        return full > 1e-9 && std::isfinite(px / full) ? std::optional(px * 100 / full) : std::nullopt;
    }
};
