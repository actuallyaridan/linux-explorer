#include "MessageBoxes.h"

#include "aero/icons.h"
#include "aero/sounds.h"
#include "aero/taskdialog.h"
#include "aero/text.h"

#include <QCoreApplication>
#include <QLabel>
#include <QLayout>
#include <QPushButton>

namespace MessageBoxes {

namespace {

// The width Explorer's own error dialogs are locked to
constexpr int kWidth = 360;

void show(QWidget *parent, const QString &title, const QIcon &icon,
          const QString &sound, const QString &primary,
          const QString &secondary)
{
    Aero::TaskDialog dialog(parent, title, icon);

    QList<QLabel *> lines;
    QLabel *primaryLine = Aero::bodyLabel(primary);
    primaryLine->setTextFormat(Qt::PlainText);
    dialog.addLine(primaryLine);
    lines << primaryLine;

    if (!secondary.isEmpty()) {
        QLabel *secondaryLine = Aero::bodyLabel(secondary);
        secondaryLine->setTextFormat(Qt::PlainText);
        dialog.addLine(secondaryLine);
        lines << secondaryLine;
    }

    const QString ok = QCoreApplication::translate("MessageBoxes", "OK");
    QPushButton *okButton = dialog.addButton(ok);
    okButton->setDefault(true);
    QObject::connect(okButton, &QPushButton::clicked, &dialog, &QDialog::accept);

    dialog.lockSize(kWidth);
    // Qt sizes the dialog before it knows how many lines the wrapped text
    // takes at this width, so long text was cut off at the bottom. Each line
    // gets the height it needs now its width is known, and the dialog is
    // sized again around them. A hidden dialog doesn't place its children,
    // so it is laid out once without appearing, to learn their real width
    dialog.setAttribute(Qt::WA_DontShowOnScreen);
    dialog.show();
    for (QLabel *line : std::as_const(lines))
        line->setFixedHeight(line->heightForWidth(line->width()));
    dialog.hide();
    dialog.setAttribute(Qt::WA_DontShowOnScreen, false);
    dialog.lockSize(kWidth);
    Aero::playSound(sound);
    dialog.exec();
}

} // namespace

void showError(QWidget *parent, const QString &title, const QString &primary,
               const QString &secondary)
{
    const QIcon icon =
        Aero::themeIcon({"dialog-error", "messagebox_critical", "emblem-error"});
    show(parent, title, icon, QStringLiteral("Windows Critical Stop"), primary,
         secondary);
}

void showInformation(QWidget *parent, const QString &title,
                     const QString &primary, const QString &secondary)
{
    const QIcon icon =
        Aero::themeIcon({"dialog-information", "messagebox_info", "help-about"});
    // Win7's own is Windows Background, which the sound theme does not ship,
    // and its plain ding is the nearest it has
    show(parent, title, icon, QStringLiteral("Windows Ding"), primary, secondary);
}

} // namespace MessageBoxes
