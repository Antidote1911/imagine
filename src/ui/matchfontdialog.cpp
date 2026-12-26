#include "matchfontdialog.h"

#include "canvaswidget.h"
#include "session.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QListWidget>
#include <QPainter>
#include <QPushButton>
#include <QRawFont>
#include <QSettings>
#include <QStackedWidget>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>

namespace {

MatchFontDialog* gCurrent = nullptr;
using Script = MatchFontDialog::Script;
namespace mf = img::matchfont;

constexpr int kSamplePx = 20; // taille des aperçus des lignes
const char32_t kJapaneseProbe[] = {U'あ', U'ア', U'日'};

QString rowName(const QString& family, const QString& style) { return style.isEmpty() ? family : family + QLatin1Char(' ') + style; }

QStringList favorites() { return QSettings().value(QStringLiteral("type/favoriteFonts")).toStringList(); }

QString fromU32(const char32_t* s)
{
    std::u32string u(s);
    return QString::fromUcs4(u.data(), static_cast<qsizetype>(u.size()));
}

QFont faceFont(const QString& family, const QString& style, double px)
{
    QFont f = QFontDatabase::font(family, style, 12);
    f.setPixelSize(std::max(1, static_cast<int>(std::lround(px))));
    f.setStyleStrategy(QFont::StyleStrategy(QFont::NoFontMerging | QFont::PreferAntialias));
    return f;
}

// Les glyphes qu'une police dessine pour ses caractères du répertoire, découpés comme l'échantillon
std::vector<mf::Glyph> templates(const QString& family, const QString& style, const QString& chars)
{
    if (chars.isEmpty()) return {};
    QString text;
    for (const QChar* c = chars.constData(); !c->isNull(); ++c) {
        if (c->isHighSurrogate() && !(c + 1)->isNull()) {
            text += *c;
            text += *++c;
        } else {
            text += *c;
        }
        text += QStringLiteral("  ");
    }
    const QFont font = faceFont(family, style, mf::kTemplatePx);
    const QFontMetricsF fm(font);
    const int w = static_cast<int>(std::ceil(fm.horizontalAdvance(text))) + 16, h = static_cast<int>(std::ceil(fm.height())) + 16;
    if (w <= 0 || h <= 0 || static_cast<uint64_t>(w) * h > mf::kMaxSamplePixels * 4) return {};
    QImage im(w, h, QImage::Format_Alpha8);
    im.fill(0);
    {
        QPainter p(&im);
        p.setFont(font);
        p.setPen(Qt::black);
        p.drawText(QPointF(8, 8 + fm.ascent()), text);
    }
    mf::Coverage cov{w, h, std::vector<float>(static_cast<size_t>(w) * h)};
    for (int y = 0; y < h; ++y) {
        const uchar* row = im.constScanLine(y);
        for (int x = 0; x < w; ++x) cov.ink[static_cast<size_t>(y) * w + x] = row[x] / 255.0f;
    }
    return mf::glyphsOf(cov, 0, 0);
}

struct Candidate {
    QString family, style, chars;
};

// Les polices installées qui ont les caractères de l'option : Romain, la plupart des lettres latines et des chiffres ;
// Japonais, les kana et les kanji
std::vector<Candidate> candidates(Script script, const std::atomic<bool>& cancel)
{
    const QString latin = fromU32(mf::kLatin);
    const QString repertoire = script == Script::Roman ? latin : latin + fromU32(mf::kJapanese);
    std::vector<Candidate> out;
    for (const QString& family : QFontDatabase::families()) {
        if (cancel) break;
        if (QFontDatabase::isPrivateFamily(family)) continue;
        for (const QString& style : QFontDatabase::styles(family)) {
            const QRawFont raw = QRawFont::fromFont(faceFont(family, style, 12));
            if (!raw.isValid()) continue;
            QString chars;
            int latinHits = 0;
            const QList<uint> ucs = repertoire.toUcs4();
            for (const uint c : ucs) {
                if (!raw.supportsCharacter(c)) continue;
                chars += QString::fromUcs4(reinterpret_cast<const char32_t*>(&c), 1);
                if (c < 128) ++latinHits;
            }
            const bool usable = script == Script::Roman ? latinHits * 10 >= static_cast<int>(latin.size()) * 9
                                                        : std::all_of(std::begin(kJapaneseProbe), std::end(kJapaneseProbe), [&](char32_t c) { return raw.supportsCharacter(c); });
            if (usable) out.push_back({family, style, chars});
        }
    }
    return out;
}

// Les glyphes des polices déjà dessinées, par option ; les premiers qui tiennent dans le budget (128 Mio)
struct TemplateCache {
    std::mutex lock;
    std::map<std::pair<int, QString>, std::vector<mf::Glyph>> faces;
    size_t used = 0;
};
TemplateCache& cache()
{
    static TemplateCache c;
    return c;
}
constexpr size_t kCacheBytes = size_t{128} << 20;

} // namespace

