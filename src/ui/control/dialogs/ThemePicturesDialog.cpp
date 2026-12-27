#include "ui/control/dialogs/ThemePicturesDialog.h"

#include "MessageBoxes.h"
#include "aero/palette.h"
#include "aero/text.h"
#include "model/control/ThemePictures.h"
#include "ui/control/Win7Ui.h"

#include <QDesktopServices>
#include <QFileDialog>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QStackedLayout>
#include <QUrl>
#include <QVBoxLayout>

namespace ControlPanel {

namespace {

const int DialogWidth = 440;
const int BarHeight = 15;

const char *const SearchAddress = "https://archive.org/search?query=windows+7+iso";

} // namespace

ThemePicturesDialog::ThemePicturesDialog(QWidget *parent)
    : Aero::TaskDialog(parent, "Personalization")
    , m_pictures(new ThemePictures(this))
{
    setModal(true);
    contentLayout()->setSpacing(10);
    contentLayout()->addWidget(
        Aero::label("Get the Windows 7 pictures", 12, Aero::Palette::HeadingText));
    contentLayout()->addWidget(Win7::wrappedLabel(
        "The pictures of these themes belong to Microsoft, so they don't come with "
        "Explorer. They can be copied from a Windows 7 disc image (.iso), or from "
        "the install.wim file on a disc."));

    // Both take the same place, so the window keeps its size
    m_place = new QStackedLayout;
    m_search = new QWidget;
    auto *searchLayout = new QVBoxLayout(m_search);
    searchLayout->setContentsMargins(0, 0, 0, 0);
    searchLayout->setSpacing(3);
    Aero::LinkLabel *link = Win7::link("Search for a Windows 7 ISO on the Internet Archive");
    link->setToolTip(SearchAddress);
    connect(link, &Aero::LinkLabel::clicked, this, []() {
        QDesktopServices::openUrl(QUrl(SearchAddress));
    });
    searchLayout->addWidget(link, 0, Qt::AlignLeft);
    searchLayout->addWidget(Aero::label("Files there are uploaded by its users, not by Microsoft.",
                                        9, Aero::Palette::MutedText));
    m_place->addWidget(m_search);

    m_progress = new QWidget;
    auto *progressLayout = new QVBoxLayout(m_progress);
    progressLayout->setContentsMargins(0, 0, 0, 0);
    progressLayout->setSpacing(5);
    progressLayout->addWidget(
        Aero::label("Copying the pictures...", 9, Aero::Palette::Text));
    m_bar = new QProgressBar;
    m_bar->setRange(0, 100);
    m_bar->setTextVisible(false);
    m_bar->setFixedHeight(BarHeight);
    progressLayout->addWidget(m_bar);
    m_place->addWidget(m_progress);
    contentLayout()->addLayout(m_place);

    m_browse = addButton("Browse...");
    m_browse->setDefault(true);
    connect(m_browse, &QPushButton::clicked, this, &ThemePicturesDialog::browse);
    QPushButton *cancel = addButton("Cancel");
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    // The Close button and Escape stop it too
    connect(this, &QDialog::rejected, m_pictures, &ThemePictures::cancel);

    connect(m_pictures, &ThemePictures::progressChanged, m_bar, &QProgressBar::setValue);
    connect(m_pictures, &ThemePictures::finished, this, [this](const QString &error) {
        if (error.isEmpty()) {
            accept();
            return;
        }
        setCopying(false);
        MessageBoxes::showError(this, "Personalization",
                                "The pictures could not be copied.", error);
    });

    lockSize(DialogWidth);
}

void ThemePicturesDialog::browse()
{
    if (!ThemePictures::canImport()) {
        MessageBoxes::showError(this, "Personalization",
                                "Reading a Windows disc needs 7-Zip.",
                                "Install 7zip and try again.");
        return;
    }
    const QString file = QFileDialog::getOpenFileName(
        this, "Choose a Windows 7 disc", QString(),
        "Windows 7 disc (*.iso *.ISO *.wim *.WIM *.esd *.ESD)");
    if (file.isEmpty())
        return;
    setCopying(true);
    m_pictures->import(file);
}

void ThemePicturesDialog::setCopying(bool copying)
{
    m_bar->setValue(0);
    m_place->setCurrentWidget(copying ? m_progress : m_search);
    m_browse->setEnabled(!copying);
}

} // namespace ControlPanel
