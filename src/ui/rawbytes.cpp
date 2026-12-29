#include "rawbytes.h"

#include "core/imagefile.h"
#include "session.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QSpinBox>

#include <array>
#include <climits>
#include <cmath>
#include <cstring>

namespace rawbytes {

namespace {
constexpr int kMaxSide = 300000;
QString tr(const char* text) { return QCoreApplication::translate("RawBytes", text); }
}

QString Layout::text() const
{
    return QStringLiteral("%1:%2,%3,%4,%5,%6,%7,%8").arg(QLatin1String(kFormat)).arg(width).arg(height).arg(channels).arg(depth).arg(int(ibm)).arg(int(interleaved)).arg(header);
}

std::optional<Layout> layout(const QString& format)
{
    if (!format.startsWith(QLatin1String(kFormat) + QLatin1Char(':'))) return std::nullopt;
    const QStringList parts = format.mid(int(qstrlen(kFormat)) + 1).split(QLatin1Char(','));
    if (parts.size() != 7) return std::nullopt;
    std::array<qint64, 7> v{};
    for (int i = 0; i < 7; ++i) {
        bool ok = false;
        v[size_t(i)] = parts[i].toLongLong(&ok);
        if (!ok || v[size_t(i)] < 0) return std::nullopt;
    }
    if (v[0] < 1 || v[0] > kMaxSide || v[1] < 1 || v[1] > kMaxSide || (v[2] != 1 && v[2] != 3) || (v[3] != 8 && v[3] != 16)) return std::nullopt;
    return Layout{int(v[0]), int(v[1]), int(v[2]), int(v[3]), v[4] != 0, v[5] != 0, v[6]};
}

Layout guess(qint64 size)
{
    Layout l;
    if (const auto side = qint64(std::llround(std::sqrt(double(size)))); side <= kMaxSide && side * side == size) l.width = l.height = int(side);
    return l;
}

bool read(const QString& path, const Layout& l, img::Document& doc, QString& error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        error = file.errorString();
        return false;
    }
    if (l.bytes() != file.size()) {
        error = tr("Ces dimensions demandent %1 octets, le fichier en a %2.").arg(QLocale().toString(l.bytes()), QLocale().toString(file.size()));
        return false;
    }
    img::FlatImage flat;
    const img::PixelFormat format{l.channels == 1 ? img::ColorMode::Grayscale : img::ColorMode::Rgb, l.depth == 8 ? img::SampleType::U8 : img::SampleType::U16};
    if (!flat.allocate(l.width, l.height, format)) {
        error = tr("Image trop grande.");
        return false;
    }
    const QByteArray data = file.readAll().mid(l.header);
    if (data.size() != l.bytes() - l.header) {
        error = file.errorString();
        return false;
    }
    const auto* in = reinterpret_cast<const uint8_t*>(data.constData());
    const size_t pixels = flat.pixels(), channels = size_t(l.channels);
    for (size_t i = 0; i < pixels; ++i) {
        for (size_t c = 0; c < channels; ++c) {
            const size_t at = l.interleaved ? i * channels + c : c * pixels + i;
            if (l.depth == 8) flat.at(i)[c] = in[at];
            else {
                const uint16_t v = uint16_t(in[at * 2 + (l.ibm ? 1 : 0)] << 8 | in[at * 2 + (l.ibm ? 0 : 1)]);
                std::memcpy(flat.at(i) + c * 2, &v, 2);
            }
        }
        if (l.depth == 8) flat.at(i)[channels] = 255;
        else {
            constexpr uint16_t full = 65535;
            std::memcpy(flat.at(i) + channels * 2, &full, 2);
        }
    }
    doc = img::documentFromFlat(flat, Session::tr("Arrière-plan").toStdString(), Session::tr("Calque 0").toStdString());
    doc.sourceReadOnly = true; // rien n'écrit ce format : Enregistrer demande un autre fichier
    return true;
}

