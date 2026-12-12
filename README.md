# BB10 Toolkit

A desktop app for BlackBerry 10 phones. In one window you can edit a `patch.txt`, build patched
autoloaders, flash them, sideload `.bar` apps and run any `bb10mt` command, without a terminal.
For Windows, macOS (Apple silicon and Intel) and Linux.

Under the hood it is a Qt 6 front end for [bb10mt](https://github.com/bb10root/bb10mt), and it takes
over app installs from [bbinstaller](https://github.com/zsavajji/bbinstaller), which it replaces.

## Features

- **Patches**: open, edit and save `patch.txt` line by line. Each line is checked the way bb10mt
  reads it, so mistakes show up before you build.
  - The ready-made autoroot v4 patches are switches: root helpers, SSH daemon at boot, BerryCore
    apps as root, SSH authorized key, persistent SSH host keys.
  - **Add key…** puts your public RSA key (`~/.ssh/*.pub`) in the file the SSH key patch pushes.
    BB10's sshd doesn't accept ed25519 keys. **Create keys** makes the phone's host key pair with
    `ssh-keygen`.
  - Select several lines to switch them on or off, move them, remove them or drag them.
- **Build**: turns an autoloader and a `patch.txt` into patched `<name>_os.exe` and
  `<name>_radio.exe` (`bb10mt batch`), with an option to compact the image.
- **Flash**: on Windows it runs the patched autoloaders. On macOS and Linux it uses `bb10mt flash`.
  **Device info** reads the phone's details.
- **Install apps**: drop `.bar` files to sideload them over the USB network link, with progress for
  each app. Enter the device password if the phone has one.
- **Console**: run `bb10mt` with any arguments. **Help** lists every command.
- **Connected phone**: the sidebar shows which phone is plugged in, on every page: a picture of the
  model, its name, model number, OS version and address.
- **One log for everything**: it opens by itself when something runs, and has **Cancel** and
  **Save log**.
- **Ready to run**: each package carries `bb10mt` and libusb for its platform, so there is nothing
  else to install. **File → Settings** lets you point to another `bb10mt`.
- **Native look**: a System Settings-style sidebar, with the translucent sidebar on macOS.
- **Blend** (coming, hidden in this release): set a phone up for BlackBerry Blend with bb-fuse's
  tools. Find, pair and inspect phones, and on macOS install the tunnel service. See [Blend](#blend).

> **Mind the device password**: too many wrong passwords wipe the phone. The app never retries a
> failed login, so check the password before you try again.

## Thanks

BB10 Toolkit stands on the work of two projects. Thank you to both.

- **[bb10mt](https://github.com/bb10root/bb10mt)** by **bb10root** is the command-line tool that does
  the real work: patching autoloaders, flashing, reading device info. Every Build, Flash, Device info
  and Console action runs it. This app is only a window around it. The bundled binaries are
  bb10root's own builds from the autoroot v4 package.
- **[bb-fuse](https://github.com/JBraddockm/bb-fuse)** by **JBraddockm** provides `bb-link` and
  `bb-tunnel`, which find, pair and talk to BB10 phones on modern systems and bring BlackBerry Blend
  back. The Blend page is built on them.

Also thanks to [Sachesi](https://github.com/xsacha/Sachesi), whose install protocol the app installer
is ported from, and to [libusb](https://libusb.info).

## Download

Get the latest package from [Releases](https://github.com/zsavajji/bb10-toolkit-gui/releases).

| Platform | Package |
| --- | --- |
| Windows x64 | `.zip` (VC++ runtime and OpenSSL included) |
| macOS arm64 (Apple silicon) | `.dmg` |
| macOS x64 (Intel) | `.dmg` |
| Linux x86_64 | AppImage, plus `99-blackberry.rules` (udev rule) |

Each package carries `bb10mt` 0.6.0.0 beta 4 for its platform, with the `bb10mt.ini`, `loaders.dat`
and `loaders.ini` it reads from its own folder, and libusb.

### First run

**Windows**: install BlackBerry's USB drivers, which the autoloaders and app installs need. They
come with BlackBerry's
[BlackBerry 10 Desktop Software](https://archive.lunar-project.org/BlackBerry%2010/Desktop%20Software/BlackBerry%20Desktop%20Software%20%5BBlend%20%26%20Link%5D/)
(`BlackBerryDesktopSoftware_1.2.0.52_B59.exe`, on archive.lunar-project.org). The drivers are
always installed; you can skip BlackBerry Link and Blend. Keep the DLLs that come in the zip next to
`bb10-toolkit.exe`. If they go missing, install the Microsoft Visual C++ 2015–2022 Redistributable
(x64). To flash, run the patched `<name>_os.exe` first, then `<name>_radio.exe`. The error the OS
autoloader shows at the end is expected. Each autoloader opens its own console window and may ask
for the device password.

**macOS**: 13 or later. The app is ad-hoc signed, so macOS blocks the first launch. On macOS 15 and
later, allow it in System Settings → Privacy & Security → **Open Anyway**. On 13 and 14, right-click
the app → **Open**.

**Linux**: give your user access to the phone over USB with the udev rule, once:

```sh
sudo cp 99-blackberry.rules /etc/udev/rules.d/ && sudo udevadm control --reload-rules && sudo udevadm trigger
```

App installs also need the `rndis_host` and `cdc_ncm` kernel modules (most distros ship them).

## patch.txt

One command per line (`mkdir`, `push`, `touch`, `chmod`, `chown`, `replace`, `removeapp`, `rm`,
`addstring`). The full syntax is in [PLAN.md](PLAN.md#patchtxt-rules-as-bb10mt-parses-it). Two traps:

- Everything after the first `#` is dropped, **even inside quotes**. An argument can never contain
  `#` or `"`.
- Never `removeapp` anything that matches `sys.appworld`: it breaks autoroot v4.

## Blend

The Blend page is hidden in this release, and the packages don't carry bb-fuse's tools.
`kShowBlend` in `src/hubwindow.cpp` and `BLEND` in the CI workflow bring both back. With it on:

- **Scan** lists the phones `bb-link` finds.
- **Pair** (phone on USB), **Renew** and **Forget** the pairing. Pairing creates the identity the
  tunnel and Blend use. It stays in the app's data folder.
- **Device info** for the selected phone.
- **Tunnel service** (macOS only): shows whether bb-fuse's tunnel service is installed, and installs
  or removes it. macOS asks for an administrator password. There is no tunnel on Linux or Windows.

Blend itself waits for bb-fuse's `bb-blend` client, which isn't released yet. Until then the page
shows that `bb-blend` is missing.

## Building

Needs CMake 3.21+, a C++17 compiler and Qt 6.10+ (Widgets, Network; Test for the tests).

```sh
git submodule update --init --recursive
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
QT_QPA_PLATFORM=offscreen ctest --test-dir build
```

The build copies the prebuilt `bb10mt` for its platform next to the GUI executable (into
`bb10-toolkit.app/Contents/MacOS` on macOS; `cmake --install` puts it in `bin/` on Linux), with its
data files. It comes from `third_party/bb10mt-bin/<platform>/`, where `<platform>` is
`linux-x86_64`, `mac-arm64`, `mac-x64` or `win-x64`. Any other platform builds without `bb10mt`, and
CMake warns.

libusb goes next to `bb10mt` under the name it loads (`libusb-1.0.dylib`, `libusb-1.0.so`,
`libusb-1.0.dll`): the one CMake finds (Homebrew's, the distro's `-dev` package), or
`-DLIBUSB=<file>`, which Windows needs. Other options:

- `-DBUNDLE_TOOLS=a;b` copies more executables there, such as `bb-link`, or another `bb10mt` to use
  instead. The app looks for its tools next to itself, then on `PATH`.
- `-DBB10TOOLKIT_FUSION=ON` forces Qt's Fusion style (used for the AppImage).

To build the bb-fuse tools for local runs you need GraalVM CE 25 (it brings `native-image`) and Maven:

```sh
cd third_party/bb-fuse
# The parent pom lists a module (bb-blend-spa) that isn't in the repo: leave it out while building
sed -i.orig '/<module>bb-blend-spa<\/module>/d' pom.xml
mvn -B -pl bb-link,bb-tunnel -am -DskipTests package   # Linux: -pl bb-link (bb-tunnel is macOS-only)
mv pom.xml.orig pom.xml
```

The executables land in `third_party/bb-fuse/build/`: pass them in `-DBUNDLE_TOOLS` or put them on
`PATH`. Don't put `.pem` files in `bb-tunnel/src/main/resources/certs/` for a build you share:
bb-tunnel can embed them, and they hold your pairing's private key.

### Releases

Every push builds all packages with GitHub Actions (see the run's *Artifacts*). A push to `master`
publishes them as release `v<version>` the first time that version appears: bump `VERSION` in
`CMakeLists.txt` to release again. Pushing a `v*` tag also publishes a release.

## License

GPL-3.0 (see [LICENSE](LICENSE)). The app installer is bbinstaller's code (GPL-3.0-only), and
bb10mt is GPLv3.

- The `bb10mt` binaries in `third_party/bb10mt-bin` are bb10root's builds from the autoroot v4
  package, unchanged, with that package's `bb10mt.ini`, `loaders.dat` and `loaders.ini`.
  `shasum -a 256 -c SHA256SUMS` in that folder checks them.
- With the Blend page on, the macOS and Linux packages also ship `bb-link` (and on macOS
  `bb-tunnel`), built from the `third_party/bb-fuse` submodule. They are separate programs under the
  AGPL-3.0; their source is the submodule commit in the same tagged tree as the release.
- libusb (LGPL-2.1) ships unchanged next to `bb10mt`, which loads it at run time.
