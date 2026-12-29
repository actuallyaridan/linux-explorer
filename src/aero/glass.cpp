#include "glass.h"

#include <QApplication>
#include <QEvent>
#include <QWidget>

namespace Aero {

namespace {

class PanelFilter : public QObject {
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::ParentChange && watched->isWidgetType()) {
            auto *widget = static_cast<QWidget *>(watched);
            // Menus and dialogs have a parent too, but remain windows
            if (!widget->isWindow()
                && widget->testAttribute(Qt::WA_TranslucentBackground)) {
                // Turning on the first turns on the second, but turning it off
                // leaves that alone, and the second is what stops the painting
                widget->setAttribute(Qt::WA_TranslucentBackground, false);
                widget->setAttribute(Qt::WA_NoSystemBackground, false);
            }
        }
        return QObject::eventFilter(watched, event);
    }
};

class GlassFilter : public QObject {
public:
    explicit GlassFilter(QWidget *window)
        : QObject(window)
        , m_window(window)
    {
        // On the application, whose filters run before the window's own. The
        // style has one there, and paints the background from it
        qApp->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        // Every time, as the style marks the window again whenever it prepares
        // it. Without the mark it leaves the background to the window
        if (watched == m_window && event->type() == QEvent::Paint)
            m_window->setAttribute(Qt::WA_StyledBackground, false);
        return QObject::eventFilter(watched, event);
    }

private:
    QWidget *m_window;
};

} // namespace

void keepPanelsOpaque(QApplication *app)
{
    app->installEventFilter(new PanelFilter(app));
}

void keepGlassClear(QWidget *window)
{
    new GlassFilter(window);
}

} // namespace Aero
