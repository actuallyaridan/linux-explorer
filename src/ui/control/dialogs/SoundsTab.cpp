#include "ui/control/dialogs/SoundsTab.h"

#include "MessageBoxes.h"
#include "aero/artwork.h"
#include "aero/icons.h"
#include "aero/palette.h"
#include "aero/text.h"
#include "data/control/Branding.h"

#include <QAudioOutput>
#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QMediaPlayer>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace ControlPanel {

namespace {

// What an entry in the scheme list stands for
enum SchemeKind { NoSounds, Theme, Saved };
const int KindRole = Qt::UserRole;
const int NameRole = Qt::UserRole + 1;

const char *const SavedSchemeKey = "sound/savedScheme";

QLabel *paragraph(const QString &text)
{
    QLabel *label = Aero::label(text);
    label->setWordWrap(true);
    return label;
}

int logonEvent()
{
    const QList<SoundEvent> &events = SoundScheme::events();
    for (int i = 0; i < events.size(); ++i) {
        if (events[i].id == QLatin1String("startkde"))
            return i;
    }
    return -1;
}

} // namespace

SoundsTab::SoundsTab(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("soundsTab"));
    setAttribute(Qt::WA_StyledBackground);
    setStyleSheet(Aero::panelSheet(QStringLiteral("soundsTab"),
                                   Aero::Palette::Surface));

    m_scheme = SoundScheme::current();
    // Still the scheme that was saved only if nothing changed since, here or
    // in System Settings
    const QString saved = QSettings().value(QLatin1String(SavedSchemeKey)).toString();
    if (SoundScheme::savedNames().contains(saved)
        && SoundScheme::saved(saved) == m_scheme)
        m_savedName = saved;

    auto *column = new QVBoxLayout(this);
    column->setContentsMargins(14, 10, 12, 11);
    column->setSpacing(4);

    column->addWidget(paragraph(Branding::brand(
        "A sound theme is a set of sounds applied to events in Linux and "
        "programs. You can select an existing scheme or save one you have "
        "modified.")));
    column->addSpacing(4);

    column->addWidget(Aero::label("Sound Scheme:"));
    auto *schemeRow = new QHBoxLayout;
    schemeRow->setSpacing(7);
    m_schemes = new QComboBox;
    schemeRow->addWidget(m_schemes, 1);
    m_saveAs = new QPushButton("Save As...");
    schemeRow->addWidget(m_saveAs);
    m_delete = new QPushButton("Delete");
    schemeRow->addWidget(m_delete);
    column->addLayout(schemeRow);
    column->addSpacing(4);

    column->addWidget(paragraph(
        "To change sounds, click a program event in the following list and "
        "then select a sound to apply. You can save the changes as a new "
        "sound scheme."));
    column->addSpacing(4);

    column->addWidget(Aero::label("Program Events:"));
    m_tree = new QTreeWidget;
    m_tree->setHeaderHidden(true);
    auto *system = new QTreeWidgetItem(m_tree, { Branding::os() });
    system->setIcon(0, Aero::themeIcon({"start-here", "computer"}));
    auto *explorer = new QTreeWidgetItem(m_tree, { Branding::brand("Linux Explorer") });
    explorer->setIcon(0, Aero::themeIcon({"system-file-manager", "folder"}));
    for (const SoundEvent &event : SoundScheme::events()) {
        QTreeWidgetItem *group = system;
        if (event.inExplorer)
            group = explorer;
        m_items << new QTreeWidgetItem(group, { Branding::brand(event.label) });
    }
    m_tree->expandAll();
    column->addWidget(m_tree, 1);

    m_logonSound = new QCheckBox(Branding::brand("Play Linux Startup sound"));
    Aero::setPointSize(m_logonSound, 9);
    m_logonSound->setVisible(logonEvent() >= 0);
    column->addWidget(m_logonSound);
    column->addSpacing(2);

    column->addWidget(Aero::label("Sounds:"));
    auto *soundRow = new QHBoxLayout;
    soundRow->setSpacing(7);
    m_sounds = new QComboBox;
    soundRow->addWidget(m_sounds, 1);
    m_test = new QPushButton("Test");
    // Drawn in, as the desktop may be set to show no icons on buttons
    m_test->setIcon(Aero::themeIcon({"media-playback-start"}));
    soundRow->addWidget(m_test);
    m_browse = new QPushButton("Browse...");
    soundRow->addWidget(m_browse);
    column->addLayout(soundRow);

    m_player = new QMediaPlayer(this);
    m_player->setAudioOutput(new QAudioOutput(this));

    // activated, not currentIndexChanged: only what the user picks counts
    connect(m_schemes, &QComboBox::activated, this, &SoundsTab::chooseScheme);
    connect(m_saveAs, &QPushButton::clicked, this, &SoundsTab::saveScheme);
    connect(m_delete, &QPushButton::clicked, this, &SoundsTab::deleteScheme);
    connect(m_tree, &QTreeWidget::currentItemChanged,
            this, &SoundsTab::refreshSoundList);
    connect(m_sounds, &QComboBox::activated, this, &SoundsTab::chooseSound);
    connect(m_test, &QPushButton::clicked, this, &SoundsTab::test);
    connect(m_browse, &QPushButton::clicked, this, &SoundsTab::browse);
    connect(m_logonSound, &QCheckBox::clicked, this, [this](bool checked) {
        m_scheme.choices[logonEvent()].on = checked;
        refresh();
        emit changed();
    });

    fillSchemes();
    refresh();
}

