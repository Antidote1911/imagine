#include "lenssearch.h"
#include "appfolders.h"
#include "lensfun.h"

#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPushButton>
#include <QSaveFile>
#include <QStandardPaths>
#include <QVBoxLayout>

#include <algorithm>

namespace lensfun {
namespace {
constexpr int limit = 32 * 1024 * 1024;
const QUrl source(QStringLiteral("https://codeload.github.com/lensfun/lensfun/zip/refs/heads/master"));

class LensSearch final : public QDialog {
    static QString tr(const char* text) { return QCoreApplication::translate("lensfun::LensSearch", text); }

    QLineEdit* search_ = new QLineEdit;
    QListWidget* list_ = new QListWidget;
    QLabel* status_ = new QLabel;
    QPushButton* refresh_ = new QPushButton(tr("Actualiser le catalogue"));
    QPushButton* use_ = new QPushButton(tr("Utiliser ce profil"));
    QNetworkAccessManager network_;
    std::vector<Entry> profiles_;
    QString cache_;
    QByteArray download_;

    void filter()
    {
        const auto words = search_->text().simplified().split(' ', Qt::SkipEmptyParts);
        int first = -1, count = 0;
        for (int i = 0; i < list_->count(); ++i) {
            auto* item = list_->item(i);
            const auto haystack = item->text();
            const bool match = std::ranges::all_of(words, [&](const auto& word) { return haystack.contains(word, Qt::CaseInsensitive); });
            item->setHidden(!match);
            if (match) ++count;
            if (match && first < 0) first = i;
        }
        list_->setCurrentRow(first);
        use_->setEnabled(first >= 0);
        if (first < 0 && !profiles_.empty()) status_->setText(tr("Aucun profil ne correspond à la recherche."));
        else if (!profiles_.empty()) status_->setText(tr("Profils affichés %1 / %2").arg(count).arg(profiles_.size()));
    }

    bool populate(const QByteArray& data)
    {
        auto entries = catalog(data);
        if (entries.empty()) return false;
        std::ranges::sort(entries, [](const auto& a, const auto& b) {
            const int order = a.maker.compare(b.maker, Qt::CaseInsensitive);
            return order ? order < 0 : a.model.compare(b.model, Qt::CaseInsensitive) < 0;
        });
        profiles_ = std::move(entries);
        list_->clear();
        for (const auto& entry : profiles_) {
            QString title = entry.model;
            if (!title.startsWith(entry.maker, Qt::CaseInsensitive)) title.prepend(entry.maker + " ");
            const auto mounts = entry.mounts.join(QStringLiteral(", "));
            title += QStringLiteral("  ·  ×%1").arg(locale().toString(entry.crop, 'g', 4));
            if (!mounts.isEmpty()) title += QStringLiteral("  ·  ") + mounts;
            list_->addItem(title);
        }
        filter();
        return true;
    }

    void updateCatalog()
    {
        refresh_->setEnabled(false);
        status_->setText(tr("Téléchargement du catalogue Lensfun…"));
        download_.clear();
        // La requête est identique pour toutes les images. Les critères et les EXIF restent locaux.
        QNetworkRequest request(source);
        request.setTransferTimeout(30000);
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);
        auto* reply = network_.get(request);
        reply->setReadBufferSize(512 * 1024);
        connect(reply, &QNetworkReply::readyRead, this, [this, reply] {
            download_ += reply->readAll();
            if (download_.size() > limit) reply->abort();
        });
        connect(reply, &QNetworkReply::finished, this, [this, reply] {
            reply->deleteLater();
            refresh_->setEnabled(true);
            if (reply->error() != QNetworkReply::NoError || download_.size() > limit) {
                status_->setText(tr("Téléchargement impossible. Vérifiez la connexion et réessayez."));
            } else if (!populate(download_)) {
                status_->setText(tr("Le catalogue reçu est illisible."));
            } else {
                // Ne remplacer le cache qu'après lecture d'un catalogue valide.
                QSaveFile file(cache_);
                if (cache_.isEmpty() || !file.open(QIODevice::WriteOnly) || file.write(download_) != download_.size() || !file.commit())
                    status_->setText(tr("Catalogue disponible pour cette session seulement."));
            }
            download_.clear();
        });
    }

public:
    LensSearch(QWidget* parent, const img::CameraInfo& camera) : QDialog(parent)
    {
        setObjectName("lensSearch");
        setWindowTitle(tr("Profils d’objectif Lensfun"));
        resize(620, 480);
        auto* layout = new QVBoxLayout(this);
        search_->setObjectName("lensQuery");
        search_->setPlaceholderText(tr("Fabricant, objectif ou monture"));
        search_->setClearButtonEnabled(true);
        search_->setText(QString::fromStdString(camera.lensModel));
        layout->addWidget(search_);
        list_->setObjectName("lensMatches");
        list_->setUniformItemSizes(true);
        layout->addWidget(list_, 1);
        status_->setObjectName("lensStatus");
        status_->setWordWrap(true);
        layout->addWidget(status_);
        auto* credit = new QLabel(tr("Profils rectilinéaires de <a href=\"https://lensfun.github.io/\">Lensfun</a> · "
                                     "<a href=\"https://creativecommons.org/licenses/by-sa/3.0/\">CC BY-SA 3.0</a>"));
        credit->setOpenExternalLinks(true);
        layout->addWidget(credit);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
        refresh_->setObjectName("lensRefresh");
        use_->setObjectName("lensUse");
        use_->setEnabled(false);
        use_->setDefault(true);
        buttons->addButton(refresh_, QDialogButtonBox::ActionRole);
        buttons->addButton(use_, QDialogButtonBox::AcceptRole);
        layout->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
        connect(list_, &QListWidget::itemActivated, this, &QDialog::accept);
        connect(refresh_, &QPushButton::clicked, this, &LensSearch::updateCatalog);
        connect(search_, &QLineEdit::textChanged, this, &LensSearch::filter);
        search_->selectAll();
        const auto dir = appfolders::writable(QStandardPaths::CacheLocation);
        if (!dir.isEmpty() && QDir().mkpath(dir)) cache_ = QDir(dir).filePath("lensfun.zip");
        QFile file(cache_);
        if (cache_.isEmpty() || !file.open(QIODevice::ReadOnly) || file.size() > limit || !populate(file.readAll())) updateCatalog();
    }

    QByteArray selection() const
    {
        const int row = list_->currentRow();
        if (row < 0 || list_->item(row)->isHidden()) return {};
        return profiles_[size_t(row)].xml;
    }
};
} // namespace

QByteArray choose(QWidget* parent, const img::CameraInfo& camera)
{
    LensSearch dialog(parent, camera);
    return dialog.exec() == QDialog::Accepted ? dialog.selection() : QByteArray();
}
} // namespace lensfun
