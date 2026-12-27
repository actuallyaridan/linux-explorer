#pragma once

#include <QCoreApplication>
#include <QProcess>

namespace ControlPanel {

// A program that a page or a dialog starts, which may still be running when the
// user leaves. As a child of the page it would be killed in the middle of the
// page being deleted, and Qt would report its end to what is left of the page.
//
// So it belongs to the application and deletes itself when it is done. Connect
// to it with the page as the context, and the page hears nothing once it is gone
inline QProcess *createPageProcess()
{
    auto *process = new QProcess(qApp);
    QObject::connect(process, &QProcess::finished, process, &QObject::deleteLater);
    QObject::connect(process, &QProcess::errorOccurred, process,
                     [process](QProcess::ProcessError error) {
        // Any other error is followed by finished()
        if (error == QProcess::FailedToStart)
            process->deleteLater();
    });
    return process;
}

} // namespace ControlPanel