Script MatchFontDialog::lastScript_ = Script::Roman;
bool MatchFontDialog::lastFavoritesOnly_ = false;

QString MatchFontDialog::tr(const char* text) { return QCoreApplication::translate("MatchFontDialog", text); }

MatchFontDialog* currentMatchFontDialog() { return gCurrent; }

QRectF MatchFontDialog::defaultBox(int width, int height)
{
    const double bw = width * 0.8, bh = height * 0.75;
    return {(width - bw) / 2, (height - bh) / 2, bw, bh};
}

std::vector<MatchFontDialog::Row> MatchFontDialog::rank(const mf::Coverage& cov, Script script, const std::atomic<bool>& cancel, bool& cancelled, bool favoritesOnly)
{
    cancelled = false;
    const std::vector<mf::Glyph> sample = mf::sampleGlyphs(cov);
    if (sample.empty()) return {};
    const std::vector<Candidate> faces = candidates(script, cancel);
    struct Scored {
        float score;
        Row row;
    };
    std::vector<Scored> scored;
    const QStringList fav = favorites();
    for (const Candidate& c : faces) {
        if (cancel) {
            cancelled = true;
            return {};
        }
        if (favoritesOnly && !fav.contains(c.family)) continue;
        const auto key = std::pair{static_cast<int>(script), rowName(c.family, c.style)};
        std::vector<mf::Glyph> drawn;
        const std::vector<mf::Glyph>* shapes = nullptr;
        {
            std::lock_guard g(cache().lock);
            if (auto it = cache().faces.find(key); it != cache().faces.end()) drawn = it->second;
        }
        if (drawn.empty()) {
            drawn = templates(c.family, c.style, c.chars);
            const size_t bytes = drawn.size() * (sizeof(mf::Glyph) + mf::kGrid * mf::kGrid * sizeof(float));
            std::lock_guard g(cache().lock);
            if (!drawn.empty() && cache().used + bytes <= kCacheBytes && cache().faces.emplace(key, drawn).second) cache().used += bytes;
        }
        shapes = &drawn;
        const float s = mf::score(sample, *shapes);
        if (std::isfinite(s)) scored.push_back({s, {rowName(c.family, c.style), c.family, c.style, fav.contains(c.family)}});
    }
    if (cancel) {
        cancelled = true;
        return {};
    }
    std::stable_sort(scored.begin(), scored.end(), [](const Scored& a, const Scored& b) { return a.score < b.score; });
    std::vector<Row> out;
    for (size_t i = 0; i < std::min(scored.size(), mf::kMaxMatches); ++i) out.push_back(scored[i].row);
    return out;
}

MatchFontDialog::MatchFontDialog(QWidget* parent, CanvasWidget* canvas, std::function<void(const QString&, const QString&)> setDefaultFont)
    : QDialog(parent), canvas_(canvas), session_(canvas ? canvas->session() : nullptr), setDefaultFont_(std::move(setDefaultFont))
{
    gCurrent = this;
    setObjectName(QStringLiteral("matchFontDialog"));
    setWindowTitle(tr("Correspondance de police"));
    setModal(false);
    setAttribute(Qt::WA_DeleteOnClose);
    script_ = lastScript_;
    favoritesOnly_ = lastFavoritesOnly_;
    buildUi();
    if (canvas_ && session_) {
        const QRectF b = defaultBox(session_->doc().width(), session_->doc().height());
        canvas_->setEditBox(b, [this](QRectF r) { setBox(r); });
        // Le document fermé ou remplacé : la fenêtre se ferme comme par Annuler
        // (pendant sa destruction : plus d'appel à la zone de travail ni à sa session, déjà défaits)
        connect(canvas_, &QObject::destroyed, this, [this] {
            canvas_ = nullptr;
            session_ = nullptr;
            previewing_ = false;
            reject();
        });
    }
}

