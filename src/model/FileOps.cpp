#include "FileOps.h"
#include "AccessDialogs.h"
#include "FileProgressDialog.h"
#include "PropertiesDialog.h"

#include <KIO/ApplicationLauncherJob>
#include <KIO/AskUserActionInterface>
#include <KIO/CopyJob>
#include <KIO/DeleteJob>
#include <KIO/DropJob>
#include <KIO/EmptyTrashJob>
#include <KIO/FileUndoManager>
#include <KIO/JobTracker>
#include <KIO/JobUiDelegateFactory>
#include <KIO/MkpathJob>
#include <KIO/OpenUrlJob>
#include <KIO/Paste>
#include <KIO/PasteJob>
#include <KIO/RestoreJob>
#include <KIO/WidgetsAskUserActionHandler>
#include <KJobTrackerInterface>
#include <KMessageBox>
#include <KNotification>
#include <KPropertiesDialog>
#include <KService>
#include <KTerminalLauncherJob>
#include <KUrlMimeData>

#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QDropEvent>
#include <QMimeData>
#include <QProcess>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QStringList>
#include <functional>

namespace {

// The standard KIO delegate, so conflicts raise the desktop's usual dialogs
KJobUiDelegate *delegateFor(QWidget *window)
{
    return KIO::createDefaultJobUiDelegate(KJobUiDelegate::AutoHandlingEnabled, window);
}

// Reporting only, the job staying KIO's, and jobs hide their progress info so
// the desktop's global tracker does not show a second indicator
void showProgress(KJob *job, QWidget *window,
                  const QString &source, const QString &destination)
{
    // The dialog decides for itself when to appear and owns its lifetime
    new FileProgressDialog(job, source, destination, window);
}

// Win7 names the folder rather than the file in flight
QString parentPath(const QList<QUrl> &sources)
{
    if (sources.isEmpty())
        return {};
    return KIO::upUrl(sources.first()).toDisplayString(QUrl::PreferLocalFile);
}

QString translate(const char *text)
{
    return QCoreApplication::translate("FileOps", text);
}

// For a message with room for one name, falling back to the location
QString nameOf(const QUrl &url)
{
    const QString name = url.fileName();
    return name.isEmpty() ? url.toDisplayString(QUrl::PreferLocalFile) : name;
}

QString nameOf(const QList<QUrl> &urls)
{
    return urls.isEmpty() ? QString() : nameOf(urls.first());
}

// A permission refusal gets Windows' own wording and dialog and everything else
// keeps KIO's, so the automatic error box is off to stop the two both appearing
// while the delegate stays, the conflict prompts coming from it
void reportFailures(KJob *job, QWidget *window, const QString &title,
                    const QString &subject)
{
    if (KJobUiDelegate *delegate = job->uiDelegate())
        delegate->setAutoErrorHandlingEnabled(false);

    // The window when there is one, so the handler goes away with it
    QObject *context = job;
    if (window)
        context = window;

    QObject::connect(job, &KJob::result, context,
                     [window, title, subject](KJob *finished) {
        const int error = finished->error();
        // Cancelling is not a failure
        if (error == KJob::NoError || error == KIO::ERR_USER_CANCELED)
            return;
        if (AccessDialogs::isPermissionError(error))
            AccessDialogs::showFailure(window, title, subject);
        else
            KMessageBox::error(window, finished->errorString());
    });
}

// KIO's own delete confirmation, whose answer arrives asynchronously, so the
// work comes in as a continuation and each request gets a handler that deletes
// itself once answered, sharing one crossing two deletions in flight
void confirmThen(const QList<QUrl> &urls, QWidget *window,
                 KIO::AskUserActionInterface::DeletionType type,
                 std::function<void(const QList<QUrl> &)> perform)
{
    auto *handler = new KIO::WidgetsAskUserActionHandler;
    QObject::connect(handler, &KIO::AskUserActionInterface::askUserDeleteResult,
                     handler, [handler, perform = std::move(perform)](
                         bool allowDelete, const QList<QUrl> &confirmedUrls,
                         KIO::AskUserActionInterface::DeletionType, QWidget *) {
        if (allowDelete)
            perform(confirmedUrls);
        handler->deleteLater();
    });

    handler->askUserDelete(urls, type,
                           KIO::AskUserActionInterface::DefaultConfirmation, window);
}

bool s_pasteValid = false;
bool s_pasteAvailable = false;

// Resolved to a real path where one exists, which is what applications that
// cannot speak KIO paste
void putOnClipboard(const QList<KFileItem> &items, bool cut)
{
    if (items.isEmpty())
        return;

    QList<QUrl> urls;
    QList<QUrl> mostLocalUrls;
    urls.reserve(items.size());
    mostLocalUrls.reserve(items.size());
    for (const KFileItem &item : items) {
        urls.append(item.url());
        mostLocalUrls.append(item.mostLocalUrl());
    }

    auto *mimeData = new QMimeData;
    KUrlMimeData::setUrls(urls, mostLocalUrls, mimeData);
    KIO::setClipboardDataCut(mimeData, cut);
    QApplication::clipboard()->setMimeData(mimeData);

    // Directly as well as through the clipboard's own signal, so our own cut or
    // copy enables Paste even where the platform does not report it back to us
    s_pasteValid = false;
}

} // namespace

