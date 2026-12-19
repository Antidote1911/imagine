#include "aboutdialog.h"

#include "glview.h"
#include "i18n.h"
#include "icons.h"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDirIterator>
#include <QFile>
#include <QFocusEvent>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLocale>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPolygon>
#include <QRegion>
#include <QPushButton>
#include <QScreen>
#include <QSettings>
#include <QSysInfo>
#include <QTabWidget>
#include <QTextBrowser>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>

#include <array>
#include <cmath>

namespace {

// Le thorax, l'abdomen et les antennes restent fixes. Chaque aile se replie autour de l'axe du corps.
class Butterfly : public QLabel {
public:
    explicit Butterfly(QWidget* parent) : QLabel(parent)
    {
        setObjectName(QStringLiteral("aboutButterfly"));
        setFixedSize(kButterfly, kButterfly);
        wings_ = QImage(QStringLiteral(":/app/imagine-512.png")).convertToFormat(QImage::Format_ARGB32_Premultiplied);
        body_ = QImage(wings_.size(), wings_.format());
        frames_[0] = scaledFrame(wings_, devicePixelRatioF());
        frames_[kFirst] = frames_[0];
        setPixmap(frames_[0]);

        // Détourage sur l'icône 512 px. Retirer aussi les bords semi-transparents des antennes.
        const QRegion fixed(QPolygon{{154, 44}, {292, 44}, {286, 145}, {275, 187}, {284, 195}, {289, 204}, {293, 220},
                                     {301, 236}, {318, 261}, {328, 289}, {321, 305}, {295, 289}, {282, 240}, {277, 232},
                                     {266, 222}, {259, 215}, {255, 202}, {248, 192}, {218, 164}, {154, 135}});
        body_.fill(Qt::transparent);
        QPainter p(&body_);
        p.setClipRegion(fixed);
        p.drawImage(0, 0, wings_);
        p.end();
        QPainter cut(&wings_);
        cut.setClipRegion(fixed);
        cut.setCompositionMode(QPainter::CompositionMode_Clear);
        cut.fillRect(wings_.rect(), Qt::transparent);

        // Un grand battement, un second plus court, puis une pause ailes ouvertes.
        // Calculer les images au fil du premier cycle pour ne pas retarder l'ouverture de la boîte.
        auto* timer = new QTimer(this);
        timer->setObjectName(QStringLiteral("aboutWings"));
        timer->setTimerType(Qt::PreciseTimer);
        connect(timer, &QTimer::timeout, this, [this, timer, k = 0]() mutable {
            k = (k + 1) % (kFirst + kSecond);
            QPixmap& frame = frames_[k];
            if (frame.isNull()) {
                const bool first = k < kFirst;
                const double phase = first ? double(k) / kFirst : double(k - kFirst) / kSecond;
                frame = pose(phase, first ? 1.18 : 0.87, devicePixelRatioF());
            }
            setPixmap(frame);
            if (k == 0) timer->setInterval(1450);
            if (k == 1) timer->setInterval(kInterval);
        });
        timer->start(kInterval);
    }

private:
    static constexpr int kButterfly = 88, kFirst = 28, kSecond = 22, kInterval = 16;
    QImage body_, wings_;
    std::array<QPixmap, kFirst + kSecond> frames_;

    static QPixmap scaledFrame(const QImage& image, qreal dpr)
    {
        auto pixmap = QPixmap::fromImage(image.scaledToWidth(qRound(kButterfly * dpr), Qt::SmoothTransformation));
        pixmap.setDevicePixelRatio(dpr);
        return pixmap;
    }

