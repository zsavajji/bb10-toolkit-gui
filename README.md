# BB10MT GUI

A desktop hub for BlackBerry 10 phones: a Qt 6 GUI for the [bb10mt](https://github.com/bb10root/bb10mt)
CLI with [bbinstaller](https://github.com/zsavajji/bbinstaller) built in. Edit a `patch.txt`, build
patched autoloaders from it, flash them, install `.bar` apps, or run any other `bb10mt` command.
For Windows, macOS (Apple silicon and Intel) and Linux.

## Tabs

- **Patches**: open, edit and save `patch.txt`, with validation.
- **Build**: `bb10mt batch` turns an autoloader and a `patch.txt` into `<name>_os.exe` and `<name>_radio.exe`.
- **Flash**: Windows runs the patched autoloaders; macOS and Linux use `bb10mt flash`. **Device info** runs `bb10mt info`.
- **Install apps**: bbinstaller, `.bar` sideloading over the USB network link.
- **Console**: `bb10mt` with any arguments; **Help** shows every command.

All tabs share one log pane with **Cancel** and **Save log**. One process runs at a time.

## patch.txt

One command per line (`mkdir`, `push`, `touch`, `chmod`, `chown`, `replace`, `removeapp`, `rm`,
`addstring`). The full syntax is in [PLAN.md](PLAN.md#patchtxt-rules-as-bb10mt-parses-it). Two traps:

- Everything after the first `#` is dropped, **even inside quotes**. An argument can never contain `#` or `"`.
- Never `removeapp` anything that matches `sys.appworld`: it breaks autoroot v4.

## Downloads

Every push builds these with GitHub Actions (see the run's *Artifacts*). A push to `master`
publishes them as release `v<version>` the first time that version appears: bump `VERSION` in
`CMakeLists.txt` to release again. Pushing a `v*` tag also publishes a release.

| Platform | Package |
| --- | --- |
| Windows x64 | `.zip` (VC++ runtime and OpenSSL included) |
| macOS arm64 (Apple silicon) | `.dmg` |
| macOS x64 (Intel) | `.dmg` |
| Linux x86_64 | AppImage, plus `99-blackberry.rules` (udev rule) |

Each package carries `bb10mt` next to the GUI, if CI had a `bb10mt` binary for that platform (see Building).

## Requirements

**Windows**: the BlackBerry USB driver, needed by the autoloaders and by app installs
(**TODO: add the driver's download link**). To flash, run the patched `<name>_os.exe` first, then
`<name>_radio.exe`. The error the OS autoloader shows at the end is expected. Each autoloader opens
its own console window and may ask for the device password.

**macOS**: 13 or later. The app is ad-hoc signed, so the first launch needs right-click → **Open**.

**Linux**: give your user access to the phone over USB with the udev rule, once:

```sh
sudo cp 99-blackberry.rules /etc/udev/rules.d/ && sudo udevadm control --reload-rules && sudo udevadm trigger
```

App installs also need the `rndis_host` and `cdc_ncm` kernel modules (most distros ship them).

## Building

Needs CMake 3.21+, a C++17 compiler and Qt 6.2+ (Widgets, Network; Test for the tests).

```sh
git submodule update --init
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBB10MT_BINARY=/path/to/bb10mt
cmake --build build
QT_QPA_PLATFORM=offscreen ctest --test-dir build
```

`-DBB10MT_BINARY=` copies a `bb10mt` build next to the GUI executable (the app looks there, then on
`PATH`; Settings can override it). CI picks it up from `third_party/bb10mt-bin/<platform>/bb10mt`
(`bb10mt.exe` on Windows), where `<platform>` is `linux-x86_64`, `mac-arm64`, `mac-x64` or `win-x64`;
without it the package ships without `bb10mt` and the run shows a warning.
`-DBB10MTGUI_FUSION=ON` forces Qt's Fusion style (used for the AppImage).

## License and credits

GPL-3.0 (see [LICENSE](LICENSE)): the hub links bbinstaller (GPL-3.0-only), and bb10mt is GPLv3.

- [bb10mt](https://github.com/bb10root/bb10mt) by bb10root: the CLI that does the patching and flashing.
- [bbinstaller](https://github.com/zsavajji/bbinstaller): the app installer.
- [Sachesi](https://github.com/xsacha/Sachesi): the install protocol bbinstaller is ported from.