MatchFontDialog::~MatchFontDialog()
{
    stopSearch();
    if (gCurrent == this) gCurrent = nullptr;
}

void MatchFontDialog::buildUi()
{
    auto* main = new QVBoxLayout(this);
    auto* head = new QHBoxLayout;
    head->addWidget(new QLabel(tr("Résultats pour les polices similaires :")));
    notFound_ = new QLabel(QStringLiteral("⚠ ") + tr("Impossible de trouver le texte"));
    notFound_->setObjectName(QStringLiteral("matchFontNotFound"));
    notFound_->setStyleSheet(QStringLiteral("color: #e0a030;"));
    notFound_->hide();
    head->addWidget(notFound_);
    head->addStretch();
    main->addLayout(head);
    auto* opt = new QHBoxLayout;
    opt->addWidget(new QLabel(tr("Option de texte :")));
    scriptCombo_ = new QComboBox;
    scriptCombo_->setObjectName(QStringLiteral("matchFontScript"));
    scriptCombo_->addItems({tr("Romain"), tr("Japonais")});
    scriptCombo_->setCurrentIndex(static_cast<int>(script_));
    connect(scriptCombo_, &QComboBox::currentIndexChanged, this, [this](int i) {
        if (!syncing_ && i >= 0) setScript(static_cast<Script>(i));
    });
    opt->addWidget(scriptCombo_, 1);
    // Les familles marquées d'une étoile (ici ou dans une recherche précédente)
    favoritesBox_ = new QCheckBox(tr("Favorites seulement"));
    favoritesBox_->setObjectName(QStringLiteral("matchFontFavorites"));
    favoritesBox_->setToolTip(tr("Ne chercher que parmi les familles favorites"));
    favoritesBox_->setChecked(favoritesOnly_);
    connect(favoritesBox_, &QCheckBox::toggled, this, &MatchFontDialog::setFavoritesOnly);
    opt->addWidget(favoritesBox_);
    main->addLayout(opt);

    pane_ = new QStackedWidget;
    pane_->setFixedSize(420, 260);
    // Avant la première recherche : ce qu'il faut faire, une image et le bouton Correspondance de police
    auto* intro = new QWidget;
    {
        auto* l = new QVBoxLayout(intro);
        auto* text = new QLabel(tr("Ajustez le cadre de sélection du texte pour inclure jusqu'à 3 lignes de texte."));
        text->setWordWrap(true);
        text->setAlignment(Qt::AlignCenter);
        l->addWidget(text);
        auto* picture = new QLabel;
        picture->setObjectName(QStringLiteral("matchFontPicture"));
        picture->setAlignment(Qt::AlignCenter);
        const auto draw = [picture, this] {
            QPixmap pm(290, 120);
            pm.fill(Qt::transparent);
            QPainter p(&pm);
            p.setRenderHint(QPainter::Antialiasing);
            QColor ink = palette().color(QPalette::Text);
            ink.setAlphaF(0.35f);
            const QColor frame = palette().color(QPalette::Text);
            const auto paragraph = [&](QRectF area, bool vertical) {
                const int lines = 5;
                p.setPen(QPen(ink, 5, Qt::SolidLine, Qt::RoundCap));
                for (int i = 0; i < lines; ++i) {
                    const double at = (i + 0.5) / lines, part = i == lines - 1 ? 0.6 : 1.0;
                    if (vertical) {
                        const double x = area.right() - at * area.width();
                        p.drawLine(QPointF(x, area.top() + 6), QPointF(x, area.top() + 6 + (area.height() - 12) * part));
                    } else {
                        const double y = area.top() + at * area.height();
                        p.drawLine(QPointF(area.left() + 6, y), QPointF(area.left() + 6 + (area.width() - 12) * part, y));
                    }
                }
                p.setPen(QPen(frame, 1));
                p.setBrush(Qt::NoBrush);
                p.drawRect(vertical ? QRectF(QPointF(area.right() - area.width() * 0.6, area.top()), area.bottomRight())
                                    : QRectF(area.topLeft(), QPointF(area.right(), area.top() + area.height() * 0.6)));
            };
            if (script_ == Script::Roman) {
                paragraph(QRectF(40, 4, 210, 112), false);
            } else {
                paragraph(QRectF(10, 10, 125, 100), false);
                paragraph(QRectF(155, 10, 125, 100), true);
            }
            p.end();
            picture->setPixmap(pm);
        };
        draw();
        connect(scriptCombo_, &QComboBox::currentIndexChanged, picture, draw);
        l->addWidget(picture);
        auto* go = new QPushButton(tr("Correspondance de police"));
        go->setObjectName(QStringLiteral("matchFontSearch"));
        go->setAutoDefault(false);
        connect(go, &QPushButton::clicked, this, [this] { search(); });
        l->addWidget(go, 0, Qt::AlignHCenter);
        l->addStretch();
    }
    pane_->addWidget(intro);
    auto* results = new QWidget;
    {
        auto* l = new QVBoxLayout(results);
        l->setContentsMargins(0, 0, 0, 0);
        searchingLabel_ = new QLabel(tr("Recherche des polices…"));
        searchingLabel_->setAlignment(Qt::AlignCenter);
        l->addWidget(searchingLabel_);
        list_ = new QListWidget;
        list_->setObjectName(QStringLiteral("matchFontResults"));
        list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        connect(list_, &QListWidget::currentRowChanged, this, [this](int r) {
            if (!syncing_ && r >= 0) select(r);
        });
        l->addWidget(list_, 1);
    }
    pane_->addWidget(results);
    main->addWidget(pane_);

    auto* buttons = new QHBoxLayout;
    buttons->addStretch();
    auto* cancel = new QPushButton(tr("Annuler"));
    cancel->setObjectName(QStringLiteral("matchFontCancel"));
    cancel->setAutoDefault(false);
    ok_ = new QPushButton(tr("OK"));
    ok_->setObjectName(QStringLiteral("matchFontOk"));
    ok_->setDefault(true);
    ok_->setEnabled(false);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(ok_, &QPushButton::clicked, this, &QDialog::accept);
    buttons->addWidget(cancel);
    buttons->addWidget(ok_);
    main->addLayout(buttons);
}