namespace FileOps {

void copy(const QList<QUrl> &sources, const QUrl &destination, QWidget *window)
{
    if (sources.isEmpty())
        return;
    KIO::CopyJob *job = KIO::copy(sources, destination, KIO::HideProgressInfo);
    job->setUiDelegate(delegateFor(window));
    reportFailures(job, window, translate("Error Copying File or Folder"),
                   translate("Cannot copy %1.").arg(nameOf(sources)));
    KIO::FileUndoManager::self()->recordCopyJob(job);
    showProgress(job, window, parentPath(sources),
                 destination.toDisplayString(QUrl::PreferLocalFile));
}

void move(const QList<QUrl> &sources, const QUrl &destination, QWidget *window)
{
    if (sources.isEmpty())
        return;
    KIO::CopyJob *job = KIO::move(sources, destination, KIO::HideProgressInfo);
    job->setUiDelegate(delegateFor(window));
    reportFailures(job, window, translate("Error Moving File or Folder"),
                   translate("Cannot move %1.").arg(nameOf(sources)));
    KIO::FileUndoManager::self()->recordCopyJob(job);
    showProgress(job, window, parentPath(sources),
                 destination.toDisplayString(QUrl::PreferLocalFile));
}

void moveToTrash(const QList<QUrl> &urls, QWidget *window)
{
    if (urls.isEmpty())
        return;

    confirmThen(urls, window, KIO::AskUserActionInterface::Trash,
                [window](const QList<QUrl> &confirmed) {
        KIO::CopyJob *job = KIO::trash(confirmed, KIO::HideProgressInfo);
        job->setUiDelegate(delegateFor(window));
        reportFailures(job, window, translate("Error Deleting File or Folder"),
                       translate("Cannot delete %1.").arg(nameOf(confirmed)));
        showProgress(job, window, parentPath(confirmed), QString());
        // Not recorded as a copy, or undo moves the files back from wherever
        // the trash put them instead of going through its own restore
        KIO::FileUndoManager::self()->recordJob(KIO::FileUndoManager::Trash, confirmed,
                                                QUrl(QStringLiteral("trash:/")), job);
    });
}

void deletePermanently(const QList<QUrl> &urls, QWidget *window)
{
    if (urls.isEmpty())
        return;

    confirmThen(urls, window, KIO::AskUserActionInterface::Delete,
                [window](const QList<QUrl> &confirmed) {
        // An undo entry that cannot restore the files is worse than none
        KIO::DeleteJob *job = KIO::del(confirmed, KIO::HideProgressInfo);
        job->setUiDelegate(delegateFor(window));
        reportFailures(job, window, translate("Error Deleting File or Folder"),
                       translate("Cannot delete %1.").arg(nameOf(confirmed)));
        showProgress(job, window, parentPath(confirmed), QString());
    });
}

void emptyTrash(QWidget *window)
{
    // KIO's own prompt, which takes no locations
    confirmThen({}, window, KIO::AskUserActionInterface::EmptyTrash,
                [window](const QList<QUrl> &) {
        KIO::EmptyTrashJob *job = KIO::emptyTrash();

        // This job cannot be told to hide its progress, so it registers with
        // the desktop's tracker and unregistering leaves ours the only dialog
        KIO::getJobTracker()->unregisterJob(job);

        job->setUiDelegate(delegateFor(window));
        reportFailures(job, window, translate("Error Deleting File or Folder"),
                       translate("The Recycle Bin could not be emptied."));
        showProgress(job, window, QString(), QString());

        // The desktop's own trash event, the one Dolphin sends, so the
        // empty trash sound plays and the popup shows if the user turned it
        // on in the notification settings
        QObject::connect(job, &KJob::result, [](KJob *finished) {
            if (finished->error() != KJob::NoError)
                return;
            KNotification::event(QStringLiteral("Trash: emptied"),
                                 translate("Recycle Bin Emptied"),
                                 translate("The Recycle Bin was emptied."),
                                 QStringLiteral("user-trash"),
                                 KNotification::DefaultEvent,
                                 QStringLiteral("plasma_workspace"));
        });
    });
}

namespace {

// Runs one or more renames and remembers where the first file ended up, so
// the view can select it once they are done
class RenameInstance
{
public:
    RenameInstance(QWidget *window, const QUrl &fallbackPath)
        : m_window(window)
        , m_renamedPaths()
    {
        m_renamedPaths.append(fallbackPath);
    }

