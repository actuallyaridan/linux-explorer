<div align="center">

  # linux-explorer
  <i>Windows 7's Explorer and Control Panel, on Linux</i>

  <p>
    This is Windows 7's Explorer rebuilt for Linux with Qt6 and KDE Frameworks. The Aero look comes from <a href="https://gitgud.io/atmk/libaero-qt">libAeroQt</a>, and all the actual file work (copying, moving, the trash and so on) is done by KDE's <a href="https://invent.kde.org/frameworks/kio">KIO</a>, the same thing Dolphin uses. The Control Panel is in here too, and just like on Windows 7 it opens inside an Explorer window. It looks best with <a href="https://github.com/aeroshell-desktop/aerothemeplasma">AeroThemePlasma</a>.
  </p>

</div>
<br>

| | | |
|:-------------------------:|:-------------------------:|:-------------------------:|
| <img src="./screenshots/computer.png" alt="The Computer folder, showing three hard disk drives with bars for how full they are."> | <img src="./screenshots/controlpanel.png" alt="The Control Panel's home page, showing its eight categories."> | <img src="./screenshots/system.png" alt="The Control Panel's System page, showing Windows 7 Ultimate, the Windows Experience Index and information about the computer."> |
| <img src="./screenshots/personalization.png" alt="The Control Panel's Personalization page, showing the Windows 7 themes."> | <img src="./screenshots/update.png" alt="The Control Panel's Windows Update page, showing nine important updates ready to install."> | <img src="./screenshots/updating.png" alt="The same Windows Update page while it installs updates, with a progress bar."> |

## Installing

On Arch or CachyOS it's on the AUR:

```bash
yay -S linux-explorer
```

If you'd rather not compile anything, grab the binary from the [Releases](https://github.com/actuallyaridan/linux-explorer/releases/latest) page. You still need Qt6, KF6 and libAeroQt installed for it to run.

```bash
chmod +x explorer-x86_64
sudo mv explorer-x86_64 /usr/local/bin/explorer
```

## Building it yourself

It's made on CachyOS, but any distro with Qt6, KF6 and libAeroQt should work.

```bash
sudo pacman -S qt6-base qt6-multimedia cmake kio kcoreaddons kwidgetsaddons kwindowsystem knotifications kstatusnotifieritem kio-extras libcups fontconfig openssl zlib
cmake -B build
cmake --build build -j
./build/explorer
```

You'll also need libAeroQt. Build and install it from [libaero-qt](https://gitgud.io/atmk/libaero-qt) first.

To run the automated tests:

```bash
cmake -B build -DEXPLORER_TESTS=ON
cmake --build build -j
ctest --test-dir build --output-on-failure
```

### Optional dependencies

You don't need these, but some features won't work without them:

`kio-extras` for searching subfolders and opening zip files like folders\
`kio-admin` for Open as Administrator\
`ark` for Send to > Compressed (zipped) folder\
`ffmpegthumbs` and `kdegraphics-thumbnailers` for video, PDF and RAW thumbnails\
`kdenetwork-filesharing` for browsing Samba shares\
`polkit` for uninstalling programs from the Control Panel\
`yay` for reinstalling AUR programs from the Control Panel\
`ufw` for the Control Panel's Firewall page\
`7zip` for getting the Windows 7 theme pictures from your own Windows 7 disc\
`krdp` for Remote settings on the Control Panel's System page\
`btrfs-assistant` or `timeshift` for System protection on the same page\
`orca` for Start Narrator in the Ease of Access Center\
`plasma-keyboard` for Start On-Screen Keyboard on the same page\
`speech-dispatcher` and `espeak-ng` for reading that page aloud\
[`linux-devmgmt`](https://github.com/actuallyaridan/linux-devmgmt) for the Control Panel's Devices and Printers page

Everything except yay and linux-devmgmt is in the official repos:

```bash
sudo pacman -S --needed kio-extras kio-admin ark ffmpegthumbs kdegraphics-thumbnailers kdenetwork-filesharing polkit ufw 7zip
```

## The Control Panel

Click **Open Control Panel** in Computer, type `Control Panel` into the address bar, or use the Control Panel entry in your Start menu.

Most pages show real info from your system. Linux Update checks for and installs updates with pacman, Programs and Features lists your programs and can uninstall them, and the Performance page has its own version of the Windows Experience Index. A few pages are still placeholders.

> [!NOTE]
> Linux Update and Programs and Features use pacman, so they only work on Arch-based distros for now.

If you don't want the Control Panel, go to **Organize > Folder and search options** and pick **Explorer only** under **Programs**. That turns it off and takes it out of the Start menu. You can also go the other way with **Control Panel only**.

To make the System page show Windows 7 instead of your distro, tick **Show Windows 7 as the edition in System** on the **View** tab of the same window. In Control Panel only mode, you can also click the logo on the System page.

## Making it your default file manager

When another app wants to show a file in its folder, it asks whichever file manager owns `org.freedesktop.FileManager1`. That's usually Dolphin. To give it to Explorer instead:

```bash
mkdir -p ~/.local/share/dbus-1/services && cp dbus/org.freedesktop.FileManager1.service ~/.local/share/dbus-1/services/
xdg-mime default linux-explorer.desktop inode/directory
```

## Keyboard shortcuts

| Key | What it does |
|-----|--------------|
| <kbd>Ctrl</kbd>+<kbd>L</kbd>, <kbd>Alt</kbd>+<kbd>D</kbd>, <kbd>F4</kbd> | Edit the address bar |
| <kbd>Ctrl</kbd>+<kbd>E</kbd>, <kbd>Ctrl</kbd>+<kbd>F</kbd>, <kbd>F3</kbd> | Jump to the search box |
| <kbd>Backspace</kbd>, <kbd>Alt</kbd>+<kbd>Left</kbd> / <kbd>Alt</kbd>+<kbd>Up</kbd> | Back / up one folder |
| <kbd>F2</kbd> / <kbd>F5</kbd> / <kbd>F11</kbd> | Rename / refresh / full screen |
| <kbd>Esc</kbd> | Stop loading a slow folder |
| <kbd>Ctrl</kbd>+<kbd>Z</kbd> / <kbd>Ctrl</kbd>+<kbd>Y</kbd> | Undo / redo |
| <kbd>F6</kbd> / <kbd>Shift</kbd>+<kbd>F6</kbd> | Move between panes |
| <kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>1</kbd>..<kbd>8</kbd> | Change the view, or <kbd>Ctrl</kbd>+scroll |
| <kbd>Alt</kbd>+<kbd>P</kbd> / <kbd>Alt</kbd>+<kbd>Enter</kbd> | Preview pane / properties |

## Searching

Besides words and wildcards like `*.txt`, the search box takes Windows 7's filters, and you can combine them:

| Filter | Examples |
|--------|----------|
| `kind:` | `kind:picture`, `kind:music`, `kind:video`, `kind:document`, `kind:folder` |
| `size:` | `size:>10MB`, `size:1MB..5MB`, `size:large` |
| `datemodified:` | `datemodified:today`, `datemodified:last week`, `datemodified:>2026-01-31` |
| `ext:` | `ext:pdf` |

The address bar also takes `%userprofile%`, `shell:downloads` and the name of a program to run.

## Command line

```bash
explorer ~/Documents          # open a folder
explorer --select ~/a.txt     # open the folder with a.txt selected
explorer --control-panel      # open the Control Panel
```

## Why not just fork Dolphin?

The hard part of a file manager is everything under the hood: copying between drives, handling conflicts and permissions, the trash, undo. KDE's KIO already does all of that well, and it's what Dolphin uses too. So this project uses KIO directly and puts its effort into the Windows 7 look and feel instead. `src/model/FileOps.cpp` is basically a thin wrapper around KIO, and nothing in here reads or writes your files by itself.

## The rest of the WSL series

WSL here stands for Windows-alike Software for Linux. Check out the others too:

- [Linux Device Manager](https://github.com/actuallyaridan/linux-devmgmt)
- [Linux Minesweeper](https://github.com/actuallyaridan/linux-minesweeper)