QRectF MatchFontDialog::box() const { return canvas_ && canvas_->editBox() ? *canvas_->editBox() : QRectF(); }

void MatchFontDialog::setBox(QRectF b)
{
    if (!canvas_) return;
    b = QRectF(b.topLeft(), QPointF(std::max(b.right(), b.left() + CanvasWidget::kEditBoxMinSide), std::max(b.bottom(), b.top() + CanvasWidget::kEditBoxMinSide)));
    const bool same = canvas_->editBox() && *canvas_->editBox() == b;
    if (!same) canvas_->setEditBox(b, [this](QRectF r) { setBox(r); });
    // Toute boîte changée cherche de nouveau
    startSearch();
}

void MatchFontDialog::setScript(Script s)
{
    if (s == script_) return;
    script_ = s;
    lastScript_ = s;
    syncing_ = true;
    scriptCombo_->setCurrentIndex(static_cast<int>(s));
    syncing_ = false;
    if (rows_ || job_) startSearch();
}

void MatchFontDialog::setFavoritesOnly(bool on)
{
    if (on == favoritesOnly_) return;
    favoritesOnly_ = lastFavoritesOnly_ = on;
    favoritesBox_->setChecked(on);
    if (rows_ || job_) startSearch();
}

void MatchFontDialog::search() { startSearch(); }

const std::vector<MatchFontDialog::Row>& MatchFontDialog::rows() const
{
    static const std::vector<Row> none;
    return rows_ ? *rows_ : none;
}