    RenameInstance(QWidget *window, const QList<QUrl> &fallbackPaths)
        : m_window(window)
        , m_renamedPaths(fallbackPaths)
    {
    }

    QObject *context() const
    {
        return m_context;
    }

    QUrl renamedPath() const
    {
        Q_ASSERT((m_renamedPaths.length() == 1));
        return m_renamedPaths.value(0);
    }

    QList<QUrl> renamedPaths() const
    {
        return m_renamedPaths;
    }

    // Null when there is nothing to do, the name being empty or unchanged
    KIO::CopyJob *startRename(const QUrl &url, const QString &newName)
    {
        if (newName.isEmpty() || newName == url.fileName())
            return nullptr;

        QUrl target = url.adjusted(QUrl::RemoveFilename);
        target.setPath(target.path() + newName);

        KIO::CopyJob *job = KIO::moveAs(url, target);

        if (m_window)
            m_context = m_window;
        else
            m_context = job;

        QObject::connect(job, &KIO::CopyJob::copyingDone, context(),
                         [this](KIO::Job *finished, const QUrl &, const QUrl &newPath,
                                const QDateTime &, bool, bool) {
            const bool cancelled = finished->error() == KIO::ERR_USER_CANCELED;
            if (cancelled)
                return;

            if (!m_initialized) {
                m_renamedPaths.clear();
                m_initialized = true;
            }

            m_renamedPaths.append(newPath);
        });

        job->setUiDelegate(delegateFor(m_window));
        reportFailures(job, m_window, translate("Error Renaming File or Folder"),
                       translate("Cannot rename %1.").arg(nameOf(url)));
        KIO::FileUndoManager::self()->recordCopyJob(job);
        return job;
    }

private:
    QWidget *m_window = nullptr;
    QObject *m_context = nullptr;
    QList<QUrl> m_renamedPaths;
    bool m_initialized = false;
};

struct RenameStep {
    QUrl url;
    QString newName;
};

// One at a time, since firing them together races several jobs at overlapping
// target names and stacks their overwrite prompts on top of each other
bool renameChain(RenameInstance *instance, QList<RenameStep> steps)
{
    if (steps.isEmpty())
        return false;

    const RenameStep step = steps.takeFirst();
    KIO::CopyJob *job = instance->startRename(step.url, step.newName);

    // Nothing to do for this file, so straight on to the next
    if (!job)
        return renameChain(instance, steps);

    QObject::connect(job, &KJob::result, instance->context(),
                     [instance, steps](KJob *finished) {
        const bool cancelled = finished->error() == KIO::ERR_USER_CANCELED;
        if (!cancelled && renameChain(instance, steps))
            return;

        Q_EMIT GLOBAL_RENAME_CONTEXT.finishRenameBatch(instance->renamedPaths());
        delete instance;
    });

    return true;
}

} // namespace

bool rename(const QUrl &url, const QString &newName, QWidget *window)
{
    auto *instance = new RenameInstance(window, url);
    KIO::CopyJob *job = instance->startRename(url, newName);
    if (!job) {
        delete instance;
        return false;
    }

    QObject::connect(job, &KJob::result, instance->context(), [instance](KJob *) {
        Q_EMIT GLOBAL_RENAME_CONTEXT.finishRename(instance->renamedPath());
        delete instance;
    });
    return true;
}

bool renameBatch(const QList<KFileItem> &items, const QString &baseName,
                 QWidget *window)
{
    Q_ASSERT(!items.isEmpty());

    if (baseName.isEmpty())
        return false;

    if (items.size() == 1)
        return rename(items.first().url(), baseName, window);

    // The editor is prefilled with one file's real name, so an unchanged
    // commit still carries its extension and every file would end up with two
    QString stem = baseName;
    const QString firstName = items.constFirst().name();
    const int firstDot = firstName.lastIndexOf(QLatin1Char('.'));
    if (firstDot > 0) {
        const QString firstSuffix = firstName.mid(firstDot);
        if (stem.size() > firstSuffix.size() && stem.endsWith(firstSuffix))
            stem.chop(firstSuffix.size());
    }

    QList<QUrl> fallbackPaths;
    fallbackPaths.reserve(items.size());

    // Windows numbers from one, before the extension
    QList<RenameStep> steps;
    steps.reserve(items.size());
    int counter = 1;
    for (const KFileItem &item : items) {
        fallbackPaths.append(item.url());

        const QString name = item.name();
        const int dot = name.lastIndexOf(QLatin1Char('.'));
        const bool keepsExtension = dot > 0 && !item.isDir();
        const QString suffix = keepsExtension ? name.mid(dot) : QString();

        const QString newName = QStringLiteral("%1 (%2)%3")
                                    .arg(stem)
                                    .arg(counter)
                                    .arg(suffix);
        steps.append({item.url(), newName});
        ++counter;
    }

    auto *instance = new RenameInstance(window, fallbackPaths);
    if (!renameChain(instance, steps)) {
        delete instance;
        return false;
    }
    return true;
}

void extractArchive(const QUrl &archiveUrl, const QUrl &destination,
                    QWidget *window)
{
    if (!archiveUrl.isValid() || !destination.isValid())
        return;

    // Copied as the chosen folder, or the contents land in a real directory
    // named after the archive instead
    KIO::CopyJob *job = KIO::copyAs(archiveUrl, destination, KIO::HideProgressInfo);
    job->setUiDelegate(delegateFor(window));
    reportFailures(job, window,
                   translate("Extract Compressed (Zipped) Folders"),
                   translate("Cannot extract %1.").arg(nameOf(archiveUrl)));
    KIO::FileUndoManager::self()->recordCopyJob(job);
    showProgress(job, window, archiveUrl.toDisplayString(QUrl::PreferLocalFile),
                 destination.toDisplayString(QUrl::PreferLocalFile));
}

bool canCompress()
{
    return !QStandardPaths::findExecutable(QStringLiteral("ark")).isEmpty();
}

bool compress(const QList<QUrl> &sources, QWidget *window)
{
    Q_UNUSED(window)
    if (sources.isEmpty() || !canCompress())
        return false;

    // The one operation not going through KIO, whose archive workers are read
    // only, and Ark is asked for its dialogless mode, which names the archive
    // after its contents the way Win7 does
    QStringList arguments{QStringLiteral("--batch"),
                          QStringLiteral("--autofilename"),
                          QStringLiteral("zip")};
    for (const QUrl &url : sources)
        arguments << url.toLocalFile();

    return QProcess::startDetached(QStringLiteral("ark"), arguments,
                                   KIO::upUrl(sources.first()).toLocalFile());
}

void createFolder(const QUrl &parentDir, const QString &name, QWidget *window)
{
    if (name.isEmpty())
        return;

    QUrl target = parentDir;
    target.setPath(parentDir.path() + QLatin1Char('/') + name);

    KIO::MkpathJob *job = KIO::mkpath(target, parentDir);
    job->setUiDelegate(delegateFor(window));
    reportFailures(job, window, translate("Unable to create folder"),
                   translate("Cannot create the folder %1.").arg(name));
    KIO::FileUndoManager::self()->recordJob(KIO::FileUndoManager::Mkpath, {},
                                            target, job);
}

void createLink(const QList<QUrl> &sources, const QUrl &destination, QWidget *window)
{
    if (sources.isEmpty())
        return;
    KIO::CopyJob *job = KIO::link(sources, destination, KIO::HideProgressInfo);
    job->setUiDelegate(delegateFor(window));
    reportFailures(job, window, translate("Error Creating Shortcut"),
                   translate("Cannot create a shortcut to %1.")
                       .arg(nameOf(sources)));
    KIO::FileUndoManager::self()->recordCopyJob(job);
}

void restoreFromTrash(const QList<QUrl> &urls, QWidget *window)
{
    if (urls.isEmpty())
        return;

    // No confirmation, restoring destroying nothing and Windows not asking
    KIO::RestoreJob *job = KIO::restoreFromTrash(urls, KIO::HideProgressInfo);
    job->setUiDelegate(delegateFor(window));
    reportFailures(job, window, translate("Error Restoring File or Folder"),
                   translate("Cannot restore %1.").arg(nameOf(urls)));
    showProgress(job, window, QStringLiteral("trash:/"), QString());
}

void copyToClipboard(const QList<KFileItem> &items)
{
    putOnClipboard(items, false);
}

void cutToClipboard(const QList<KFileItem> &items)
{
    putOnClipboard(items, true);
}

bool canPaste()
{
    // Reading the clipboard is a blocking round trip to whichever application
    // owns it, and this is asked on every selection change, so the answer is
    // kept until the clipboard says it changed
    static bool watching = false;
    if (!watching) {
        watching = true;
        QObject::connect(QApplication::clipboard(), &QClipboard::dataChanged,
                         qApp, [] { s_pasteValid = false; });
    }

    if (!s_pasteValid) {
        const QMimeData *mimeData = QApplication::clipboard()->mimeData();
        s_pasteAvailable = mimeData && KIO::canPasteMimeData(mimeData);
        s_pasteValid = true;
    }
    return s_pasteAvailable;
}

void pasteFromClipboard(const QUrl &destination, QWidget *window)
{
    const QMimeData *mimeData = QApplication::clipboard()->mimeData();
    if (!mimeData || !KIO::canPasteMimeData(mimeData))
        return;

    // Not a paste job, which transfers in a subjob and reports none of its
    // progress, leaving the dialog blank, where a copy job reports it all
    const QList<QUrl> urls = KUrlMimeData::urlsFromMimeData(mimeData);
    if (!urls.isEmpty()) {
        if (KIO::isClipboardDataCut(mimeData))
            move(urls, destination, window);
        else
            copy(urls, destination, window);
        return;
    }

    // Anything that is not a file is pasted into a new one, and those finish
    // at once so the missing progress costs nothing
    KIO::PasteJob *job = KIO::paste(mimeData, destination, KIO::HideProgressInfo);
    job->setUiDelegate(delegateFor(window));
    reportFailures(job, window, translate("Error Copying File or Folder"),
                   translate("Cannot paste into %1.").arg(nameOf(destination)));
}

void dropOn(QDropEvent *event, const QUrl &destination, QWidget *window)
{
    if (!event || !destination.isValid())
        return;

    // A folder let go of over itself is a cancelled drag, not a move into
    // itself, so nothing happens, the way Win7 does it
    const QList<QUrl> dropped = KUrlMimeData::urlsFromMimeData(event->mimeData());
    const QUrl target = destination.adjusted(QUrl::StripTrailingSlash);
    for (const QUrl &url : dropped) {
        if (url.adjusted(QUrl::StripTrailingSlash) == target) {
            event->ignore();
            return;
        }
    }

    KIO::DropJob *job = KIO::drop(event, destination, KIO::HideProgressInfo);
    job->setUiDelegate(delegateFor(window));
    // Which of copy, move and link this became is not known yet, so the
    // message names where the files were going
    reportFailures(job, window, translate("Error Copying File or Folder"),
                   translate("Cannot copy to %1.").arg(nameOf(destination)));

    // A drop reports no progress of its own, and waiting for the copy job it
    // starts is what lets the dialog show a real percentage
    QObject::connect(job, &KIO::DropJob::copyJobStarted, window,
                     [window](KIO::CopyJob *copyJob) {
        showProgress(copyJob, window,
                     parentPath(copyJob->srcUrls()),
                     copyJob->destUrl().toDisplayString(QUrl::PreferLocalFile));
    });
}

void copyPathToClipboard(const QList<KFileItem> &items)
{
    if (items.isEmpty())
        return;

    QStringList paths;
    paths.reserve(items.size());
    for (const KFileItem &item : items) {
        // A local file yields a plain path, and remote locations keep their
        // full form, having no path to prefer
        paths.append(item.url().toDisplayString(QUrl::PreferLocalFile));
    }
    QApplication::clipboard()->setText(paths.join(QLatin1Char('\n')));
}

void openItem(const KFileItem &item, QWidget *window)
{
    if (item.isNull())
        return;

    auto *job = new KIO::OpenUrlJob(item.url(), item.mimetype());
    job->setUiDelegate(delegateFor(window));
    job->setShowOpenOrExecuteDialog(true);   // the run or display prompt
    job->start();
}

void openWith(const QList<KFileItem> &items, QWidget *window)
{
    if (items.isEmpty())
        return;

    QList<QUrl> urls;
    urls.reserve(items.size());
    for (const KFileItem &item : items)
        urls.append(item.url());

    // With no application set the desktop shows its own open with dialog
    auto *job = new KIO::ApplicationLauncherJob();
    job->setUrls(urls);
    job->setUiDelegate(delegateFor(window));
    job->start();
}

void openTerminalAt(const QUrl &directory, QWidget *window)
{
    if (!directory.isLocalFile())
        return;   // there is no working directory to hand a shell for a remote URL

    auto *job = new KTerminalLauncherJob(QString());
    job->setWorkingDirectory(directory.toLocalFile());
    job->setUiDelegate(delegateFor(window));
    job->start();
}

bool openApplication(const QStringList &desktopNames, QWidget *window)
{
    for (const QString &name : desktopNames) {
        const KService::Ptr service = KService::serviceByDesktopName(name);
        if (!service)
            continue;

        auto *job = new KIO::ApplicationLauncherJob(service);
        job->setUiDelegate(delegateFor(window));
        job->start();
        return true;
    }
    return false;
}

void showProperties(const QList<KFileItem> &items, QWidget *window)
{
    if (items.isEmpty())
        return;

    // Ours covers a single local file or folder so far, and a drive's root
    // keeps KDE's until it has Win7's pie chart, everything else going to KDE
    if (items.size() == 1) {
        const KFileItem &item = items.first();
        const QString path = item.localPath();
        const bool isLocal = item.url().isLocalFile();
        const bool isDriveRoot =
            QStorageInfo(path).rootPath() == QDir::cleanPath(path);

        if (isLocal && !isDriveRoot) {
            auto *dialog = new PropertiesDialog(item, window);
            dialog->setAttribute(Qt::WA_DeleteOnClose);
            dialog->show();
            return;
        }
    }

    auto *dialog = new KPropertiesDialog(KFileItemList(items), window);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->show();
}

void undo()
{
    KIO::FileUndoManager::self()->undo();
}

bool isUndoAvailable()
{
    return KIO::FileUndoManager::self()->isUndoAvailable();
}

} // namespace FileOps