std::optional<Layout> ask(QWidget* parent, const QString& path)
{
    const qint64 size = QFileInfo(path).size();
    Layout l = guess(size);
    QDialog dlg(parent);
    dlg.setObjectName(QStringLiteral("rawBytesDialog"));
    dlg.setWindowTitle(tr("Options Photoshop Raw"));
    auto* form = new QFormLayout(&dlg);
    auto* described = new QLabel(tr("Description de « %1 » (%2 octets)").arg(QFileInfo(path).fileName(), QLocale().toString(size)));
    described->setTextFormat(Qt::PlainText);
    described->setWordWrap(true);
    form->addRow(described);
    const auto number = [&](const QString& label, const char* name, int low, int high, int value, const QString& unit) {
        auto* spin = new QSpinBox;
        spin->setObjectName(QLatin1String(name));
        spin->setRange(low, high);
        spin->setValue(value);
        spin->setSuffix(unit);
        form->addRow(label, spin);
        return spin;
    };
    const int side = int(std::clamp<qint64>(size, 1, kMaxSide));
    auto* width = number(tr("Largeur :"), "rawWidth", 0, side, l.width, tr(" pixels"));
    auto* height = number(tr("Hauteur :"), "rawHeight", 0, side, l.height, tr(" pixels"));
    const auto list = [&](const QString& label, const char* name, std::initializer_list<std::pair<QString, int>> items) {
        auto* box = new QComboBox;
        box->setObjectName(QLatin1String(name));
        for (const auto& [text, data] : items) box->addItem(text, data);
        form->addRow(label, box);
        return box;
    };
    auto* channels = list(tr("Couches :"), "rawChannels", {{tr("1 (niveaux de gris)"), 1}, {tr("3 (RVB)"), 3}});
    auto* interleaved = new QCheckBox(tr("Entrelacé"));
    interleaved->setObjectName(QStringLiteral("rawInterleaved"));
    interleaved->setChecked(true);
    form->addRow(QString(), interleaved);
    auto* depth = list(tr("Profondeur :"), "rawDepth", {{tr("8 bits"), 8}, {tr("16 bits"), 16}});
    auto* order = list(tr("Ordre des octets :"), "rawOrder", {{QStringLiteral("Mac"), 0}, {QStringLiteral("IBM PC"), 1}});
    auto* header = number(tr("En-tête :"), "rawHeader", 0, int(std::clamp<qint64>(size - 1, 0, INT_MAX)), 0, tr(" octets"));
    auto* note = new QLabel;
    note->setObjectName(QStringLiteral("rawNote"));
    note->setWordWrap(true);
    note->setMinimumHeight(2 * note->fontMetrics().lineSpacing());
    form->addRow(note);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("OK"));
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("Annuler"));
    form->addRow(buttons);
    const auto refresh = [&] {
        l = {width->value(), height->value(), channels->currentData().toInt(), depth->currentData().toInt(), order->currentData().toInt() == 1, interleaved->isChecked(), header->value()};
        interleaved->setEnabled(l.channels > 1);
        order->setEnabled(l.depth > 8);
        const bool sized = l.width > 0 && l.height > 0;
        note->setText(!sized ? tr("Indiquez une largeur et une hauteur.")
                      : l.bytes() == size ? QString()
                                          : tr("Ces dimensions demandent %1 octets, le fichier en a %2.").arg(QLocale().toString(l.bytes()), QLocale().toString(size)));
        buttons->button(QDialogButtonBox::Ok)->setEnabled(sized && l.bytes() == size);
    };
    for (QSpinBox* s : {width, height, header}) QObject::connect(s, &QSpinBox::valueChanged, &dlg, refresh);
    for (QComboBox* c : {channels, depth, order}) QObject::connect(c, &QComboBox::currentIndexChanged, &dlg, refresh);
    QObject::connect(interleaved, &QCheckBox::toggled, &dlg, refresh);
    refresh();
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    return l;
}

} // namespace rawbytes
