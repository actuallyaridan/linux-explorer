#pragma once

#include <QPixmap>

namespace ControlPanel {

// The pictures of the Ease of Access Center that icon themes do not have, drawn
// after Win7's. Some are put together from the theme's own icons
namespace EaseIcons {

// A window under a magnifying glass, for Magnifier
QPixmap magnifier(int size, qreal ratio);
// A dark square behind a white one, for High Contrast
QPixmap contrast(int size, qreal ratio);
// The light bulb of the yellow strip
QPixmap bulb(int size, qreal ratio);
// A speech bubble, for alternatives to sounds
QPixmap bubble(int size, qreal ratio);
// Someone speaking into a headset, for other ways to give input
QPixmap speaker(int size, qreal ratio);
// Someone at a green board, for focusing on tasks
QPixmap reader(int size, qreal ratio);

} // namespace EaseIcons

} // namespace ControlPanel
