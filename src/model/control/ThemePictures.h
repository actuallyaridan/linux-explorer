#pragma once

#include <QObject>
#include <QString>
#include <QStringList>

#include <functional>
#include <memory>

class QProcess;
class QTemporaryDir;

namespace ControlPanel {

// Copies the pictures of Windows 7's themes from the user's own Windows disc.
// They belong to Microsoft, so Explorer can't bring them. They go where
// DesktopThemes::aero() looks for them, in a folder named after each theme
class ThemePictures : public QObject {
    Q_OBJECT

public:
    explicit ThemePictures(QObject *parent = nullptr);
    ~ThemePictures() override;

    // Whether there is a theme without its pictures
    static bool missing();
    // Whether the program that reads the discs is installed
    static bool canImport();

    // Reads a disc image, or the install.wim that is on the disc
    void import(const QString &file);
    // Stops without a word, leaving nothing behind
    void cancel();

signals:
    void progressChanged(int percent);
    // With what went wrong, or nothing
    void finished(const QString &error);

private:
    // Lists an archive's files that match a pattern
    void list(const QString &archive, const QStringList &patterns,
              std::function<void(const QStringList &paths)> done);
    // Takes files out of an archive into the temporary folder. Its progress
    // covers the given part of the whole
    void extract(const QString &archive, const QStringList &paths, int from, int to,
                 std::function<void()> done);
    void run(const QStringList &arguments, int from, int to,
             std::function<void(const QByteArray &output)> done);

    void readDisc(const QString &file);
    void readImage(const QString &file);
    void copyPictures(const QStringList &paths);
    void fail(const QString &error);

    QProcess *m_process = nullptr;
    std::unique_ptr<QTemporaryDir> m_folder;
};

} // namespace ControlPanel