    QPixmap pose(double phase, double amplitude, qreal dpr) const
    {
        // Intégrer le profil en partant du corps. Le bord extérieur suit la base avec un léger retard.
        // Pour chaque distance projetée, retenir la position sur l'aile, sa hauteur et la lumière qu'elle reçoit.
        constexpr int span = 300, precision = 4;
        constexpr double distance = 2100;
        struct Slice {
            float radius = 0, height = 0;
            int light = 0;
        };
        std::array<Slice, 2 * span * precision> profile{};
        const double beat = std::sin(M_PI * phase);
        for (int side : {-1, 1}) {
            double radius = 0, height = 0;
            int next = 0;
            for (int i = 0; i < span * precision; ++i) {
                const double r = double(i) / precision;
                const double t = phase + (0.09 - 0.18 * r / span + side * 0.012) * beat;
                const double angle = amplitude * std::sin(M_PI * t);
                const double width = std::cos(angle);
                const double projected = (radius - side * 0.14 * height) / (1 - height / distance);
                const int light = int(256 * (1 - (0.30 - side * 0.12) * (1 - width)));
                while (next <= projected * precision && next < span * precision) {
                    profile[span * precision + (side < 0 ? -1 - next : next)] = {float(side * r), float(height), light};
                    ++next;
                }
                radius += width / precision;
                height += std::sin(angle) / precision;
            }
        }

        // L'aile avance en montant et revient par un arc différent à la descente.
        const double sweep = 0.075 + 0.095 * std::cos(M_PI * phase);
        constexpr double pivotX = 273, pivotY = 206;
        const double ax = std::sin(29 * M_PI / 180), ay = std::cos(29 * M_PI / 180);
        QImage frame(body_.size(), body_.format());
        frame.fill(Qt::transparent);
        for (int y = 0; y < frame.height(); ++y) {
            QRgb* line = reinterpret_cast<QRgb*>(frame.scanLine(y));
            for (int x = 0; x < frame.width(); ++x) {
                const double dx = x + 0.5 - pivotX, dy = y + 0.5 - pivotY;
                const int index = int((span + ay * dx - ax * dy) * precision);
                if (index < 0 || index >= int(profile.size())) continue;
                const auto& s = profile[index];
                if (!s.light) continue;
                const double u = (ax * dx + ay * dy) * (1 - s.height / distance) + s.height * sweep;
                const int sx = int(pivotX + ax * u + ay * s.radius);
                const int sy = int(pivotY + ay * u - ax * s.radius);
                if (!wings_.valid(sx, sy)) continue;
                const QRgb c = reinterpret_cast<const QRgb*>(wings_.constScanLine(sy))[sx];
                line[x] = qRgba(qRed(c) * s.light >> 8, qGreen(c) * s.light >> 8, qBlue(c) * s.light >> 8, qAlpha(c));
            }
        }
        QPainter(&frame).drawImage(0, 0, body_);
        return scaledFrame(frame, dpr);
    }
};

// Pastille verte (accélération active) ou grise
QPixmap dot(bool on, qreal dpr)
{
    QPixmap px(QSize(12, 12) * dpr);
    px.setDevicePixelRatio(dpr);
    px.fill(Qt::transparent);
    QPainter p(&px);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(on ? QColor(63, 202, 80) : QColor(128, 128, 128));
    p.drawEllipse(QRectF(1, 1, 10, 10));
    return px;
}

QString compiler()
{
#if defined(__clang__)
    return QStringLiteral("Clang %1.%2.%3").arg(__clang_major__).arg(__clang_minor__).arg(__clang_patchlevel__);
#elif defined(__GNUC__)
    return QStringLiteral("GCC %1.%2.%3").arg(__GNUC__).arg(__GNUC_MINOR__).arg(__GNUC_PATCHLEVEL__);
#elif defined(_MSC_VER)
    return QStringLiteral("MSVC %1").arg(_MSC_VER);
#else
    return QStringLiteral("?");
#endif
}

struct Graphics {
    bool accelerated = false;
    QString rendering, card;
};

// GlView::description() : « OpenGL ES 3.2, NVIDIA GeForce … »
Graphics graphics()
{
    Graphics g;
    g.accelerated = GlView::available();
    if (g.accelerated) {
        const QString d = GlView::description();
        const qsizetype comma = d.indexOf(QStringLiteral(", "));
        g.rendering = comma < 0 ? d : d.left(comma);
        g.card = comma < 0 ? QString() : d.mid(comma + 2);
    } else {
        g.rendering = AboutDialog::tr("QPainter (processeur)");
    }
    if (g.card.isEmpty()) g.card = AboutDialog::tr("Inconnue");
    return g;
}

using Rows = QList<QPair<QString, QString>>;

Rows systemRows()
{
    const QScreen* screen = QGuiApplication::primaryScreen();
    Rows rows = {
        {AboutDialog::tr("Système"), QSysInfo::prettyProductName()},
        {AboutDialog::tr("Noyau"), QSysInfo::kernelType() + QLatin1Char(' ') + QSysInfo::kernelVersion()},
        {AboutDialog::tr("Architecture"), QSysInfo::currentCpuArchitecture()},
        {AboutDialog::tr("Processeurs logiques"), QString::number(QThread::idealThreadCount())},
        {AboutDialog::tr("Qt"), AboutDialog::tr("%1 (compilé avec %2)").arg(QString::fromLatin1(qVersion()), QStringLiteral(QT_VERSION_STR))},
        {AboutDialog::tr("Compilateur"), compiler()},
        {AboutDialog::tr("Plateforme graphique"), QGuiApplication::platformName()},
    };
    if (screen)
        rows.append({AboutDialog::tr("Écran principal"), AboutDialog::tr("%1 × %2, échelle %3")
                                                            .arg(screen->size().width())
                                                            .arg(screen->size().height())
                                                            .arg(QLocale().toString(screen->devicePixelRatio()))});
    rows.append({AboutDialog::tr("Langue"), QLocale().name()});
    rows.append({AboutDialog::tr("Réglages"), QSettings().fileName()});
    return rows;
}

// Les informations longues (chemin des réglages, modèle de carte) restent sélectionnables
// et passent à la ligne sans imposer leur largeur à la boîte.
QTextBrowser* systemDetails(const Rows& rows)
{
    auto* details = new QTextBrowser;
    details->setObjectName(QStringLiteral("aboutSystem"));
    details->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    QString html = QStringLiteral("<table width=\"100%\" cellspacing=\"0\" cellpadding=\"2\">");
    for (const auto& [name, value] : rows)
        html += QStringLiteral("<tr><td nowrap><font color=\"#bcbcbc\">%1</font>&nbsp;&nbsp;&nbsp;</td><td>%2</td></tr>")
                    .arg(name.toHtmlEscaped(), value.toHtmlEscaped());
    details->setHtml(html + QStringLiteral("</table>"));
    return details;
}

// Un seul lien par libellé. Tab doit atteindre le lien directement, sans un premier arrêt
// invisible sur le libellé où Entrée fermerait la boîte.
class LinkLabel : public QLabel {
protected:
    void focusInEvent(QFocusEvent* event) override
    {
        QLabel::focusInEvent(event);
        if (event->reason() == Qt::TabFocusReason || event->reason() == Qt::BacktabFocusReason)
            QLabel::focusNextPrevChild(event->reason() == Qt::TabFocusReason);
    }

