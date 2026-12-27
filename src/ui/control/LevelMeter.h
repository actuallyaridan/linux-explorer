#pragma once

#include <QPainter>
#include <QTimer>
#include <QWidget>

namespace ControlPanel {

// The level meter beside each device in Win7's Sound window: ten bars that
// light up from the bottom. Driven live via setLevel() from a real audio
// capture; no Q_OBJECT needed as it has no signals or slots of its own
class LevelMeter : public QWidget {
public:
    explicit LevelMeter(QWidget *parent = nullptr) : QWidget(parent)
    {
        setFixedSize(BarWidth, Bars * BarHeight + (Bars - 1) * Gap);
        m_fall.setInterval(30);
        QObject::connect(&m_fall, &QTimer::timeout, this, [this]() { fall(); });
    }

    // Jumps up at once and sinks back slowly, so short sounds can be seen
    void setLevel(int percent)
    {
        m_target = qBound(0, percent, 100);
        if (m_target > m_level) {
            m_level = m_target;
            update();
        }
        if (m_level > m_target && !m_fall.isActive())
            m_fall.start();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        // Rounded up, as any sound at all lights the first bar in Win7
        const int lit = (m_level * Bars + 99) / 100;
        QPainter painter(this);
        for (int i = 0; i < Bars; ++i) {
            const int top = height() - (i + 1) * BarHeight - i * Gap;
            QColor color(0xC1, 0xDC, 0xE2);
            if (i < lit)
                color = QColor(0x3C, 0xC4, 0x2E);
            painter.fillRect(0, top, BarWidth, BarHeight, color);
        }
    }

private:
    void fall()
    {
        m_level = qMax(m_target, m_level - 5);
        if (m_level == m_target)
            m_fall.stop();
        update();
    }

    // Measured on Win7's
    static constexpr int Bars = 10;
    static constexpr int BarWidth = 14;
    static constexpr int BarHeight = 3;
    static constexpr int Gap = 1;

    int m_level = 0;
    int m_target = 0;
    QTimer m_fall;
};

} // namespace ControlPanel