void MatchFontDialog::startSearch()
{
    if (!session_ || !canvas_) return;
    if (job_) {
        job_->cancel = true;
        pending_ = true;
        pane_->setCurrentIndex(1);
        searchingLabel_->show();
        return;
    }
    pending_ = false;
    // L'image visible dans la boîte, sur fond blanc (les calques masqués n'y sont pas)
    const img::Document& doc = session_->doc();
    const QRectF b = box();
    const img::Rect area = img::Rect{static_cast<int>(std::floor(b.left())), static_cast<int>(std::floor(b.top())),
                                     static_cast<int>(std::ceil(b.right()) - std::floor(b.left())), static_cast<int>(std::ceil(b.bottom()) - std::floor(b.top()))}
                               .intersected(doc.bounds());
    mf::Coverage cov;
    bool hasText = false;
    if (!area.empty()) {
        // Au-delà de 4 Mpx : une rangée sur f, f colonnes moyennées
        const uint64_t pixels = static_cast<uint64_t>(area.w) * area.h;
        const int f = std::max(1, static_cast<int>(std::ceil(std::sqrt(static_cast<double>(pixels) / mf::kMaxSamplePixels))));
        const int w = (area.w + f - 1) / f, h = (area.h + f - 1) / f;
        std::vector<float> lum;
        lum.reserve(static_cast<size_t>(w) * h);
        std::vector<uint8_t> row(static_cast<size_t>(area.w) * 4);
        for (int oy = 0; oy < h; ++oy) {
            const int y = area.y + std::min(oy * f + f / 2, area.h - 1);
            doc.composite({area.x, y, area.w, 1}, row.data(), static_cast<std::ptrdiff_t>(row.size()));
            for (int x0 = 0; x0 < area.w; x0 += f) {
                float sum = 0;
                const int x1 = std::min(area.w, x0 + f);
                for (int x = x0; x < x1; ++x) {
                    const uint8_t* px = &row[static_cast<size_t>(x) * 4];
                    // Prémultiplié sur fond blanc : la couleur plus ce que l'alpha laisse voir du blanc
                    const float a = px[3] / 255.0f;
                    sum += mf::overWhite(px[0] / 255.0f + 1 - a, px[1] / 255.0f + 1 - a, px[2] / 255.0f + 1 - a, 1);
                }
                lum.push_back(sum / static_cast<float>(x1 - x0));
            }
        }
        hasText = mf::toCoverage(w, h, std::move(lum), cov);
    }
    pane_->setCurrentIndex(1);
    searchingLabel_->show();
    notFound_->hide();
    job_ = std::make_unique<Job>();
    Job* job = job_.get();
    const Script script = script_;
    job->thread = std::thread([this, job, cov = std::move(cov), hasText, script, favorites = favoritesOnly_] {
        auto r = std::make_shared<std::pair<bool, std::vector<Row>>>();
        if (hasText) r->second = rank(cov, script, job->cancel, r->first, favorites);
        r->first = r->first || job->cancel;
        QMetaObject::invokeMethod(this, [this, r] { finishSearch(r); }, Qt::QueuedConnection);
    });
}

void MatchFontDialog::finishSearch(std::shared_ptr<std::pair<bool, std::vector<Row>>> r)
{
    if (!job_) return;
    job_->thread.join();
    job_.reset();
    if (pending_) {
        startSearch();
        return;
    }
    if (r->first) return; // une recherche plus récente l'a remplacée
    rows_ = std::move(r->second);
    // La première ligne est mise en évidence, sans aperçu : la zone de travail garde celui qu'elle avait
    selected_ = rows_->empty() ? -1 : 0;
    showRows();
}

void MatchFontDialog::stopSearch()
{
    pending_ = false;
    if (!job_) return;
    job_->cancel = true;
    job_->thread.join();
    job_.reset();
}

void MatchFontDialog::waitSearch()
{
    while (job_ || pending_) QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
}