void SoundsTab::fillSchemes()
{
    m_schemes->clear();

    auto add = [this](const QString &text, SchemeKind kind, const QString &name) {
        m_schemes->addItem(text);
        const int row = m_schemes->count() - 1;
        m_schemes->setItemData(row, kind, KindRole);
        m_schemes->setItemData(row, name, NameRole);

        bool inUse = false;
        switch (kind) {
        case NoSounds:
            inUse = !m_scheme.enabled;
            break;
        case Theme:
            inUse = m_scheme.enabled && m_savedName.isEmpty() && m_scheme.theme == name;
            break;
        case Saved:
            inUse = m_scheme.enabled && m_savedName == name;
            break;
        }
        if (inUse)
            m_schemes->setCurrentIndex(row);
    };

    add("No Sounds", NoSounds, {});
    for (const SoundTheme &theme : SoundScheme::themes())
        add(theme.name, Theme, theme.id);
    for (const QString &name : SoundScheme::savedNames())
        add(name, Saved, name);
}

void SoundsTab::chooseScheme(int index)
{
    const QString name = m_schemes->itemData(index, NameRole).toString();
    switch (m_schemes->itemData(index, KindRole).toInt()) {
    case NoSounds:
        m_savedName.clear();
        m_scheme.enabled = false;
        break;
    case Theme:
        m_savedName.clear();
        m_scheme.setTheme(name);
        break;
    case Saved:
        m_savedName = name;
        m_scheme = SoundScheme::saved(name);
        break;
    }
    refresh();
    emit changed();
}

void SoundsTab::saveScheme()
{
    bool accepted = false;
    const QString name = QInputDialog::getText(this, "Save Scheme As",
                                               "Save this sound scheme as:",
                                               QLineEdit::Normal, m_savedName,
                                               &accepted).trimmed();
    if (!accepted || name.isEmpty())
        return;

    // Any of the installed ones, which would then be listed twice
    for (int row = 0; row < m_schemes->count(); ++row) {
        const bool saved = m_schemes->itemData(row, KindRole).toInt() == Saved;
        const QString listed = m_schemes->itemText(row).remove(" (modified)");
        if (!saved && listed.compare(name, Qt::CaseInsensitive) == 0) {
            MessageBoxes::showError(this, "Save Scheme As",
                                    QStringLiteral("There is already a sound scheme "
                                                   "named %1.").arg(name),
                                    "Choose another name.");
            return;
        }
    }

    m_scheme.save(name);
    m_savedName = name;
    fillSchemes();
    refresh();
    emit changed();
}

