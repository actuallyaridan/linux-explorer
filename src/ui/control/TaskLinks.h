#pragma once

#include "ui/control/PageId.h"

#include <QString>
#include <QStringList>

class QWidget;

namespace Aero {
class LinkLabel;
}

namespace ControlPanel {

// Where the Control Panel's links go, by their text. The same text is on the
// home page, the categories, the sidebars and the pages, and goes to the same
// place from all of them: a page here when there is one, and otherwise the part
// of KDE that does the same.
//
// The text is the one with "Linux" in it, before Branding::brand()
LinkTarget taskTarget(const QString &text);

// Does what a click on a link with this text does, from a page of the Control
// Panel
void openTask(QWidget *from, const QString &text);

// A link for a page's content. When what it says is not its text in the table,
// as with "Change settings", task is
Aero::LinkLabel *taskLink(const QString &text, const QString &task = {});

// AeroThemePlasma's copy of Win7's Window Color window, or KDE's colours for a
// look without glass
QStringList windowColorCommand(bool glass);

} // namespace ControlPanel
