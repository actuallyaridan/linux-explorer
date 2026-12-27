#include "ui/control/pages/PersonalizationPage.h"

#include "MessageBoxes.h"
#include "aero/icons.h"
#include "aero/palette.h"
#include "aero/sounds.h"
#include "aero/text.h"
#include "model/control/ThemePictures.h"
#include "ui/control/Commands.h"
#include "ui/control/TaskLinks.h"
#include "ui/control/ThemeList.h"
#include "ui/control/Win7Ui.h"
#include "ui/control/dialogs/ThemePicturesDialog.h"

#include <QApplication>
#include <QDateTime>
#include <QEvent>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QPainter>
#include <QVBoxLayout>

namespace ControlPanel {

namespace {

// Measured on Win7's page
const int IconHeight = 48;
const int BackgroundWidth = 72;

// Win7's sign for "None" over a faded icon
QPixmap crossedOut(const QPixmap &icon)
{
    QPixmap pixmap(icon.size());
    pixmap.setDevicePixelRatio(icon.devicePixelRatio());
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setOpacity(0.6);
    painter.drawPixmap(0, 0, icon);
    painter.setOpacity(1);
    const QPointF middle(IconHeight / 2.0, IconHeight / 2.0);
    const double radius = 11.5;
    const QPointF slant(radius * 0.7, radius * 0.7);
    for (const auto &[color, width] : { std::pair(QColor(0x8E, 0x1E, 0x12), 6.0),
                                        std::pair(QColor(0xE2, 0x4A, 0x34), 4.0) }) {
        painter.setPen(QPen(color, width));
        painter.drawEllipse(middle, radius, radius);
        painter.drawLine(middle - slant, middle + slant);
    }
    return pixmap;
}

} // namespace

QList<SidebarLink> PersonalizationPage::sidebarLinks()
{
    return {
        Nav::command("Change desktop icons", kcm("kcm_icons")),
        Nav::command("Change mouse pointers", kcm("kcm_cursortheme")),
        Nav::command("Change your account picture", kcm("kcm_users")),
    };
}

QList<SidebarLink> PersonalizationPage::sidebarSeeAlso()
{
    return {
        Nav::command("Display", kcm("kcm_kscreen")),
        Nav::plain("Taskbar and Start Menu"),
        Nav::to("Ease of Access Center", PageId::EaseOfAccess),
    };
}

PersonalizationPage::PersonalizationPage(QScrollArea *sidebar, QWidget *parent)
    : QWidget(parent)
{
    auto *contentV = Win7::pageScaffold(this, sidebar, /*bottomMargin=*/10);
    new Win7::CornerHelpIcon(contentV);
    // The list reaches further to the right than other pages' text
    QMargins margins = contentV->contentsMargins();
    margins.setRight(14);
    contentV->setContentsMargins(margins);

    contentV->addWidget(
        Win7::pageTitle("Change the visuals and sounds on your computer"));
    contentV->addSpacing(8);
    contentV->addWidget(Win7::wrappedLabel(
        "Click a theme to change the desktop background, window color, sounds, "
        "and screen saver all at once."));
    contentV->addSpacing(5);

    // The border goes around the scroll bar too, which a style may leave out
    // when it is the list's own
    auto *border = new QFrame;
    border->setObjectName("themeBorder");
    border->setStyleSheet("#themeBorder { border: 1px solid #646464; }");
    auto *borderV = new QVBoxLayout(border);
    borderV->setContentsMargins(1, 1, 1, 1);
    m_list = new ThemeList;
    m_list->setMinimumHeight(200);
    borderV->addWidget(m_list);
    contentV->addWidget(border, 1);
    contentV->addSpacing(20);

    auto *row = new QHBoxLayout;
    row->setSpacing(0);
    m_background = addSetting(row, "Desktop Background", [this]() {
        launchDetached(this, kcm("kcm_wallpaper"));
    });
    m_color = addSetting(row, "Window Color", [this]() {
        launchDetached(this, windowColorCommand(m_current.glass.isValid()));
    });
    m_sounds = addSetting(row, "Sounds", [this]() {
        emit soundsRequested();
        refresh();
    });
    // Plasma has none any more, only a lock screen with a picture
    m_screenSaver = addSetting(row, "Screen Saver", [this]() {
        launchDetached(this, kcm("kcm_screenlocker"));
    });
    contentV->addLayout(row);

    const QSize iconSize(IconHeight, IconHeight);
    m_sounds.icon->setPixmap(
        Aero::themeIcon({"library-music", "preferences-desktop-sound"})
            .pixmap(iconSize, devicePixelRatioF()));
    m_screenSaver.icon->setPixmap(crossedOut(
        Aero::themeIcon({"preferences-desktop-screensaver", "video-display"})
            .pixmap(iconSize, devicePixelRatioF())));
    m_screenSaver.value->setText("None");

    connect(m_list, &ThemeList::themeClicked, this, &PersonalizationPage::chooseTheme);
    connect(m_list, &ThemeList::deleteRequested, this, &PersonalizationPage::deleteTheme);
    connect(m_list, &ThemeList::picturesReady, this, &PersonalizationPage::showSettings);

    refresh();
}

PersonalizationPage::~PersonalizationPage()
{
    // Leaving the page while a theme fades in must not leave the cursor behind
    setApplying(false);
}

PersonalizationPage::Setting PersonalizationPage::addSetting(
    QHBoxLayout *row, const QString &name, const std::function<void()> &open)
{
    Setting setting;
    auto *cell = new Win7::ClickableWidget;
    cell->setCursor(Qt::PointingHandCursor);
    cell->onClick = open;
    auto *column = new QVBoxLayout(cell);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(4);

    setting.icon = new QLabel;
    setting.icon->setFixedHeight(IconHeight);
    setting.icon->setAlignment(Qt::AlignCenter);
    column->addWidget(setting.icon);

    // The whole cell takes the click, so these let it through
    QLabel *link = Aero::label(name, 9, Aero::Palette::LinkText);
    link->setAlignment(Qt::AlignCenter);
    link->setAttribute(Qt::WA_TransparentForMouseEvents);
    column->addWidget(link);

    setting.value = Aero::label(QString(), 9, Aero::Palette::MutedText);
    setting.value->setAlignment(Qt::AlignCenter);
    setting.value->setAttribute(Qt::WA_TransparentForMouseEvents);
    // A long name is cut off rather than pushing the others aside
    setting.value->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    column->addWidget(setting.value);

    row->addWidget(cell, 1);
    return setting;
}

bool PersonalizationPage::event(QEvent *event)
{
    if (event->type() == QEvent::WindowActivate && m_loaded)
        refresh();
    return QWidget::event(event);
}

void PersonalizationPage::refresh()
{
    // The settings are half changed until a theme is all applied
    if (m_applying)
        return;
    const DesktopTheme now = DesktopThemes::current();
    // Not sameSettings alone, which lets an unknown background match any
    const bool changed = !m_loaded || !DesktopThemes::sameSettings(now, m_current)
        || now.wallpapers.isEmpty() != m_current.wallpapers.isEmpty();
    m_current = now;
    m_loaded = true;
    if (changed)
        fillList();
    showSettings();
}

void PersonalizationPage::fillList()
{
    QList<DesktopTheme> mine = DesktopThemes::mine();
    QList<DesktopTheme> aero = DesktopThemes::aero();
    const QList<DesktopTheme> global = DesktopThemes::global();

    // A theme that keeps the background is shown with the one there is
    const QStringList background = m_current.pictures();

    // The unsaved theme never counts, as it is the settings themselves
    const DesktopTheme *match = nullptr;
    const std::initializer_list<const QList<DesktopTheme> *> lists = { &mine, &aero, &global };
    for (const QList<DesktopTheme> *list : lists) {
        for (const DesktopTheme &theme : *list) {
            if (!match && theme.id != DesktopThemes::unsavedId()
                && DesktopThemes::sameSettings(theme, m_current))
                match = &theme;
        }
    }
    DesktopTheme::Kind currentKind = DesktopTheme::Kind::Mine;
    QString currentId = DesktopThemes::unsavedId();
    if (match) {
        currentKind = match->kind;
        currentId = match->id;
    } else {
        // Changed settings take the place of the last unsaved theme
        mine.removeIf([](const DesktopTheme &theme) {
            return theme.id == DesktopThemes::unsavedId();
        });
        mine.prepend(m_current);
    }

    auto *links = new QWidget;
    auto *linkRow = new QHBoxLayout(links);
    linkRow->setContentsMargins(0, 0, 10, 0);
    linkRow->setSpacing(28);
    if (!match) {
        Aero::LinkLabel *save = Win7::link("Save theme");
        connect(save, &Aero::LinkLabel::clicked,
                this, &PersonalizationPage::saveTheme, Qt::QueuedConnection);
        linkRow->addWidget(save);
    }
    // The themes online are global themes, which the download window applies at
    // a click. Next to AeroThemePlasma only backgrounds are safe to get
    const bool onlyBackgrounds = DesktopThemes::hasAeroThemePlasma();
    Aero::LinkLabel *more = Win7::link(onlyBackgrounds
                                           ? "Get more backgrounds online"
                                           : "Get more themes online");
    connect(more, &Aero::LinkLabel::clicked, this, [this, onlyBackgrounds]() {
        launchDetached(this, { "knewstuff-dialog6",
                               onlyBackgrounds
                                   ? "/usr/share/knsrcfiles/wallpaper.knsrc"
                                   : "/usr/share/knsrcfiles/lookandfeel.knsrc" });
    });
    linkRow->addWidget(more);

    m_list->clear();
    m_list->addGroup("My Themes", mine, links);
    if (!aero.isEmpty()) {
        Aero::LinkLabel *pictures = nullptr;
        if (ThemePictures::missing()) {
            pictures = Win7::link("Get the Windows 7 pictures");
            pictures->setContentsMargins(0, 0, 10, 0);
            connect(pictures, &Aero::LinkLabel::clicked,
                    this, &PersonalizationPage::getPictures, Qt::QueuedConnection);
        }
        m_list->addGroup("Aero Themes", aero, pictures);
    }
    if (!global.isEmpty())
        m_list->addGroup("Basic and High Contrast Themes", global);
    m_list->setCurrentBackground(background);
    m_list->finish();
    m_list->setCurrent(currentKind, currentId);
}

void PersonalizationPage::showSettings()
{
    auto setValue = [](const Setting &setting, const QString &text) {
        setting.value->setText(text);
        setting.value->setToolTip(text);
    };
    setValue(m_background, DesktopThemes::wallpaperName(m_current));
    setValue(m_color, DesktopThemes::colorName(m_current));
    setValue(m_sounds, DesktopThemes::soundName(m_current));

    const qreal ratio = devicePixelRatioF();
    const QImage picture = m_list->picture(m_current.pictures().value(0));
    if (picture.isNull()) {
        m_background.icon->setPixmap(
            Aero::themeIcon({"preferences-desktop-wallpaper"})
                .pixmap(QSize(IconHeight, IconHeight), ratio));
    } else {
        const QSize size(BackgroundWidth, IconHeight);
        QPixmap pixmap(size * ratio);
        pixmap.setDevicePixelRatio(ratio);
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawImage(QRect(QPoint(0, 0), size), picture);
        painter.end();
        m_background.icon->setPixmap(pixmap);
    }

    if (m_current.glass.isValid()) {
        QPixmap pixmap(QSize(IconHeight, IconHeight) * ratio);
        pixmap.setDevicePixelRatio(ratio);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        paintGlassSquare(painter, QRectF(0.5, 0.5, IconHeight - 1, IconHeight - 1),
                         m_current.glass);
        painter.end();
        m_color.icon->setPixmap(pixmap);
    } else {
        m_color.icon->setPixmap(
            Aero::themeIcon({"preferences-desktop-display-color",
                             "preferences-desktop-color"})
                .pixmap(QSize(IconHeight, IconHeight), ratio));
    }
}

void PersonalizationPage::chooseTheme(const DesktopTheme &theme)
{
    if (m_applying)
        return;

    // Settings that belong to no theme are kept, so they can be had back. A
    // theme that keeps the background doesn't bring it back, so then another
    // has to have it
    m_current = DesktopThemes::current();
    bool knownSettings = false;
    bool knownBackground = m_current.wallpapers.isEmpty();
    for (const QList<DesktopTheme> &list : { DesktopThemes::mine(), DesktopThemes::aero(),
                                             DesktopThemes::global() }) {
        for (const DesktopTheme &other : list) {
            if (DesktopThemes::sameBackground(other, m_current))
                knownBackground = true;
            if (other.id != DesktopThemes::unsavedId()
                && DesktopThemes::sameSettings(other, m_current))
                knownSettings = true;
        }
    }
    if (!(knownSettings && knownBackground) && theme.id != DesktopThemes::unsavedId())
        DesktopThemes::save(m_current);

    // Busy until the new background has faded in, as in Win7
    setApplying(true);
    m_list->setCurrent(theme.kind, theme.id);
    DesktopThemes::apply(theme, this, []() {
        // The new theme's own, as its sounds are in place by now
        Aero::playSound("Change Theme");
    }, [this](const QString &error) {
        setApplying(false);
        if (!error.isEmpty()) {
            MessageBoxes::showError(this, "Personalization",
                                    "The theme could not be applied.", error);
        }
        refresh();
    });
}

void PersonalizationPage::setApplying(bool applying)
{
    if (applying == m_applying)
        return;
    m_applying = applying;
    // Over all of Explorer, not just this page
    if (applying)
        QApplication::setOverrideCursor(Qt::WaitCursor);
    else
        QApplication::restoreOverrideCursor();
}

void PersonalizationPage::getPictures()
{
    ThemePicturesDialog dialog(this);
    if (dialog.exec() == QDialog::Accepted)
        fillList();
}

void PersonalizationPage::saveTheme()
{
    bool accepted = false;
    const QString name = QInputDialog::getText(this, "Save Theme As", "Theme name:",
                                               QLineEdit::Normal, QString(),
                                               &accepted).trimmed();
    if (!accepted || name.isEmpty())
        return;

    DesktopTheme theme = m_current;
    theme.name = name;
    // Replaces one of the same name, and is otherwise new
    theme.id = QString::number(QDateTime::currentMSecsSinceEpoch());
    for (const DesktopTheme &other : DesktopThemes::mine()) {
        if (other.id != DesktopThemes::unsavedId() && other.name == name)
            theme.id = other.id;
    }
    DesktopThemes::save(theme);
    DesktopThemes::remove(DesktopThemes::unsavedId());
    fillList();
}

void PersonalizationPage::deleteTheme(const DesktopTheme &theme)
{
    DesktopThemes::remove(theme.id);
    fillList();
}

} // namespace ControlPanel
