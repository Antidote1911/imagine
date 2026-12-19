#include "aboutdialog.h"

#include "glview.h"
#include "i18n.h"
#include "icons.h"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDesktopServices>
#include <QDirIterator>
#include <QFile>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLocale>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScreen>
#include <QSettings>
#include <QSysInfo>
#include <QTabWidget>
#include <QTextBrowser>
#include <QThread>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include <cmath>
#include <vector>

namespace {

constexpr int kButterfly = 150; // côté du papillon, en pixels logiques

// Le papillon bat des ailes : chaque moitié de l'image se replie vers le corps (deux battements, puis une pause)
std::vector<QPixmap> wingFrames(const QPixmap& butterfly)
{
    std::vector<QPixmap> frames;
    constexpr int kFlap = 14, kRest = 40; // images d'un battement, puis de la pause (à 30 images par seconde)
    const qreal dpr = butterfly.devicePixelRatio();
    const QImage src = butterfly.toImage();
    const int w = src.width(), h = src.height(), half = w / 2;
    for (int k = 0; k < 2 * kFlap + kRest; ++k) {
        const qreal t = k < 2 * kFlap ? static_cast<qreal>(k % kFlap) / kFlap : 0;
        const qreal open = 0.25 + 0.75 * (0.5 + 0.5 * std::cos(2 * M_PI * t)); // 1 : ailes ouvertes
        QImage frame(w, h, QImage::Format_ARGB32_Premultiplied);
        frame.fill(Qt::transparent);
        QPainter p(&frame);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        const int wing = std::max(1, static_cast<int>(std::lround(half * open)));
        p.drawImage(QRect(half - wing, 0, wing, h), src, QRect(0, 0, half, h));
        p.drawImage(QRect(half, 0, wing, h), src, QRect(half, 0, w - half, h));
        p.end();
        QPixmap px = QPixmap::fromImage(frame);
        px.setDevicePixelRatio(dpr);
        frames.push_back(px);
    }
    return frames;
}

QFrame* line(QFrame::Shape shape, const char* name)
{
    auto* f = new QFrame;
    f->setObjectName(QLatin1String(name));
    f->setFrameShape(QFrame::NoFrame);
    if (shape == QFrame::VLine) f->setFixedWidth(1);
    else f->setFixedHeight(1);
    return f;
}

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

// Grille « nom : valeur », valeurs sélectionnables
QGridLayout* grid(const Rows& rows, QWidget* parent)
{
    auto* g = new QGridLayout(parent);
    g->setHorizontalSpacing(40);
    g->setVerticalSpacing(8);
    g->setColumnStretch(1, 1);
    int r = 0;
    for (const auto& [name, value] : rows) {
        g->addWidget(new QLabel(name), r, 0, Qt::AlignTop);
        auto* v = new QLabel(value);
        v->setTextInteractionFlags(Qt::TextSelectableByMouse);
        v->setWordWrap(true);
        g->addWidget(v, r++, 1);
    }
    return g;
}

QPushButton* linkButton(const char* name, const QString& icon, const QString& text, const QString& url, QWidget* parent)
{
    auto* b = new QPushButton(icons::get(icon), text, parent);
    b->setObjectName(QLatin1String(name));
    b->setIconSize(QSize(20, 20));
    b->setToolTip(url);
    b->setAutoDefault(false);
    QObject::connect(b, &QPushButton::clicked, b, [url] { QDesktopServices::openUrl(QUrl(url)); });
    return b;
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
        "#aboutBox { background: #262626; }"
        "QLabel { color: #dedede; }"
        "#aboutTitle { color: #f4f4f4; font-size: 46px; font-weight: 700; }"
        "#aboutVersion { color: #e6e6e6; font-size: 19px; font-weight: 700; }"
        "#aboutTagline { color: #d2d2d2; font-size: 16px; }"
        "#aboutSeparator, #aboutRule, #aboutFooterRule { background: #474747; }"
        "#aboutTechRule { background: #444444; }"
        "#aboutTech { background: #2e2e2e; border: 1px solid #4a4a4a; border-radius: 6px; }"
        "#aboutTech QLabel { background: transparent; }"
        "#aboutSection { color: #f2f2f2; font-size: 15px; font-weight: 700; }"
        "#aboutIntro { font-size: 15px; }"
        "#aboutLegal { color: #b4b4b4; }"
        "QTabWidget::pane { border: none; border-top: 1px solid #474747; }"
        "QTabBar::tab { background: #2e2e2e; color: #cfcfcf; border: 1px solid #474747; border-bottom: none;"
        "  border-top-left-radius: 4px; border-top-right-radius: 4px; padding: 7px 22px; margin-right: 2px; font-size: 13px; }"
        "QTabBar::tab:selected { background: #353535; color: white; font-weight: 700; border-top: 2px solid #378ef0; }"
        "QTabBar::tab:hover:!selected { background: #383838; color: white; }"
        "#aboutWebsite, #aboutGithub, #aboutCopy { background: transparent; color: #e6e6e6; border: 1px solid #8a8a8a;"
        "  border-radius: 4px; padding: 7px 20px; font-size: 13px; }"
        "#aboutWebsite:hover, #aboutGithub:hover, #aboutCopy:hover { background: #3b3b3b; color: white; }"
        "#aboutWebsite:focus, #aboutGithub:focus, #aboutCopy:focus { border-color: #65adff; }"
        "#aboutClose { background: #126bd1; color: white; border: 1px solid #126bd1; border-radius: 4px; padding: 7px 32px; font-size: 13px; }"
        "#aboutClose:hover { background: #217de5; } #aboutClose:focus { border-color: #65adff; }"
        "QTextBrowser, QPlainTextEdit { background: #2e2e2e; color: #dedede; border: 1px solid #4a4a4a; border-radius: 6px; }"));

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 18, 0, 16);
    root->setSpacing(0);

    // ---------------------------------------------------------------- en-tête : papillon, nom et version
    auto* header = new QHBoxLayout;
    header->setContentsMargins(40, 0, 40, 16);
    header->setSpacing(28);
    auto* butterfly = new QLabel;
    butterfly->setObjectName(QStringLiteral("aboutButterfly"));
    const qreal dpr = devicePixelRatioF();
    const QPixmap still = QIcon(QStringLiteral(":/app/imagine-256.png")).pixmap(QSize(kButterfly, kButterfly), dpr);
    butterfly->setPixmap(still);
    butterfly->setFixedSize(kButterfly, kButterfly);
    auto* wings = new QTimer(this);
    wings->setObjectName(QStringLiteral("aboutWings"));
    wings->setInterval(33);
    connect(wings, &QTimer::timeout, butterfly, [butterfly, frames = wingFrames(still), k = size_t(0)]() mutable {
        k = (k + 1) % frames.size();
        butterfly->setPixmap(frames[k]);
    });
    wings->start();
    header->addStretch();
    header->addWidget(butterfly);
    auto* separator = line(QFrame::VLine, "aboutSeparator");
    separator->setFixedHeight(110);
    header->addWidget(separator, 0, Qt::AlignVCenter);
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
    names->addWidget(title);
    names->addWidget(version);
    names->addSpacing(4);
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
    tabs->setStyleSheet(QStringLiteral("QTabWidget::tab-bar { left: 28px; }"));

    // Présentation
    const Graphics gfx = graphics();
    auto* presentation = new QWidget;
    auto* p = new QVBoxLayout(presentation);
    p->setContentsMargins(44, 18, 44, 8);
    p->setSpacing(8);
    auto* intro = new QLabel(tr("Retouche photo et création d'images, calque par calque.") + QStringLiteral("<br>") +
                             tr("Disponible sur Linux et Windows."));
    intro->setObjectName(QStringLiteral("aboutIntro"));
    p->addWidget(intro);
    p->addSpacing(8);
    auto* section = new QLabel(tr("Environnement technique"));
    section->setObjectName(QStringLiteral("aboutSection"));
    p->addWidget(section);
    auto* tech = new QFrame;
    tech->setObjectName(QStringLiteral("aboutTech"));
    auto* t = new QGridLayout(tech);
    t->setContentsMargins(20, 12, 20, 12);
    t->setHorizontalSpacing(40);
    t->setVerticalSpacing(8);
    t->setColumnStretch(1, 1);
    const auto value = [](const QString& text) {
        auto* l = new QLabel(text);
        l->setTextInteractionFlags(Qt::TextSelectableByMouse);
        return l;
    };
    t->addWidget(new QLabel(tr("Moteur")), 0, 0);
    t->addWidget(value(QStringLiteral("C++20 · Qt %1").arg(QString::fromLatin1(qVersion()))), 0, 1);
    t->addWidget(new QLabel(tr("Rendu graphique")), 1, 0);
    t->addWidget(value(gfx.rendering), 1, 1);
    t->addWidget(new QLabel(tr("Accélération de l'affichage")), 2, 0);
    auto* state = new QHBoxLayout;
    state->setSpacing(8);
    auto* light = new QLabel;
    light->setObjectName(QStringLiteral("aboutAcceleration"));
    light->setPixmap(dot(gfx.accelerated, dpr));
    state->addWidget(light);
    state->addWidget(value(gfx.accelerated ? tr("Activée") : tr("Désactivée")));
    state->addStretch();
    t->addLayout(state, 2, 1);
    t->addWidget(line(QFrame::HLine, "aboutTechRule"), 3, 0, 1, 2);
    t->addWidget(new QLabel(tr("Carte graphique")), 4, 0);
    t->addWidget(value(gfx.card), 4, 1);
    p->addWidget(tech);
    p->addSpacing(10);
    auto* links = new QHBoxLayout;
    links->setSpacing(24);
    links->addStretch();
    const QString site = QStringLiteral("https://antidote1911.github.io/imagine/") + (i18n::english() ? QString() : QStringLiteral("fr/"));
    links->addWidget(linkButton("aboutWebsite", QStringLiteral("link"), tr("Site officiel"), site, this));
    links->addWidget(linkButton("aboutGithub", QStringLiteral("github"), tr("Code source GitHub"), kGithub, this));
    links->addStretch();
    p->addLayout(links);
    p->addSpacing(6);
    auto* legal = new QLabel(tr("Sous licence MIT ou Apache 2.0") + QStringLiteral("<br>© 2026 Antidote1911"));
    legal->setObjectName(QStringLiteral("aboutLegal"));
    legal->setAlignment(Qt::AlignCenter);
    p->addWidget(legal);
    p->addStretch();
    tabs->addTab(presentation, tr("Présentation"));

    // Informations système
    auto* system = new QWidget;
    auto* s = new QVBoxLayout(system);
    s->setContentsMargins(44, 18, 44, 8);
    auto* box = new QFrame;
    box->setObjectName(QStringLiteral("aboutTech"));
    Rows rows = systemRows();
    rows.append({tr("Rendu graphique"), gfx.rendering});
    rows.append({tr("Carte graphique"), gfx.card});
    grid(rows, box)->setContentsMargins(20, 12, 20, 12);
    s->addWidget(box);
    s->addStretch();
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
    c->setContentsMargins(44, 18, 44, 8);
    c->addWidget(credits);
    tabs->addTab(creditsPage, tr("Crédits"));

    // Licences : texte de NOTICE et des licences livrées avec Imagine
    auto* licencesPage = new QWidget;
    auto* l = new QVBoxLayout(licencesPage);
    l->setContentsMargins(44, 18, 44, 8);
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
    auto* rule = line(QFrame::HLine, "aboutFooterRule");
    auto* ruleRow = new QHBoxLayout;
    ruleRow->setContentsMargins(22, 10, 22, 12);
    ruleRow->addWidget(rule);
    root->addLayout(ruleRow);
    auto* footer = new QHBoxLayout;
    footer->setContentsMargins(32, 0, 20, 0);
    footer->setSpacing(20);
    footer->addStretch();
    auto* copy = new QPushButton(icons::get(QStringLiteral("clipboard")), tr("Copier les informations"));
    copy->setObjectName(QStringLiteral("aboutCopy"));
    copy->setIconSize(QSize(20, 20));
    copy->setAutoDefault(false);
    connect(copy, &QPushButton::clicked, this, [this] { QApplication::clipboard()->setText(informations()); });
    footer->addWidget(copy);
    auto* close = new QPushButton(tr("Fermer"));
    close->setObjectName(QStringLiteral("aboutClose"));
    close->setDefault(true);
    connect(close, &QPushButton::clicked, this, &QDialog::accept);
    footer->addWidget(close);
    root->addLayout(footer);

    setMinimumWidth(680);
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
