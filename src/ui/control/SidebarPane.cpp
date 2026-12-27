#include "ui/control/SidebarPane.h"

#include <QImage>
#include <QLinearGradient>
#include <QPainter>

#include <algorithm>
#include <cmath>

namespace ControlPanel {

namespace {

// Below this the background is one flat colour, however tall the window is
const int GradientHeight = 650;

// The beams fade out before this
const int BeamsWidth = 200;
const int BeamsHeight = 520;

// How far a beam moves down for each pixel it moves right
const double BeamSlope = 1.8;

// 0 before from, 1 after to, and a smooth curve in between
double smoothStep(double from, double to, double value)
{
    const double t = std::clamp((value - from) / (to - from), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

// How much white the beams add at a point, from 0 to 1
double beamLight(double x, double y)
{
    // Where the slanted line through this point meets the top edge. The same
    // number all along a beam, so a beam is just a range of it
    const double across = x - y / BeamSlope;

    // The wide one from the top left corner: a clear left edge, and a right
    // side that fades away
    const double wideFade = std::pow(std::max(0.0, 1.0 - y / 480.0), 1.6);
    const double wide = 0.50 * smoothStep(-26, 20, across)
        * (1.0 - smoothStep(75, 138, across)) * wideFade;

    // A faint one in the top right corner
    const double cornerFade = std::max(0.0, 1.0 - y / 260.0);
    const double corner = 0.13 * smoothStep(136, 160, across)
        * (1.0 - smoothStep(165, 195, across)) * cornerFade;

    // Its light still spreads to the right further down
    const double spread = 0.17 * smoothStep(-26, 0, across)
        * smoothStep(120, 220, y) * (1.0 - smoothStep(260, 440, y));

    // Two shorter ones that come in from the left edge
    const double middle = 0.23 * smoothStep(-212, -196, across)
        * (1.0 - smoothStep(-156, -140, across))
        * (1.0 - smoothStep(330, 490, y));
    const double low = 0.12 * smoothStep(-300, -270, across)
        * (1.0 - smoothStep(-262, -250, across))
        * (1.0 - smoothStep(440, 520, y));

    return std::min(1.0, wide + corner + spread + middle + low);
}

// White with the beams as its transparency, worked out once and kept
const QImage &beams()
{
    static const QImage image = []() {
        QImage result(BeamsWidth, BeamsHeight, QImage::Format_ARGB32);
        for (int y = 0; y < BeamsHeight; ++y) {
            for (int x = 0; x < BeamsWidth; ++x) {
                const int alpha = int(std::lround(255.0 * beamLight(x, y)));
                result.setPixel(x, y, qRgba(255, 255, 255, alpha));
            }
        }
        return result;
    }();
    return image;
}

} // namespace

void SidebarPane::paintEvent(QPaintEvent *)
{
    QLinearGradient gradient(0, 0, 0, GradientHeight);
    gradient.setColorAt(0.0, QColor(0xDC, 0xE6, 0xF4));
    gradient.setColorAt(0.33, QColor(0xE0, 0xEA, 0xF7));
    gradient.setColorAt(0.66, QColor(0xE5, 0xEF, 0xFB));
    gradient.setColorAt(1.0, QColor(0xE9, 0xF3, 0xFF));

    QPainter painter(this);
    painter.fillRect(rect(), gradient);
    painter.drawImage(0, 0, beams());
}

} // namespace ControlPanel
