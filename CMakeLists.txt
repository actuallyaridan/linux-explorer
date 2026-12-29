cmake_minimum_required(VERSION 3.16)
project(Explorer LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Without this a plain "cmake -B build" produces an unoptimised binary
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

# DBus tells KDED to load or unload its automounter module, and OpenGL is the
# Control Panel's graphics benchmark
find_package(Qt6 REQUIRED COMPONENTS Widgets Concurrent Multimedia DBus OpenGL)
# For a window's Wayland restore id, which keeps it in place when it moves
# between Explorer's and the Control Panel's taskbar button. MainWindow only
# uses it on the Qt version it was built with, so the warning is handled
set(QT_NO_PRIVATE_MODULE_WARNING ON)
find_package(Qt6 REQUIRED COMPONENTS GuiPrivate)
# Every file operation goes through KIO, nothing is reimplemented here
find_package(KF6KIO REQUIRED)
find_package(KF6CoreAddons REQUIRED)
# KConfig reads and writes the desktop's own config files in their format
find_package(KF6Config REQUIRED)
find_package(KF6WidgetsAddons REQUIRED)
find_package(KF6WindowSystem REQUIRED)
# The desktop's notification events, like the sound for an emptied trash
find_package(KF6Notifications REQUIRED)
find_package(KF6StatusNotifierItem REQUIRED)
# Solid knows a places entry's block device, which stands in for a drive letter
find_package(KF6Solid REQUIRED)
find_package(AeroQt REQUIRED)
# The Control Panel's: zlib and OpenSSL time the benchmark's compression and
# encryption, and CUPS lists the printers in Devices and Printers
find_package(ZLIB REQUIRED)
find_package(OpenSSL REQUIRED)
find_package(Cups REQUIRED)
# Lists the installed fonts
find_package(Fontconfig REQUIRED)

add_executable(explorer
    src/main.cpp
    src/ui/win7ui.qrc
    src/aero/artwork.cpp
    src/aero/arrows.cpp
    src/aero/capacitybar.cpp
    src/aero/icons.cpp
    src/aero/crumbbutton.cpp
    src/aero/glass.cpp
    src/aero/listview.cpp
    src/aero/sounds.cpp
    src/aero/buttons.cpp
    src/aero/strips.cpp
    src/aero/taskdialog.cpp
    src/aero/text.cpp
    src/ui/AboutDialog.cpp
    src/ui/AccessDialogs.cpp
    src/data/AutoMount.cpp
    src/data/Branding.cpp
    src/data/FileManagerService.cpp
    src/data/MenuEntries.cpp
    src/data/Settings.cpp
    src/model/Archives.cpp
    src/model/ComputerModel.cpp
    src/model/DirectoryModel.cpp
    src/model/DriveLabel.cpp
    src/model/ComputerInfo.cpp
    src/model/FileNames.cpp
    src/model/FileOps.cpp
    src/model/GroupingProxy.cpp
    src/model/SearchQuery.cpp
    src/model/TypedAddress.cpp
    src/ui/ComputerView.cpp
    src/ui/FileProgressDialog.cpp
    src/ui/FileView.cpp
    src/ui/MapDriveDialog.cpp
    src/ui/MessageBoxes.cpp
    src/ui/MountDialog.cpp
    src/ui/OptionsDialog.cpp
    src/ui/PropertiesDialog.cpp
    src/ui/MainWindow.cpp
    src/ui/NavigationPane.cpp
    src/ui/PreviewPane.cpp
    src/ui/SummaryPane.cpp
    src/ui/DetailsPane.cpp

    # The Control Panel, shown inside Explorer's windows as Win7's is, with
    # each of its folders in a control folder beside Explorer's own
    src/data/control/AppearanceAndPersonalization.cpp
    src/data/control/Branding.cpp
    src/data/control/Categories.cpp
    src/data/control/ClockLanguageRegion.cpp
    src/data/control/EaseOfAccess.cpp
    src/data/control/HardwareAndSound.cpp
    src/data/control/NetworkAndInternet.cpp
    src/data/control/OldSettings.cpp
    src/data/control/Programs.cpp
    src/data/control/SystemAndSecurity.cpp
    src/data/control/UserAccounts.cpp
    src/data/control/WindowsTimeZones.cpp
    src/model/control/DesktopTheme.cpp
    src/model/control/ThemePictures.cpp
    src/model/control/PacmanBackend.cpp
    src/model/control/PrinterScanner.cpp
    src/model/control/SoundScheme.cpp
    src/model/control/SysfsScanner.cpp
    src/model/control/UpdateBackend.cpp
    src/model/control/UpdateNotification.cpp
    src/model/control/UpdateNotifier.cpp
    src/model/control/UpdateSettings.cpp
    src/model/control/WeiBenchmark.cpp
    src/model/control/ComputerName.cpp
    src/ui/control/CategoryWidget.cpp
    src/ui/control/ControlPanelView.cpp
    src/ui/control/PageRegistry.cpp
    src/ui/control/ScoreBadge.cpp
    src/ui/control/SidebarPane.cpp
    src/ui/control/dialogs/AssessmentDialog.cpp
    src/ui/control/dialogs/DateTimeDialog.cpp
    src/ui/control/dialogs/DevicePropertiesDialog.cpp
    src/ui/control/dialogs/LinverConfigDialog.cpp
    src/ui/control/dialogs/ComputerNameDialog.cpp
    src/ui/control/dialogs/RestartReminder.cpp
    src/ui/control/UpdateTray.cpp
    src/ui/control/dialogs/SoundDialog.cpp
    src/ui/control/dialogs/SoundsTab.cpp
    src/ui/control/pages/ActionCenterPage.cpp
    src/ui/control/pages/DevicesAndPrintersPage.cpp
    src/ui/control/pages/EaseOfAccessPage.cpp
    src/ui/control/pages/FirewallPage.cpp
    src/ui/control/pages/FontsPage.cpp
    src/ui/control/EaseIcons.cpp
    src/ui/control/FontIcon.cpp
    src/ui/control/ListTable.cpp
    src/model/control/FontList.cpp
    src/ui/control/pages/InstalledUpdatesPage.cpp
    src/ui/control/pages/LinuxUpdatePage.cpp
    src/ui/control/pages/NetworkSharingPage.cpp
    src/ui/control/pages/PerformancePage.cpp
    src/ui/control/pages/PersonalizationPage.cpp
    src/ui/control/ThemeList.cpp
    src/ui/control/TaskLinks.cpp
    src/ui/control/dialogs/ThemePicturesDialog.cpp
    src/ui/control/pages/PowerOptionsPage.cpp
    src/ui/control/pages/ProgramsFeaturesPage.cpp
    src/ui/control/pages/SystemPage.cpp
    src/ui/control/pages/UpdateSettingsView.cpp
    src/ui/control/pages/UserAccountsPage.cpp
)

target_include_directories(explorer PRIVATE
    src/data
    src/model
    src/ui
    src
)

target_link_libraries(explorer PRIVATE
    Qt6::Widgets
    Qt6::Concurrent
    Qt6::Multimedia
    Qt6::DBus
    KF6::KIOCore
    KF6::KIOGui
    KF6::KIOWidgets
    KF6::KIOFileWidgets
    KF6::ConfigCore
    KF6::CoreAddons
    KF6::WidgetsAddons
    KF6::WindowSystem
    KF6::Notifications
    KF6::StatusNotifierItem
    KF6::Solid
    AeroQt
    Qt6::OpenGL
    Qt6::GuiPrivate
    ZLIB::ZLIB
    OpenSSL::Crypto
    Cups::Cups
    Fontconfig::Fontconfig
)

set_target_properties(explorer PROPERTIES
    OUTPUT_NAME explorer
    BUILD_RPATH "$ORIGIN"
    INSTALL_RPATH "$ORIGIN"
)

install(TARGETS explorer RUNTIME DESTINATION bin)
install(FILES linux-explorer.desktop DESTINATION share/applications)
install(FILES linux-controlpanel.desktop DESTINATION share/applications)
install(FILES data/update/linux-explorer-update.desktop DESTINATION share/applications)

# Linux Update's restart reminder: a pacman hook notes when an update needs a
# restart, and a user unit opens the popup when that note appears
install(FILES data/update/linux-explorer-restart.hook DESTINATION share/libalpm/hooks)
install(PROGRAMS
    data/update/restart-required
    data/update/update-install
    data/update/update-settings
    data/update/auto-update
    data/update/aur-sudo
    data/update/aur-pacman
    DESTINATION lib/linux-explorer)
# The helpers pkexec runs for Linux Update, each allowed to do one thing
install(FILES data/update/org.linuxexplorer.update.policy
    DESTINATION share/polkit-1/actions)
# Each user's daily check, which also decides whether to notify
install(FILES
    data/update/linux-explorer-update-check.timer
    data/update/linux-explorer-update-check.service
    DESTINATION lib/systemd/user)
install(CODE [[
    set(wants "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/systemd/user/timers.target.wants")
    file(MAKE_DIRECTORY "${wants}")
    file(CREATE_LINK ../linux-explorer-update-check.timer
         "${wants}/linux-explorer-update-check.timer" SYMBOLIC)
]])
# Automatic updates. Not enabled here: "Change settings" turns it on
install(FILES
    data/update/linux-explorer-auto-update.timer
    data/update/linux-explorer-auto-update.service
    DESTINATION lib/systemd/system)
install(FILES
    data/update/linux-explorer-update-tray.path
    data/update/linux-explorer-update-tray.service
    DESTINATION lib/systemd/user)
# Enabled for every user, as the package ships the link instead of running
# systemctl --global enable
install(CODE [[
    set(wants "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/systemd/user/graphical-session.target.wants")
    file(MAKE_DIRECTORY "${wants}")
    file(CREATE_LINK ../linux-explorer-update-tray.path
         "${wants}/linux-explorer-update-tray.path" SYMBOLIC)
    # Also started at login, as updates found yesterday may still be waiting.
    # It ends straight away when there is nothing to show
    file(CREATE_LINK ../linux-explorer-update-tray.service
         "${wants}/linux-explorer-update-tray.service" SYMBOLIC)
]])

# Off unless asked for, so that installing never needs them
option(EXPLORER_TESTS "Build the automated tests" OFF)
if(EXPLORER_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
