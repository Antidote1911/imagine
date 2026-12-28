#pragma once

#include "preferences.h"
#include "toolstate.h"

#include <QDoubleSpinBox>
#include <QLocale>

#include <algorithm>
#include <cmath>
#include <functional>
#include <optional>

// Un champ où une longueur tapée (« 40px », « 2 in », « 5cm ») se convertit à la résolution du document ; il garde son unité :
// des pixels, ou des % d'un côté (PhotoCraft #6293, #8719). La valeur exacte est gardée derrière l'arrondi affiché
class UnitSpin final : public QDoubleSpinBox {
public:
    std::function<double()> resolution; // pixels par pouce ; 72 sans elle
    std::function<double()> side;       // champ en % : les pixels de 100 %
    std::function<double()> whole;      // champ en pixels : ceux de 100 %, quand un pourcentage tapé y est permis
    bool trimmed = false;               // sans les zéros de la fin
    // Champ en pixels : l'unité montrée (Preferences::unitPixels ; 6 : % de whole). La valeur reste en pixels
    void setUnit(int unit)
    {
        unit_ = std::clamp(unit, 0, 6);
        setSuffix(unit_ == 6 ? QStringLiteral(" %") : CropSettings::unitSuffix(unit_));
        setSingleStep(side ? 1 : per() * (unit_ == 1 ? 0.1 : 1));
    }
    int unit() const { return unit_; }
    void showDecimals(int decimals) { shown_ = decimals; }

    explicit UnitSpin(int decimals) : shown_(decimals) { setDecimals(6); }
    QString textFromValue(double v) const override
    {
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
    double per() const // les pixels d'une unité montrée
    {
        if (side || !unit_) return 1;
        const double px = Preferences::unitPixels(unit_, whole ? whole() : 0, std::max(1.0, resolution ? resolution() : 72.0));
        return std::abs(px) > 1e-9 ? px : 1;
    }
    QString number(const QString& text) const // sans l'unité du champ, que la sélection laisse derrière ce qui est tapé
    {
        const QString t = text.trimmed(), own = suffix().trimmed();
        return !own.isEmpty() && t.endsWith(own) ? t.chopped(own.size()).trimmed() : t;
    }
    std::optional<double> length(const QString& text) const // la valeur du champ, si une unité est tapée
    {
        if (const QString n = number(text); whole && n.endsWith(QLatin1Char('%'))) {
            const CropLength part = CropSettings::parseLength(n.chopped(1), 0);
            return std::isnan(part.value) ? std::nullopt : std::optional(part.value * whole() / 100);
        }
        CropLength l = CropSettings::parseLength(number(text), -1);
        if (l.unit < 0) l = CropSettings::parseLength(text, -1); // « 40px » dans un champ en pixels
        if (l.unit < 0 || std::isnan(l.value)) return std::nullopt;
        const double px = l.value * Preferences::unitPixels(l.unit, 0, std::max(1.0, resolution ? resolution() : 72.0));
        if (!side) return px;
        const double full = std::abs(side());
        return full > 1e-9 && std::isfinite(px / full) ? std::optional(px * 100 / full) : std::nullopt;
    }
};
