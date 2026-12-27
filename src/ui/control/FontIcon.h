#pragma once

#include <QFont>
#include <QPixmap>
#include <QString>

namespace ControlPanel {

// Win7's icon for a font: a sheet of paper with a folded corner and a few
// letters of the font on it, three sheets for a font with several styles.
// Faded for one that is hidden or made for a script the user does not use
struct FontIcon {
    QFont font;
    QString sample;
    bool stack = false;
    bool faded = false;

    // Win7's large icon, the size everything about it was measured at
    static constexpr int LargeSize = 96;

    QPixmap pixmap(int size, qreal ratio) const;
};

} // namespace ControlPanel
