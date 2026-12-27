#include "sounds.h"

#include <QAudioOutput>
#include <QCoreApplication>
#include <QHash>
#include <QMediaPlayer>
#include <QSoundEffect>
#include <QUrl>

namespace Aero {

namespace {

std::function<QString(const QString &)> &soundResolver()
{
    static std::function<QString(const QString &)> resolver =
        [](const QString &name) {
            return QStringLiteral("/usr/share/sounds/Windows 7/og/%1.wav").arg(name);
        };
    return resolver;
}

} // namespace

void playSound(const QString &name)
{
    const QString file = soundResolver()(name);
    if (file.isEmpty())
        return;

    // As in Windows, a new sound cuts off the one before it. Going through a
    // few themes would play their long sounds over each other
    static QMediaPlayer *player = nullptr;
    static QSoundEffect *last = nullptr;
    if (last)
        last->stop();
    if (player)
        player->stop();

    // QSoundEffect only plays wav, and some sound themes have compressed files
    if (!file.endsWith(QLatin1String(".wav"), Qt::CaseInsensitive)) {
        if (!player) {
            player = new QMediaPlayer(qApp);
            player->setAudioOutput(new QAudioOutput(player));
        }
        player->setSource(QUrl::fromLocalFile(file));
        player->play();
        return;
    }

    // A QSoundEffect has to outlive the play call, and the dialogs these come
    // from run their own event loop and then go away
    static QHash<QString, QSoundEffect *> effects;
    QSoundEffect *&effect = effects[file];
    if (!effect) {
        effect = new QSoundEffect(qApp);
        effect->setSource(QUrl::fromLocalFile(file));
        effect->setVolume(1.0f);
    }
    effect->play();
    last = effect;
}

void setSoundResolver(std::function<QString(const QString &name)> resolver)
{
    soundResolver() = std::move(resolver);
}

} // namespace Aero
