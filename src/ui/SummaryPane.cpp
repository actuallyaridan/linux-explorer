#include "SummaryPane.h"

#include "aero/text.h"

#include <QFontMetrics>
#include <QPainter>

namespace {

// All measured on Win7
constexpr int PaneHeight = 53;
constexpr int IconSize = 48;
constexpr int IconLeft = 16;
constexpr int TextLeft = 77;
// The middle of each line of text
constexpr int FirstLine = 16;
constexpr int SecondLine = 34;
constexpr int LabelGap = 6;
constexpr int PropertyGap = 16;
// In columns, where a longer value is cut off
constexpr int ColumnValueWidth = 130;
constexpr int ColumnGap = 7;

constexpr QRgb kLabelColor = 0xFF5A6779;
constexpr QRgb kValueColor = 0xFF1E395B;

// Draws from x on and returns where it ended, shortening what does not fit
int drawText(QPainter *painter, int x, int middle, int end, const QString &text)
{
    const QFontMetrics metrics = painter->fontMetrics();
    const QString shown = metrics.elidedText(text, Qt::ElideRight, end - x);
    if (end <= x)
        return x;
    const QRect line(x, middle - metrics.height() / 2, end - x, metrics.height());
    painter->drawText(line, Qt::AlignLeft | Qt::AlignVCenter, shown);
    return x + metrics.horizontalAdvance(shown);
}

int drawProperties(QPainter *painter, int x, int middle, int end,
                   const QList<SummaryPane::Property> &properties)
{
    for (const SummaryPane::Property &property : properties) {
        if (!property.label.isEmpty()) {
            painter->setPen(QColor::fromRgba(kLabelColor));
            x = drawText(painter, x, middle, end, property.label + QLatin1Char(':'));
            x += LabelGap;
            painter->setPen(QColor::fromRgba(kValueColor));
        } else {
            painter->setPen(QColor::fromRgba(kLabelColor));
        }
        x = drawText(painter, x, middle, end, property.value) + PropertyGap;
    }
    return x;
}

void drawColumns(QPainter *painter, int x, int end,
                 const QList<SummaryPane::Property> &properties)
{
    const QFontMetrics metrics = painter->fontMetrics();
    for (int first = 0; first < properties.size(); first += 2) {
        const QList<SummaryPane::Property> column = properties.mid(first, 2);

        int labelWidth = 0;
        for (const SummaryPane::Property &property : column) {
            const QString label = property.label + QLatin1Char(':');
            labelWidth = qMax(labelWidth, metrics.horizontalAdvance(label));
        }
        const int valueLeft = x + labelWidth + LabelGap;
        const int valueEnd = qMin(end, valueLeft + ColumnValueWidth);

        int middle = FirstLine;
        for (const SummaryPane::Property &property : column) {
            const QString label = property.label + QLatin1Char(':');
            const int labelLeft = x + labelWidth - metrics.horizontalAdvance(label);
            painter->setPen(QColor::fromRgba(kLabelColor));
            drawText(painter, labelLeft, middle, end, label);
            painter->setPen(QColor::fromRgba(kValueColor));
            drawText(painter, valueLeft, middle, valueEnd, property.value);
            middle = SecondLine;
        }
        x = valueLeft + ColumnValueWidth + ColumnGap;
    }
}

} // namespace

SummaryPane::SummaryPane(QWidget *parent)
    : QWidget(parent)
{
    setFixedHeight(PaneHeight);
    Aero::setPointSize(this, 9);
}

void SummaryPane::showCount(const QIcon &icon, const QString &count,
                            const QList<Property> &below)
{
    showItem(icon, QString(), { { QString(), count } }, below);
}

void SummaryPane::showItem(const QIcon &icon, const QString &name,
                           const QList<Property> &beside, const QList<Property> &below)
{
    m_icon = icon;
    m_name = name;
    m_beside = beside;
    m_below = below;
    m_columns.clear();
    describe();
    update();
}

void SummaryPane::showColumns(const QIcon &icon, const QString &name,
                              const QList<Property> &properties)
{
    m_icon = icon;
    m_name = name;
    m_beside.clear();
    m_below.clear();
    m_columns = properties;
    describe();
    update();
}

// The text is painted, so a screen reader has to be told what it says
void SummaryPane::describe()
{
    QStringList spoken = { m_name };
    for (const Property &property : m_beside + m_below + m_columns)
        spoken << property.label + QLatin1Char(' ') + property.value;
    setAccessibleName(spoken.join(QLatin1Char(' ')).simplified());
}

void SummaryPane::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.fillRect(rect(), QColor(0xF1, 0xF5, 0xFB));
    // The shadow under the list, a line at a time
    constexpr QRgb shadow[] = { 0xFFCCD9EA, 0xFFD9E3F0, 0xFFE8EEF7, 0xFFEDF2F9, 0xFFF0F4FA };
    int y = 0;
    for (const QRgb color : shadow)
        painter.fillRect(0, y++, width(), 1, QColor::fromRgba(color));

    m_icon.paint(&painter, IconLeft, 3, IconSize, IconSize);

    const int end = width() - 8;
    int x = TextLeft;
    if (!m_name.isEmpty()) {
        painter.save();
        QFont larger = font();
        larger.setPointSize(10);
        painter.setFont(larger);
        painter.setPen(Qt::black);
        x = drawText(&painter, x, FirstLine, end, m_name) + LabelGap;
        painter.restore();
    }
    drawProperties(&painter, x, FirstLine, end, m_beside);
    drawProperties(&painter, TextLeft, SecondLine, end, m_below);
    drawColumns(&painter, x, end, m_columns);
}
