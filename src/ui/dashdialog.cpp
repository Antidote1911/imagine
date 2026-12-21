#include "dashdialog.h"

#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

int strokeDashIndex(const img::ShapeStroke& stroke)
{
    if (stroke.dashes.empty()) return 0;
    if (stroke.dashOffset == 0) {
        if (stroke.dashes == img::strokeDashes(1)) return 1;
        if (stroke.dashes == img::strokeDashes(2)) return 2;
    }
    return 3;
}

namespace {

class DashPreview final : public QWidget {
public:
    img::ShapeStroke stroke;

    void paintEvent(QPaintEvent*) override
    {
        // Même découpe que sur le canevas, notamment pour les tirets de longueur nulle.
        const int y = height() / 2;
        img::Path line;
        line.subpaths.push_back({false, {img::Knot::corner(12, y), img::Knot::corner(width() - 12, y)}});
        const auto coverage = img::strokeCoverage8(line, stroke, {0, y - 4, width(), 8});
        QImage strip(width(), 8, QImage::Format_ARGB32);
        const QRgb ink = palette().text().color().rgb() & 0x00ffffff;
        for (int j = 0; j < strip.height(); ++j) {
            auto* row = reinterpret_cast<QRgb*>(strip.scanLine(j));
            for (int x = 0; x < strip.width(); ++x)
                row[x] = ink | (unsigned(qRound(coverage[size_t(j * width() + x)] * 255)) << 24);
        }
        QPainter p(this);
        p.fillRect(rect(), palette().base());
        p.drawImage(0, y - 4, strip);
    }
};

} // namespace

bool editStrokeDashes(QWidget* parent, std::vector<float>& dashes, float& offset, img::LineCap cap)
{
    QDialog dlg(parent);
    dlg.setObjectName(QStringLiteral("strokeDashDialog"));
    dlg.setWindowTitle(QObject::tr("Options du contour"));
    auto* layout = new QVBoxLayout(&dlg);
    auto* preview = new DashPreview;
    preview->setMinimumSize(320, 52);
    layout->addWidget(preview);
    auto* units = new QLabel(QObject::tr("Les longueurs sont des multiples de l’épaisseur du contour."));
    units->setWordWrap(true);
    layout->addWidget(units);

    auto* form = new QFormLayout;
    auto* count = new QSpinBox;
    count->setObjectName(QStringLiteral("dashPairs"));
    count->setRange(1, 32); // 64 valeurs dans un contour natif
    std::vector<float> pattern = dashes.empty() ? img::strokeDashes(1) : dashes;
    if (pattern.size() % 2) {
        const auto repeat = pattern;
        pattern.insert(pattern.end(), repeat.begin(), repeat.end());
    }
    count->setValue(int(pattern.size() / 2));
    form->addRow(QObject::tr("Paires de tirets et d’espaces :"), count);
    auto* phase = new QDoubleSpinBox;
    phase->setObjectName(QStringLiteral("dashOffset"));
    phase->setRange(-1000, 1000);
    phase->setSingleStep(0.25);
    phase->setDecimals(3);
    phase->setValue(offset);
    form->addRow(QObject::tr("Décalage :"), phase);
    layout->addLayout(form);

    auto* area = new QScrollArea;
    area->setFrameShape(QFrame::NoFrame);
    area->setWidgetResizable(true);
    auto* fields = new QWidget;
    auto* grid = new QGridLayout(fields);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->addWidget(new QLabel(QObject::tr("Tiret")), 0, 1);
    grid->addWidget(new QLabel(QObject::tr("Espace")), 0, 2);
    grid->setColumnStretch(1, 1);
    grid->setColumnStretch(2, 1);
    grid->setAlignment(Qt::AlignTop);
    area->setWidget(fields);
    area->setFixedHeight(5 * (phase->sizeHint().height() + grid->verticalSpacing()));
    layout->addWidget(area);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    std::vector<QDoubleSpinBox*> values;
    std::vector<QLabel*> labels;
    const auto refresh = [&] {
        auto& stroke = preview->stroke;
        stroke.width = 6;
        stroke.cap = cap;
        stroke.dashOffset = float(phase->value());
        stroke.dashes.clear();
        bool ink = false;
        for (int i = 0; i < 2 * count->value(); ++i) {
            const double n = values[size_t(i)]->value();
            stroke.dashes.push_back(float(n));
            if (i % 2 == 0 && n > 0) ink = true;
        }
        // Un tiret nul et une extrémité ronde ou carrée forment un point.
        buttons->button(QDialogButtonBox::Ok)->setEnabled(ink || cap != img::LineCap::Butt);
        preview->update();
    };
    const auto resize = [&] {
        while (int(labels.size()) < count->value()) {
            const int row = int(labels.size()) + 1;
            auto* label = new QLabel(QString::number(row));
            labels.push_back(label);
            grid->addWidget(label, row, 0);
            for (int c = 0; c < 2; ++c) {
                auto* spin = new QDoubleSpinBox;
                spin->setObjectName((c ? QStringLiteral("dashGap%1") : QStringLiteral("dashLength%1")).arg(row));
                spin->setDecimals(3);
                spin->setRange(c ? 0.1 : 0, 1000);
                spin->setSingleStep(0.25);
                const size_t i = values.size();
                spin->setValue(i < pattern.size() ? pattern[i] : c ? 2 : 4);
                values.push_back(spin);
                grid->addWidget(spin, row, c + 1);
                QObject::connect(spin, &QDoubleSpinBox::valueChanged, &dlg, refresh);
            }
        }
        for (size_t i = 0; i < labels.size(); ++i) {
            const bool show = i < size_t(count->value());
            labels[i]->setVisible(show);
            values[2 * i]->setVisible(show);
            values[2 * i + 1]->setVisible(show);
        }
        refresh();
    };
    QObject::connect(count, &QSpinBox::valueChanged, &dlg, resize);
    QObject::connect(phase, &QDoubleSpinBox::valueChanged, &dlg, refresh);
    resize();
    if (dlg.exec() != QDialog::Accepted || !buttons->button(QDialogButtonBox::Ok)->isEnabled()) return false;
    dashes = preview->stroke.dashes;
    offset = preview->stroke.dashOffset;
    return true;
}