    // Le lien est déjà sélectionné. Tab et Maj + Tab passent au widget voisin.
    bool focusNextPrevChild(bool next) override { return QWidget::focusNextPrevChild(next); }
};

QLabel* link(const char* name, const QString& text, const QString& url)
{
    auto* label = new LinkLabel;
    label->setObjectName(QLatin1String(name));
    label->setText(QStringLiteral("<a href=\"%1\" style=\"color:#78baff\">%2</a>").arg(url.toHtmlEscaped(), text.toHtmlEscaped()));
    label->setToolTip(url);
    label->setTextInteractionFlags(Qt::LinksAccessibleByMouse | Qt::LinksAccessibleByKeyboard);
    label->setOpenExternalLinks(true);
    label->setFocusPolicy(Qt::TabFocus);
    return label;
}

const QString kGithub = QStringLiteral("https://github.com/Antidote1911/imagine");
const QString kPhotoCraft = QStringLiteral("https://github.com/storytold/photocraft");

} // namespace

AboutDialog::AboutDialog(QWidget* parent) : QDialog(parent)
{
    setObjectName(QStringLiteral("aboutBox"));
    setWindowTitle(tr("À propos d'Imagine"));
    setWindowIcon(QIcon(QStringLiteral(":/app/imagine-32.png")));
    setStyleSheet(QStringLiteral(
        "#aboutBox { background: #282828; }"
        "QLabel { color: #dedede; }"
        "#aboutTitle { color: #fafafa; font-size: 32px; font-weight: 700; }"
        "#aboutVersion { color: #c3c3c3; font-size: 13px; }"
        "#aboutTagline { color: #d2d2d2; font-size: 14px; }"
        "#aboutTech, QTextBrowser, QPlainTextEdit { background: #303030; color: #e6e6e6;"
        "  border: 1px solid #474747; border-radius: 4px; }"
        "#aboutTech QLabel { background: transparent; }"
        "#aboutTech QLabel[caption=true], #aboutLegal { color: #bcbcbc; }"
        "QTabWidget::pane { border: none; border-top: 1px solid #474747; }"
        "QTabBar { background: #282828; }"
        "QTabBar::tab { background: transparent; color: #c3c3c3; border: none; border-bottom: 2px solid transparent;"
        "  margin: 0; padding: 6px 12px; font-size: 13px; }"
        "QTabBar::tab:selected { color: white; border-bottom-color: #459cff; }"
        "QTabBar::tab:hover:!selected { background: #343434; color: white; }"
        "#aboutFooterRule { background: #474747; }"
        "#aboutCopy, #aboutClose { color: #e6e6e6; border: 1px solid #757575; border-radius: 4px;"
        "  padding: 5px 12px; font-size: 13px; background: transparent; }"
        "#aboutCopy:hover { background: #3b3b3b; color: white; }"
        "#aboutClose { background: #126bd1; color: white; border-color: #126bd1; padding: 5px 24px; }"
        "#aboutClose:hover { background: #217de5; }"
        "#aboutClose:focus, #aboutCopy:focus { border-color: #65adff; }"));

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 10, 0, 12);
    root->setSpacing(0);

    // En-tête
    auto* header = new QHBoxLayout;
    header->setContentsMargins(18, 0, 18, 8);
    header->setSpacing(16);
    const qreal dpr = devicePixelRatioF();
    header->addStretch();
    header->addWidget(new Butterfly(this));
    auto* names = new QVBoxLayout;
    names->setSpacing(2);
    auto* title = new QLabel(QStringLiteral("Imagine"));
    title->setObjectName(QStringLiteral("aboutTitle"));
    auto* version = new QLabel(tr("Version %1").arg(QApplication::applicationVersion()));
    version->setObjectName(QStringLiteral("aboutVersion"));
    version->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto* tagline = new QLabel(tr("Éditeur d'images libre et open source"));
    tagline->setObjectName(QStringLiteral("aboutTagline"));
    names->addStretch();
    auto* identity = new QHBoxLayout;
    identity->setSpacing(12);
    identity->addWidget(title, 0, Qt::AlignBaseline);
    identity->addWidget(version, 0, Qt::AlignBaseline);
    identity->addStretch();
    names->addLayout(identity);
    names->addWidget(tagline);
    names->addStretch();
    header->addLayout(names);
    header->addStretch();
    root->addLayout(header);

    // ---------------------------------------------------------------- onglets
    auto* tabs = new QTabWidget;
    tabs->setObjectName(QStringLiteral("aboutTabs"));
    tabs->setDocumentMode(true);
    tabs->tabBar()->setDrawBase(false);
    tabs->tabBar()->setExpanding(true);

    // Présentation
    const Graphics gfx = graphics();
    auto* presentation = new QWidget;
    auto* p = new QVBoxLayout(presentation);
    p->setContentsMargins(18, 12, 18, 10);
    p->setSpacing(8);
    auto* intro = new QLabel(tr("Retouche photo et création d'images, calque par calque.") + QStringLiteral("<br>") +
                             tr("Disponible sur Linux et Windows."));
    intro->setObjectName(QStringLiteral("aboutIntro"));
    intro->setWordWrap(true);
    p->addWidget(intro);
    auto* tech = new QFrame;
    tech->setObjectName(QStringLiteral("aboutTech"));
    tech->setAccessibleName(tr("Environnement technique"));
    auto* t = new QGridLayout(tech);
    t->setContentsMargins(12, 8, 12, 8);
    t->setHorizontalSpacing(22);
    t->setVerticalSpacing(4);
    t->setColumnStretch(1, 1);
    const auto caption = [t](int row, const QString& text) {
        auto* label = new QLabel(text);
        label->setProperty("caption", true);
        t->addWidget(label, row, 0, Qt::AlignTop);
    };
    const auto value = [](const QString& text) {
        auto* l = new QLabel(text);
        l->setTextFormat(Qt::PlainText);
        l->setTextInteractionFlags(Qt::TextSelectableByMouse);
        return l;
    };
    caption(0, tr("Moteur"));
    t->addWidget(value(QStringLiteral("C++20 · Qt %1").arg(QString::fromLatin1(qVersion()))), 0, 1);
    caption(1, tr("Rendu graphique"));
    t->addWidget(value(gfx.rendering), 1, 1);
    caption(2, tr("Accélération de l'affichage"));
    auto* state = new QHBoxLayout;
    state->setSpacing(8);
    auto* light = new QLabel;
    light->setObjectName(QStringLiteral("aboutAcceleration"));
    light->setPixmap(dot(gfx.accelerated, dpr));
    state->addWidget(light);
    state->addWidget(value(gfx.accelerated ? tr("Activée") : tr("Désactivée")));
    state->addStretch();
    t->addLayout(state, 2, 1);
    caption(3, tr("Carte graphique"));
    auto* card = value(gfx.card);
    card->setWordWrap(true);
    card->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    card->setToolTip(gfx.card);
    t->addWidget(card, 3, 1);
    p->addWidget(tech);
    auto* links = new QHBoxLayout;
    links->setSpacing(10);
    links->addStretch();
    const QString site = QStringLiteral("https://antidote1911.github.io/imagine/") + (i18n::english() ? QString() : QStringLiteral("fr/"));
    links->addWidget(link("aboutWebsite", tr("Site officiel"), site));
    links->addWidget(new QLabel(QStringLiteral("·")));
    links->addWidget(link("aboutGithub", tr("Code source GitHub"), kGithub));
    links->addStretch();
    p->addLayout(links);
    auto* legal = new QLabel(tr("Sous licence MIT ou Apache 2.0") + QStringLiteral("  ·  © 2026 Antidote1911"));
    legal->setObjectName(QStringLiteral("aboutLegal"));
    legal->setAlignment(Qt::AlignCenter);
    p->addWidget(legal);
    p->addStretch();
    tabs->addTab(presentation, tr("Présentation"));

    // Informations système
    auto* system = new QWidget;
    auto* s = new QVBoxLayout(system);
    s->setContentsMargins(18, 12, 18, 10);
    Rows rows = systemRows();
    rows.append({tr("Rendu graphique"), gfx.rendering});
    rows.append({tr("Carte graphique"), gfx.card});
    s->addWidget(systemDetails(rows));
    tabs->addTab(system, tr("Informations système"));

    // Crédits
    auto* credits = new QTextBrowser;
    credits->setObjectName(QStringLiteral("aboutCredits"));
    credits->setOpenExternalLinks(true);
    const auto item = [](const QString& name, const QString& url, const QString& what) {
        return QStringLiteral("<li><a href=\"%1\">%2</a> — %3</li>").arg(url, name, what);
    };
    credits->setHtml(
        QStringLiteral("<h3>%1</h3><p>Antidote1911 %2</p>").arg(tr("Auteur"), tr("et les contributeurs d'Imagine")) +
        QStringLiteral("<h3>%1</h3><p>%2</p>")
            .arg(tr("PhotoCraft"),
                 tr("Imagine reprend de <a href=\"%1\">PhotoCraft</a> (ArtCraft Team et ses contributeurs) ses outils, ses "
                    "menus, ses réglages et de nombreux calculs.")
                     .arg(kPhotoCraft)) +
        QStringLiteral("<h3>%1</h3><ul>").arg(tr("Bibliothèques et ressources")) +
        item(QStringLiteral("Qt 6"), QStringLiteral("https://www.qt.io"), tr("interface")) +
        item(QStringLiteral("Qt Advanced Docking System"), QStringLiteral("https://github.com/githubuser0xFFFF/Qt-Advanced-Docking-System"),
             tr("panneaux ancrables")) +
        item(QStringLiteral("HarfBuzz"), QStringLiteral("https://harfbuzz.github.io"), tr("fonctions OpenType des polices")) +
        item(QStringLiteral("Little CMS 2"), QStringLiteral("https://www.littlecms.com"), tr("gestion des couleurs")) +
        item(QStringLiteral("WebAssembly Micro Runtime"), QStringLiteral("https://github.com/bytecodealliance/wasm-micro-runtime"),
             tr("modules externes")) +
        item(QStringLiteral("PDFium"), QStringLiteral("https://pdfium.googlesource.com/pdfium/"), tr("lecture des PDF")) +
        item(QStringLiteral("zlib"), QStringLiteral("https://zlib.net"), tr("compression")) +
        item(QStringLiteral("Lucide"), QStringLiteral("https://lucide.dev"), tr("icônes")) +
        item(QStringLiteral("SCOWL"), QStringLiteral("http://wordlist.aspell.net"), tr("dictionnaire anglais")) +
        item(QStringLiteral("german-pos-dict"), QStringLiteral("https://github.com/languagetool-org/german-pos-dict"),
             tr("dictionnaire allemand")) +
        item(QStringLiteral("FilterFoundry"), QStringLiteral("https://github.com/danielmarschall/filterfoundry"),
             tr("tables de Filter Factory")) +
        QStringLiteral("</ul>"));
    auto* creditsPage = new QWidget;
    auto* c = new QVBoxLayout(creditsPage);
    c->setContentsMargins(18, 12, 18, 10);
    c->addWidget(credits);
    tabs->addTab(creditsPage, tr("Crédits"));

    // Licences : texte de NOTICE et des licences livrées avec Imagine
    auto* licencesPage = new QWidget;
    auto* l = new QVBoxLayout(licencesPage);
    l->setContentsMargins(18, 12, 18, 10);
    auto* choice = new QComboBox;
    choice->setObjectName(QStringLiteral("aboutLicenceChoice"));
    QStringList files = {QStringLiteral(":/legal/NOTICE"), QStringLiteral(":/legal/LICENSE-MIT"), QStringLiteral(":/legal/LICENSE-APACHE")};
    QStringList others;
    for (QDirIterator it(QStringLiteral(":/legal/licenses")); it.hasNext();) others << it.next();
    others.sort();
    files += others;
    for (const QString& f : files) choice->addItem(f.section(QLatin1Char('/'), -1), f);
    auto* text = new QPlainTextEdit;
    text->setObjectName(QStringLiteral("aboutLicence"));
    text->setReadOnly(true);
    text->setLineWrapMode(QPlainTextEdit::WidgetWidth);
    const auto show = [choice, text] {
        QFile f(choice->currentData().toString());
        text->setPlainText(f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString());
    };
    connect(choice, &QComboBox::currentIndexChanged, text, show);
    show();
    l->addWidget(choice);
    l->addWidget(text);
    tabs->addTab(licencesPage, tr("Licences"));
    root->addWidget(tabs, 1);

    // ---------------------------------------------------------------- pied : copie, fermeture
    auto* rule = new QFrame;
    rule->setObjectName(QStringLiteral("aboutFooterRule"));
    rule->setFixedHeight(1);
    root->addWidget(rule);
    auto* footer = new QHBoxLayout;
    footer->setContentsMargins(18, 10, 18, 0);
    auto* copy = new QPushButton(icons::get(QStringLiteral("clipboard")), tr("Copier les informations"));
    copy->setObjectName(QStringLiteral("aboutCopy"));
    copy->setIconSize(QSize(16, 16));
    copy->setAutoDefault(false);
    connect(copy, &QPushButton::clicked, this, [this] { QApplication::clipboard()->setText(informations()); });
    footer->addWidget(copy);
    footer->addStretch();
    auto* close = new QPushButton(tr("Fermer"));
    close->setObjectName(QStringLiteral("aboutClose"));
    close->setDefault(true);
    connect(close, &QPushButton::clicked, this, &QDialog::accept);
    footer->addWidget(close);
    root->addLayout(footer);

    setMinimumWidth(492);
    close->setFocus();
}

QString AboutDialog::informations() const
{
    const Graphics gfx = graphics();
    QStringList out = {
        QStringLiteral("Imagine %1").arg(QApplication::applicationVersion()),
        tr("Moteur : %1").arg(QStringLiteral("C++20 · Qt %1").arg(QString::fromLatin1(qVersion()))),
        tr("Rendu graphique : %1").arg(gfx.rendering),
        tr("Accélération de l'affichage : %1").arg(gfx.accelerated ? tr("activée") : tr("désactivée")),
        tr("Carte graphique : %1").arg(gfx.card),
    };
    for (const auto& [name, value] : systemRows()) out << tr("%1 : %2").arg(name, value);
    return out.join(QLatin1Char('\n'));
}
