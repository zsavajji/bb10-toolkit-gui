# BB10MT GUI

A desktop hub for BlackBerry 10 phones: a Qt 6 GUI for the [bb10mt](https://github.com/bb10root/bb10mt)
CLI with [bbinstaller](https://github.com/zsavajji/bbinstaller) built in. Edit a `patch.txt`, build
patched autoloaders from it, flash them, install `.bar` apps, or run any other `bb10mt` command.
For Windows, macOS (Apple silicon and Intel) and Linux.

## Pages

The sidebar switches between:

- **Patches**: open, edit and save `patch.txt`, with validation. The ready-made patches (root helpers, SSH
  daemon at boot, BerryCore apps as root, SSH authorized key, persistent SSH host keys) are switches above
  the list. Select several lines to switch them (their checkbox, or Space), move, remove or drag them.
- **Build**: `bb10mt batch` turns an autoloader and a `patch.txt` into `<name>_os.exe` and `<name>_radio.exe`.
- **Flash**: Windows runs the patched autoloaders; macOS and Linux use `bb10mt flash`. **Device info** runs `bb10mt info`.
- **Install apps**: bbinstaller, `.bar` sideloading over the USB network link.
- **Blend**: sets a phone up for BlackBerry Blend with [bb-fuse](https://github.com/JBraddockm/bb-fuse)'s
  tools: find, pair and inspect phones, and on macOS install the tunnel service. See [Blend](#blend).
- **Console**: `bb10mt` with any arguments; **Help** shows every command.

All pages share one log pane, with **Cancel** while a process runs and **Save log**. It opens by itself when something runs; View → Show Log and the button at the bottom right toggle it. One bb10mt, autoloader or tunnel-service process runs at a time; the Blend page's bb-link daemon runs alongside.

## Blend

The Blend tab drives bb-fuse's `bb-link` and, on macOS, `bb-tunnel`. What works today:

- **Scan** lists the phones `bb-link` finds.
- **Pair** (phone on USB), **Renew** and **Forget** the pairing. Pairing creates the identity the
  tunnel and Blend use; it stays in the app's data folder.
- **Device info** for the selected phone.
- **Tunnel service** (macOS only): shows whether bb-fuse's tunnel service is installed, and installs
  or removes it. macOS asks for an administrator password. There is no tunnel on Linux or Windows.

Blend itself waits for bb-fuse's `bb-blend` client, which isn't released yet; until then the tab
shows that `bb-blend` is missing. The Windows package doesn't include the bb-fuse tools yet.

**Mind the device password**: too many wrong passwords wipe the phone. The app never retries a
failed login, so check the password before you try again.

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

Each package carries `bb10mt` next to the GUI, if CI had a `bb10mt` binary for that platform (see
Building). The macOS packages also carry `bb-link` and `bb-tunnel`, the Linux one `bb-link`.

## Requirements

**Windows**: the BlackBerry USB driver, needed by the autoloaders and by app installs
(**TODO: add the driver's download link**). To flash, run the patched `<name>_os.exe` first, then
`<name>_radio.exe`. The error the OS autoloader shows at the end is expected. Each autoloader opens
its own console window and may ask for the device password.

**macOS**: 13 or later. The app is ad-hoc signed, so macOS blocks the first launch: on macOS 15 and later
allow it in System Settings → Privacy & Security → **Open Anyway**; on 13 and 14 right-click → **Open**.

**Linux**: give your user access to the phone over USB with the udev rule, once:

```sh
sudo cp 99-blackberry.rules /etc/udev/rules.d/ && sudo udevadm control --reload-rules && sudo udevadm trigger
```

App installs also need the `rndis_host` and `cdc_ncm` kernel modules (most distros ship them).

## Building

Needs CMake 3.21+, a C++17 compiler and Qt 6.10+ (Widgets, Network; Test for the tests).

```sh
git submodule update --init --recursive
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUNDLE_TOOLS="/path/to/bb10mt;/path/to/bb-link"
cmake --build build
QT_QPA_PLATFORM=offscreen ctest --test-dir build
```

`-DBUNDLE_TOOLS=` takes a `;`-separated list of executables and copies each next to the GUI
executable under its own name (into `bb10mt-gui.app/Contents/MacOS` on macOS; `cmake --install` puts
them in `bin/` on Linux). The app looks for `bb10mt`, `bb-link`, `bb-tunnel` and `bb-blend` there,
then on `PATH`; **File → Settings** can override each. CI takes `bb10mt` from
`third_party/bb10mt-bin/<platform>/bb10mt` (`bb10mt.exe` on Windows), where `<platform>` is
`linux-x86_64`, `mac-arm64`, `mac-x64` or `win-x64`; without it the package ships without `bb10mt`
and the run shows a warning.
`-DBB10MTGUI_FUSION=ON` forces Qt's Fusion style (used for the AppImage).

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

## License and credits

GPL-3.0 (see [LICENSE](LICENSE)): the hub links bbinstaller (GPL-3.0-only), and bb10mt is GPLv3.

The macOS and Linux packages also ship `bb-link` (and on macOS `bb-tunnel`), built from the
`third_party/bb-fuse` submodule. They are separate programs under the AGPL-3.0
([github.com/JBraddockm/bb-fuse](https://github.com/JBraddockm/bb-fuse)); their source is the
submodule commit in the same tagged tree as the release.

- [bb10mt](https://github.com/bb10root/bb10mt) by bb10root: the CLI that does the patching and flashing.
- [bbinstaller](https://github.com/zsavajji/bbinstaller): the app installer.
- [bb-fuse](https://github.com/JBraddockm/bb-fuse) by JBraddockm: `bb-link` and `bb-tunnel`, behind the Blend tab.
- [Sachesi](https://github.com/xsacha/Sachesi): the install protocol bbinstaller is ported from.
