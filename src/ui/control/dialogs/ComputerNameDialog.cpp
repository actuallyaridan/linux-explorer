#include "ui/control/dialogs/ComputerNameDialog.h"

#include "MessageBoxes.h"
#include "aero/palette.h"
#include "aero/text.h"
#include "model/control/ComputerName.h"
#include "ui/control/Win7Ui.h"

#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace ControlPanel {

namespace {

const int DialogWidth = 400;

} // namespace

ComputerNameDialog::ComputerNameDialog(QWidget *parent)
    : Aero::TaskDialog(parent, "Computer Name")
    , m_oldName(ComputerName::name())
    , m_oldDescription(ComputerName::description())
{
    setModal(true);
    contentLayout()->setSpacing(14);
    contentLayout()->addWidget(Win7::wrappedLabel(
        "You can change the name and the description of this computer. The name is "
        "how other computers on the network see it."));

    auto *fields = new QGridLayout;
    fields->setHorizontalSpacing(12);
    fields->setVerticalSpacing(8);
    m_description = new QLineEdit(m_oldDescription);
    m_name = new QLineEdit(m_oldName);
    // As much as Linux allows
    m_name->setMaxLength(64);
    fields->addWidget(Aero::label("Computer description:"), 0, 0);
    fields->addWidget(m_description, 0, 1);
    fields->addWidget(Aero::label("Computer name:"), 1, 0);
    fields->addWidget(m_name, 1, 1);
    contentLayout()->addLayout(fields);

    contentLayout()->addWidget(Aero::label("For example: \"Living-Room-PC\"", 9,
                                           Aero::Palette::MutedText));

    m_ok = addButton("OK");
    m_ok->setDefault(true);
    m_cancel = addButton("Cancel");
    connect(m_ok, &QPushButton::clicked, this, &ComputerNameDialog::apply);
    connect(m_cancel, &QPushButton::clicked, this, &ComputerNameDialog::reject);
    connect(m_name, &QLineEdit::textChanged, this, &ComputerNameDialog::updateOk);
    connect(m_description, &QLineEdit::textChanged, this, &ComputerNameDialog::updateOk);
    updateOk();

    lockSize(DialogWidth);
    m_name->setFocus();
    m_name->selectAll();
}

void ComputerNameDialog::reject()
{
    if (!m_waiting)
        TaskDialog::reject();
}

void ComputerNameDialog::updateOk()
{
    const bool changed = m_name->text().trimmed() != m_oldName
        || m_description->text().trimmed() != m_oldDescription;
    m_ok->setEnabled(changed && !m_waiting);
}

void ComputerNameDialog::apply()
{
    const QString name = m_name->text().trimmed();
    if (name != m_oldName && !ComputerName::isValid(name)) {
        MessageBoxes::showError(this, "Computer Name",
                                "This computer name can't be used.",
                                "A name can have letters, digits and hyphens (-), but no "
                                "spaces, and can't start or end with a hyphen.");
        m_name->setFocus();
        return;
    }

    setWaiting(true);
    ComputerName::change(name, m_description->text().trimmed(), this,
                         [this, name](const QString &error, bool refused) {
        setWaiting(false);
        if (error.isEmpty()) {
            if (name != m_oldName) {
                MessageBoxes::showInformation(
                    this, "Computer Name", "The computer's name was changed.",
                    "Programs that are already open may show the old name until you "
                    "restart the computer.");
            }
            accept();
            return;
        }
        if (!refused) {
            MessageBoxes::showError(this, "Computer Name",
                                    "The computer's name could not be changed.", error);
        }
        // The name can have gone through before the description didn't
        m_oldName = ComputerName::name();
        updateOk();
    });
}

void ComputerNameDialog::setWaiting(bool waiting)
{
    m_waiting = waiting;
    m_name->setEnabled(!waiting);
    m_description->setEnabled(!waiting);
    m_cancel->setEnabled(!waiting);
    updateOk();
}

} // namespace ControlPanel