void SoundsTab::deleteScheme()
{
    SoundScheme::removeSaved(m_savedName);
    // Its sounds stay in use, as changes to the theme they started from
    m_savedName.clear();
    fillSchemes();
    refresh();
    emit changed();
}

void SoundsTab::refresh()
{
    // Win7 marks the scheme whose sounds were changed
    for (int row = 0; row < m_schemes->count(); ++row) {
        QString text = m_schemes->itemText(row).remove(" (modified)");
        const int kind = m_schemes->itemData(row, KindRole).toInt();
        bool modified = false;
        if (row == m_schemes->currentIndex() && kind == Theme)
            modified = m_scheme.isModified();
        else if (row == m_schemes->currentIndex() && kind == Saved)
            modified = m_scheme != SoundScheme::saved(m_savedName);
        if (modified)
            text += " (modified)";
        m_schemes->setItemText(row, text);
    }
    m_saveAs->setEnabled(m_scheme.enabled);
    m_delete->setEnabled(!m_savedName.isEmpty());

    // A speaker beside each event that makes a sound, and the same space left
    // empty beside the others
    const QIcon speaker = Aero::themeIcon({"audio-volume-high", "audio-speakers"});
    QPixmap empty(16, 16);
    empty.fill(Qt::transparent);
    for (int i = 0; i < m_items.size(); ++i) {
        if (m_scheme.fileFor(i).isEmpty())
            m_items[i]->setIcon(0, QIcon(empty));
        else
            m_items[i]->setIcon(0, speaker);
    }

    if (logonEvent() >= 0) {
        m_logonSound->setChecked(m_scheme.enabled
                                 && m_scheme.choices[logonEvent()].on);
        m_logonSound->setEnabled(m_scheme.enabled);
    }
    refreshSoundList();
}

int SoundsTab::selectedEvent() const
{
    return m_items.indexOf(m_tree->currentItem());
}

void SoundsTab::refreshSoundList()
{
    m_sounds->clear();
    const int event = selectedEvent();
    const bool editable = m_scheme.enabled && event >= 0;

    if (editable) {
        const QString file = m_scheme.fileFor(event);
        QStringList files = m_scheme.themeFiles();
        // One from elsewhere, through Browse or another theme
        if (!file.isEmpty() && !files.contains(file))
            files.prepend(file);

        m_sounds->addItem("(None)");
        for (const QString &path : std::as_const(files))
            m_sounds->addItem(QFileInfo(path).completeBaseName(), path);
        m_sounds->setCurrentIndex(qMax(0, m_sounds->findData(file)));
    }

    m_sounds->setEnabled(editable);
    m_browse->setEnabled(editable);
    m_test->setEnabled(editable && !m_scheme.fileFor(event).isEmpty());
}

void SoundsTab::chooseSound(int index)
{
    m_scheme.setFile(selectedEvent(), m_sounds->itemData(index).toString());
    refresh();
    emit changed();
}

void SoundsTab::browse()
{
    const int event = selectedEvent();
    // The formats KDE's event sounds can play
    const QString file = QFileDialog::getOpenFileName(
        this,
        QStringLiteral("Browse for new %1 sound.").arg(m_items[event]->text(0)),
        QFileInfo(m_scheme.fileFor(event)).absolutePath(),
        "Sounds (*.wav *.oga *.ogg)");
    if (file.isEmpty())
        return;
    m_scheme.setFile(event, file);
    refresh();
    emit changed();
}

void SoundsTab::test()
{
    m_player->stop();
    m_player->setSource(QUrl::fromLocalFile(m_scheme.fileFor(selectedEvent())));
    m_player->play();
}

void SoundsTab::apply()
{
    m_scheme.apply();
    QSettings().setValue(QLatin1String(SavedSchemeKey), m_savedName);
}

} // namespace ControlPanel
