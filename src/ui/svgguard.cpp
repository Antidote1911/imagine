// imageio::svgTrap : quelques lignes suffisent à un SVG pour se répéter un milliard de fois (des <use>, des motifs, des masques ou des
// repères qui se contiennent), et rien n'arrête Qt une fois qu'il le dessine. Le travail se compte ici avant.
#include "imageio.h"

#include <QCoreApplication>
#include <QHash>
#include <QRegularExpression>
#include <QXmlStreamReader>

#include <zlib.h>

#include <algorithm>
#include <vector>

namespace imageio {
namespace {

constexpr qsizetype kMostPlain = 64 << 20;  // d'un SVG compressé, une fois décompressé
constexpr double kMostPacked = 2'000'000;   // éléments d'un SVG compressé
constexpr double kMostRepeats = 1'000'000;  // éléments, renvois suivis : une seconde environ, dix pour des motifs ou des repères
constexpr double kPerElement = 100;         // de plus par élément écrit : un grand dessin sans piège passe toujours
constexpr double kSurface = 20;             // un motif, un masque ou un filtre se dessine à part avant de servir
constexpr int kDeep = 512, kNested = 8;

struct Weight {
    double written = 0, drawn = 0;
};

struct Ref {
    QString id;
    double times = 1;
};

struct Node {
    double own = 0, all = -1; // all : -1 pas compté, -2 en cours
    bool surface = false, gradient = false;
    std::vector<int> inside;
    std::vector<Ref> refs;
};

struct Rule { // d'une feuille de style ; any : le sélecteur n'est pas suivi, la règle vaut pour tout
    QStringList names; // « .classe », « #id » ou « balise »
    bool any = false;
    QString body;
};

QString unescaped(const QString& css)
{
    if (!css.contains(u'\\')) return css;
    static const QRegularExpression escape(QStringLiteral("\\\\(?:([0-9a-fA-F]{1,6})\\s?|(.))"));
    QString out;
    qsizetype from = 0;
    for (const auto& m : escape.globalMatchView(css)) {
        out += QStringView(css).mid(from, m.capturedStart() - from);
        if (m.hasCaptured(1)) out += QString::fromUcs4(std::u32string{char32_t(m.capturedView(1).toUInt(nullptr, 16))}.c_str(), 1);
        else out += m.capturedView(2);
        from = m.capturedEnd();
    }
    return out + QStringView(css).mid(from);
}

// Les url(#id) d'un attribut ou d'une règle ; un repère du milieu se dessine à chaque sommet
void follow(const QString& name, const QString& value, double knots, std::vector<Ref>& refs)
{
    if (!value.contains(QLatin1String("url"), Qt::CaseInsensitive) && !value.contains(u'\\')) return;
    static const QRegularExpression url(QStringLiteral("url\\(\\s*['\"]?\\s*#([^)'\"]+)"), QRegularExpression::CaseInsensitiveOption);
    const auto add = [&](QStringView property, const QString& text) {
        property = property.trimmed();
        const bool each = property == QLatin1String("marker-mid") || property == QLatin1String("marker");
        for (const auto& m : url.globalMatchView(text)) refs.push_back({m.captured(1).trimmed(), each ? knots : 1});
    };
    const QString text = unescaped(value);
    if (!name.isEmpty()) return add(name, text);
    for (const QString& one : text.split(u';'))
        if (const auto colon = one.indexOf(u':'); colon > 0) add(QStringView(one).first(colon), one.mid(colon + 1));
}

std::vector<Rule> rulesOf(QString css)
{
    static const QRegularExpression comment(QStringLiteral("/\\*.*?\\*/"), QRegularExpression::DotMatchesEverythingOption),
        block(QStringLiteral("([^{}]*)\\{([^{}]*)\\}")), name(QStringLiteral("[.#]?[\\w-]+")), step(QStringLiteral("[\\s>+~]+"));
    css.remove(comment);
    std::vector<Rule> rules;
    for (const auto& m : block.globalMatchView(css)) {
        std::vector<Ref> refs;
        follow({}, m.captured(2), 1, refs);
        if (refs.empty()) continue;
        Rule r;
        r.body = m.captured(2);
        for (const QString& selector : m.captured(1).split(u',')) {
            const QString last = selector.trimmed().section(step, -1);
            if (last.isEmpty() || last.contains(QRegularExpression(QStringLiteral("[*\\[\\]:()\\\\@]")))) r.any = true;
            for (const auto& n : name.globalMatchView(last)) r.names << n.captured();
        }
        rules.push_back(std::move(r));
    }
    return rules;
}

// Les sommets d'un tracé, au plus : ses commandes et ses nombres
double knotsOf(QStringView path)
{
    double n = 1;
    bool number = false;
    for (const QChar c : path) {
        const bool digit = c.isDigit() || c == u'.';
        n += (digit && !number) || c.isLetter();
        number = digit;
    }
    return n;
}

QString tooMuch() { return QCoreApplication::translate("MainWindow", "ce SVG se répète trop de fois : l'ouvrir bloquerait Imagine"); }

// Un XML ne commence que par « < » ou un blanc, dans l'un des encodages que lit Qt
bool mayBeXml(const QByteArray& bytes)
{
    for (const char c : bytes) {
        if (c == '<') return true;
        if (!QByteArrayView(" \t\r\n\0\xEF\xBB\xBF\xFE\xFF", 10).contains(c)) return false;
    }
    return false;
}

QString weigh(const QByteArray& bytes, int nested, Weight& sum);

QString weighPlain(const QByteArray& text, int nested, Weight& sum, const std::vector<Rule>* given)
{
    std::vector<Node> nodes(1);
    QMultiHash<QString, int> ids;
    std::vector<int> open{0}; // un élément sans id compte avec celui qui le contient
    std::vector<Rule> rules;
    QString css;
    size_t styleAt = 0;
    double written = 0;
    QXmlStreamReader xml(text);
    while (!xml.atEnd()) {
        const auto token = xml.readNext();
        if (token == QXmlStreamReader::EndElement) {
            if (styleAt == open.size()) {
                std::ranges::move(rulesOf(css), std::back_inserter(rules));
                styleAt = 0;
                css.clear();
            }
            open.pop_back();
        }
        if (token == QXmlStreamReader::Characters) {
            if (styleAt) css += xml.text();
            else nodes[size_t(open.back())].own += double(xml.text().size()) / 200, written += double(xml.text().size()) / 200;
        }
        if (token != QXmlStreamReader::StartElement) continue;
        if (open.size() > size_t(kDeep)) return tooMuch();
        const auto attributes = xml.attributes();
        int at = -1;
        for (const QXmlStreamAttribute& a : attributes)
            if (a.name() == QLatin1String("id")) {
                if (at < 0) {
                    at = int(nodes.size());
                    nodes[size_t(open.back())].inside.push_back(at);
                    nodes.emplace_back();
                }
                ids.insert(a.value().toString(), at);
            }
        if (at < 0) at = open.back();
        const QStringView tag = xml.name();
        Node& n = nodes[size_t(at)];
        if (at != open.back()) {
            n.surface = tag == QLatin1String("pattern") || tag == QLatin1String("mask") || tag == QLatin1String("filter");
            n.gradient = tag.endsWith(QLatin1String("Gradient"));
        }
        double knots = 1, length = 0;
        for (const QXmlStreamAttribute& a : attributes)
            if (a.name() == QLatin1String("d") || a.name() == QLatin1String("points")) knots += knotsOf(a.value());
        for (const QXmlStreamAttribute& a : attributes) {
            const QStringView v = a.value();
            if (a.name() == QLatin1String("href")) {
                if (v.startsWith(u'#')) n.refs.push_back({v.mid(1).toString()});
                // Un SVG mis dans une image : Qt le lit avec celui-ci, une seule fois
                else if (const auto data = v.lastIndexOf(QLatin1String("base64,")); data >= 0 && !given && v.startsWith(QLatin1String("data:")))
                    if (const QString why = weigh(QByteArray::fromBase64(v.mid(data + 7).toLatin1()), nested + 1, sum); !why.isEmpty()) return why;
                continue;
            }
            length += double(v.size());
            follow(a.name() == QLatin1String("style") ? QString() : a.name().toString(), v.toString(), knots, n.refs);
        }
        const double own = 1 + length / 200;
        n.own += own;
        written += own;
        if (given) {
            const QStringList classes = attributes.value(QLatin1String("class")).toString().simplified().split(u' ');
            const QString id = attributes.value(QLatin1String("id")).toString();
            for (const Rule& r : *given)
                if (r.any || r.names.contains(tag) || (!id.isEmpty() && r.names.contains(u'#' + id)) || std::ranges::any_of(classes, [&](const QString& c) { return !c.isEmpty() && r.names.contains(u'.' + c); }))
                    follow({}, r.body, knots, n.refs);
        }
        open.push_back(at);
        if (tag == QLatin1String("style")) styleAt = open.size();
    }
    if (!given && !rules.empty()) return weighPlain(text, nested, sum, &rules); // les règles valent aussi pour ce qui les précède

    const double most = 2 * (kMostRepeats + kPerElement * written);
    const auto count = [&](const auto& self, int i, int depth) -> double {
        Node& n = nodes[size_t(i)];
        if (n.all >= 0) return n.all;
        if (n.all == -2) return 0; // un renvoi à soi-même, que Qt ne suit pas
        if (depth > kDeep) return most;
        n.all = -2;
        double all = n.own;
        for (const int k : n.inside) all += self(self, k, depth + 1);
        for (const Ref& r : n.refs)
            for (auto k = ids.constFind(r.id); k != ids.cend() && k.key() == r.id; ++k) {
                const Node& to = nodes[size_t(*k)];
                all += to.gradient ? 1 : r.times * (self(self, *k, depth + 1) + (to.surface ? kSurface : 0));
            }
        return nodes[size_t(i)].all = std::min(all, most);
    };
    sum.written += written;
    sum.drawn += count(count, 0, 0);
    return sum.drawn > kMostRepeats + kPerElement * sum.written ? tooMuch() : QString();
}

QString weigh(const QByteArray& bytes, int nested, Weight& sum)
{
    if (nested > kNested) return tooMuch();
    if (!bytes.startsWith("\x1f\x8b")) return mayBeXml(bytes) ? weighPlain(bytes, nested, sum, nullptr) : QString();
    bool whole = true;
    const QByteArray text = plainSvg(bytes, &whole);
    if (!mayBeXml(text)) return {};
    if (!whole) return QCoreApplication::translate("MainWindow", "ce SVG compressé dépasse 64 Mio une fois décompressé");
    const double before = sum.written;
    if (const QString why = weighPlain(text, nested, sum, nullptr); !why.isEmpty()) return why;
    return sum.written - before > kMostPacked ? tooMuch() : QString();
}

} // namespace

QByteArray plainSvg(const QByteArray& bytes, bool* whole)
{
    if (whole) *whole = true;
    if (!bytes.startsWith("\x1f\x8b")) return bytes;
    z_stream z{};
    if (inflateInit2(&z, 15 + 16) != Z_OK) return {};
    z.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(bytes.constData()));
    z.avail_in = static_cast<uInt>(std::min<qsizetype>(bytes.size(), INT_MAX));
    QByteArray out;
    // Un flux abîmé rend ce qui le précède : à Qt de le refuser
    for (int r = Z_OK; r == Z_OK;) {
        if (out.size() > kMostPlain) {
            if (whole) *whole = false;
            break;
        }
        const qsizetype have = out.size(), room = 1 << 20;
        out.resize(have + room);
        z.next_out = reinterpret_cast<Bytef*>(out.data() + have);
        z.avail_out = static_cast<uInt>(room);
        r = inflate(&z, Z_NO_FLUSH);
        out.resize(have + room - z.avail_out);
    }
    inflateEnd(&z);
    return out;
}

QString svgTrap(const QByteArray& bytes)
{
    Weight sum;
    return weigh(bytes, 0, sum);
}

} // namespace imageio
