#pragma once

#include <QString>
#include <QWidget>

namespace ControlPanel {

// The Experience Index's base score, on Win7's glossy blue square with the
// waving window panes behind the digits. Drawn here and not loaded from a
// file, as Win7's own picture is Microsoft's
class ScoreBadge : public QWidget {
public:
    enum class Size {
        // The Experience Index page's
        Large,
        // The one in front of the rating on the System page, wider than high
        Small,
    };

    explicit ScoreBadge(QWidget *parent = nullptr, Size size = Size::Large);

    void setText(const QString &text);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QString m_text;
    Size m_size;
};

} // namespace ControlPanel
