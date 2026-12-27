#include "ui/control/dialogs/AssessmentDialog.h"

#include "aero/palette.h"
#include "aero/text.h"
#include "data/control/Branding.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QLinearGradient>
#include <QPainter>
#include <QProgressBar>
#include <QPushButton>
#include <QVBoxLayout>

namespace ControlPanel {

namespace {

// Measured on Win7's window
const int DialogWidth = 400;
const int BannerHeight = 40;
const int SideMargin = 22;
const int BarHeight = 15;

// The band behind the step. Drawn and not loaded from a file, as Win7's own
// picture is Microsoft's
class Banner : public QWidget {
public:
    using QWidget::QWidget;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);

        // Pale blue through lavender to a dark blue
        QLinearGradient band(0, 0, width(), 0);
        band.setColorAt(0.00, QColor(0xDB, 0xE5, 0xF4));
        band.setColorAt(0.15, QColor(0xC8, 0xD6, 0xEF));
        band.setColorAt(0.35, QColor(0xB9, 0xBC, 0xEC));
        band.setColorAt(0.50, QColor(0xB2, 0xAA, 0xEA));
        band.setColorAt(0.60, QColor(0xA8, 0x97, 0xDE));
        band.setColorAt(0.70, QColor(0x8E, 0x86, 0xCB));
        band.setColorAt(0.83, QColor(0x68, 0x69, 0xA8));
        band.setColorAt(0.92, QColor(0x42, 0x50, 0x8B));
        band.setColorAt(1.00, QColor(0x1D, 0x35, 0x6A));
        painter.fillRect(rect(), band);

        // A little lighter towards the bottom
        QLinearGradient lift(0, 0, 0, height());
        lift.setColorAt(0.4, QColor(0xC8, 0xE0, 0xFF, 0x00));
        lift.setColorAt(1.0, QColor(0xC8, 0xE0, 0xFF, 0x30));
        painter.fillRect(rect(), lift);

        // The beam of light, leaning to the right at the top. A gradient runs
        // straight across the line it is given, so tilting that line tilts
        // the beam
        const double middle = width() * 0.665;
        const double reach = 72;
        QLinearGradient beam(QPointF(middle - reach, 20 - reach * 0.2),
                             QPointF(middle + reach, 20 + reach * 0.2));
        beam.setColorAt(0.28, QColor(0xFF, 0xE0, 0xF4, 0x00));
        beam.setColorAt(0.42, QColor(0xFF, 0xD8, 0xF0, 0x98));
        beam.setColorAt(0.51, QColor(0xFF, 0xF4, 0xFA, 0xE4));
        beam.setColorAt(0.62, QColor(0xFA, 0xF4, 0xFF, 0xB0));
        beam.setColorAt(0.78, QColor(0xF0, 0xEC, 0xFF, 0x38));
        beam.setColorAt(0.92, QColor(0xF0, 0xEC, 0xFF, 0x00));
        painter.fillRect(rect(), beam);
    }
};

} // namespace

AssessmentDialog::AssessmentDialog(QWidget *parent)
    : Aero::TaskDialog(parent, Branding::brand("Linux Experience Index"))
{
    setModal(true);
    // Win7's has a close button only
    setWindowFlags(Qt::Dialog | Qt::CustomizeWindowHint | Qt::WindowTitleHint
                   | Qt::WindowCloseButtonHint);

    // The banner reaches the edges, and the body brings its own margins
    setContentMargins(QMargins(0, 0, 0, 0));
    contentLayout()->setSpacing(0);

    auto *banner = new Banner;
    banner->setFixedHeight(BannerHeight);
    auto *bannerLayout = new QHBoxLayout(banner);
    bannerLayout->setContentsMargins(SideMargin, 0, SideMargin, 0);
    m_step = Aero::label(QString(), 12, Aero::Palette::Text);
    bannerLayout->addWidget(m_step, 1, Qt::AlignVCenter);
    contentLayout()->addWidget(banner);

    auto *body = new QWidget;
    auto *bodyLayout = new QVBoxLayout(body);
    bodyLayout->setContentsMargins(SideMargin, 10, SideMargin, 15);
    bodyLayout->setSpacing(10);
    contentLayout()->addWidget(body);

    bodyLayout->addWidget(Aero::label(
        "This might take a few minutes. Your screen might flash\n"
        "during the rating.", 9, Aero::Palette::Text));

    m_bar = new QProgressBar;
    m_bar->setRange(0, 100);
    m_bar->setTextVisible(false);
    m_bar->setFixedHeight(BarHeight);
    bodyLayout->addWidget(m_bar);

    setFooterMargins(QMargins(SideMargin, 10, SideMargin, 10));
    QPushButton *cancel = addButton("Cancel");
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);

    lockSize(DialogWidth);
}

void AssessmentDialog::setStep(const QString &step)
{
    m_step->setText(step);
}

void AssessmentDialog::setPercent(int percent)
{
    m_bar->setValue(percent);
}

} // namespace ControlPanel