void MatchFontDialog::showRows()
{
    syncing_ = true;
    searchingLabel_->hide();
    list_->clear();
    const QColor ink = palette().color(QPalette::Text);
    for (size_t i = 0; i < rows_->size(); ++i) {
        const Row& row = (*rows_)[i];
        auto* item = new QListWidgetItem;
        auto* w = new QWidget;
        auto* l = new QHBoxLayout(w);
        l->setContentsMargins(2, 1, 2, 1);
        auto* star = new QToolButton;
        star->setObjectName(QStringLiteral("matchFontStar%1").arg(i));
        star->setText(row.favorite ? QStringLiteral("★") : QStringLiteral("☆"));
        star->setAutoRaise(true);
        // Un interrupteur au nom de sa police, plus large que le signe (PhotoCraft #29862)
        star->setCheckable(true);
        star->setChecked(row.favorite);
        star->setMinimumSize(24, 24);
        star->setToolTip(tr("Favori : %1").arg(row.name));
        star->setAccessibleName(star->toolTip());
        const int index = static_cast<int>(i);
        connect(star, &QToolButton::clicked, this, [this, index] { toggleFavorite(index); });
        l->addWidget(star);
        auto* name = new QLabel(row.name);
        name->setMinimumWidth(40);
        l->addWidget(name, 1);
        auto* tech = new QLabel(QStringLiteral("O"));
        tech->setToolTip(tr("OpenType"));
        tech->setEnabled(false);
        l->addWidget(tech);
        // L'aperçu de la police : « Sample », ou des caractères japonais
        auto* sample = new QLabel;
        const QFont f = faceFont(row.family, row.style, kSamplePx);
        const QString text = script_ == Script::Roman ? QStringLiteral("Sample") : QStringLiteral("文字もじモジ");
        const QFontMetricsF fm(f);
        QPixmap pm(static_cast<int>(std::ceil(fm.horizontalAdvance(text))) + 4, static_cast<int>(std::ceil(fm.height())) + 2);
        pm.fill(Qt::transparent);
        {
            QPainter p(&pm);
            p.setFont(f);
            p.setPen(ink);
            p.drawText(QPointF(2, 1 + fm.ascent()), text);
        }
        sample->setPixmap(pm);
        l->addWidget(sample);
        item->setSizeHint(w->sizeHint());
        list_->addItem(item);
        list_->setItemWidget(item, w);
    }
    list_->setCurrentRow(selected_);
    notFound_->setText(QStringLiteral("⚠ ") + (favoritesOnly_ ? tr("Aucune police favorite trouvée") : tr("Impossible de trouver le texte")));
    notFound_->setVisible(rows_->empty());
    ok_->setEnabled(true);
    syncing_ = false;
}

std::vector<int> MatchFontDialog::textLayers() const
{
    std::vector<int> out;
    if (!session_) return out;
    const img::Document& doc = session_->doc();
    for (int i : doc.selectedLayers())
        if (doc.layer(i).text) out.push_back(i);
    return out;
}

void MatchFontDialog::dropPreview()
{
    if (!previewing_ || !session_) return;
    previewing_ = false;
    session_->cancelText(); // le document revient à son dernier état
}

void MatchFontDialog::select(int index)
{
    if (!rows_ || index < 0 || index >= static_cast<int>(rows_->size())) return;
    selected_ = index;
    if (list_->currentRow() != index) {
        syncing_ = true;
        list_->setCurrentRow(index);
        syncing_ = false;
    }
    // L'aperçu : la police sur les calques de texte sélectionnés, sans état d'historique
    const std::vector<int> layers = textLayers();
    dropPreview();
    if (layers.empty() || !session_) return;
    const Row& row = (*rows_)[static_cast<size_t>(index)];
    for (int i : layers) {
        img::TextContent t = *session_->doc().layer(i).text;
        t.family = row.family.toStdString();
        t.style = row.style.toStdString();
        t.restyle([&](img::CharStyle& c) {
            c.family = t.family;
            c.style = t.style;
        });
        session_->setLayerText(i, t);
    }
    previewing_ = true;
}

void MatchFontDialog::toggleFavorite(int index)
{
    if (!rows_ || index < 0 || index >= static_cast<int>(rows_->size())) return;
    const QString family = (*rows_)[static_cast<size_t>(index)].family;
    QStringList fav = favorites();
    const bool on = !fav.contains(family);
    if (on) fav << family;
    else fav.removeAll(family);
    QSettings().setValue(QStringLiteral("type/favoriteFonts"), fav);
    for (Row& r : *rows_)
        if (r.family == family) r.favorite = on;
    showRows();
    select(index);
}

void MatchFontDialog::apply()
{
    // OK : la police de la ligne sur les calques de texte sélectionnés, en un état, et pour l'outil Texte
    if (!rows_ || selected_ < 0 || selected_ >= static_cast<int>(rows_->size())) {
        dropPreview();
        return;
    }
    const Row row = (*rows_)[static_cast<size_t>(selected_)];
    select(selected_);
    if (previewing_ && session_) {
        previewing_ = false;
        session_->commitText(tr("Définir le style de caractère"));
    }
    if (setDefaultFont_) setDefaultFont_(row.family, row.style);
}

void MatchFontDialog::done(int r)
{
    stopSearch();
    if (r == QDialog::Accepted) apply();
    else dropPreview();
    if (canvas_) canvas_->setEditBox(std::nullopt);
    if (gCurrent == this) gCurrent = nullptr; // détruite au prochain tour de la boucle d'évènements
    QDialog::done(r);
}
