# bb10-toolkit — plan

A Qt 6 Widgets (C++17, CMake) desktop hub for Windows, macOS and Linux that drives the
`bb10mt` CLI and installs apps with what was `bbinstaller`. The CLI is used as a black box: only its commands,
arguments and exit codes matter.

## Sources reused

| What | How |
| --- | --- |
| `bb10mt` (FPC CLI, GPLv3, github.com/bb10root/bb10mt) | Bundled binary next to the GUI executable, run with `QProcess`. |
| `bbinstaller` (Qt 6, GPL-3.0, github.com/zsavajji/bbinstaller) | Taken into this repo on 2026-12-12 from its commit `d3fd13e` (Release 0.2.0), since this app supersedes it: `src/bb.*` (protocol), `src/installtab.*` (its `MainWindow`, now `InstallTab`), `tests/tst_bb.cpp` with its `.bar` fixtures. No submodule any more. |
| `bb-fuse` (Java 25 + GraalVM, AGPL-3.0, github.com/JBraddockm/bb-fuse) | Git submodule `third_party/bb-fuse`; CI builds `bb-link` (and `bb-tunnel` on macOS) as native executables, bundled next to the GUI and driven as separate processes. See [Blend tab](#blend-tab-bb-fuse). |

License of the hub: GPL-3.0 (it contains bbinstaller's code). The bb-fuse tools stay separate AGPL-3.0
programs; their source is the submodule commit in the release's tagged tree.

## Pages

A sidebar switches between them (they were tabs at first; the code still says tab). The app opens on
**Start**, which offers two ways in: patch your own autoloader (→ Patches) or use prebuilt `_os.exe` and
`_radio.exe` files (→ Flash).

1. **Patches**: open/edit/save `patch.txt`: switches for the ready-made patches above the list of lines.
2. **Build**: `bb10mt batch -i <autoloader.exe> -s <patch.txt> -o <outdir> [-c]`, cwd = folder of patch.txt
   (so relative `push "patchdata/..."` sources resolve). Produces `<name>_os.exe`, `<name>_radio.exe`.
3. **Flash**
   - Windows: run `<name>_os.exe`, then `<name>_radio.exe` (autoroot v4 flow). The error the OS
     autoloader shows at the end is expected. Each autoloader gets its own console window
     (it may ask for the device password).
   - macOS/Linux: `bb10mt flash -i <name>_os.exe,<name>_radio.exe` (beta 8 takes the .exe files directly);
     either one alone works too.
   - bb10mt's `Enter password (n/m):` prompt opens a dialog. Its stdin is an open pipe, never the null
     device: at EOF it might send empty passwords, and too many wrong ones wipe the phone.
   - All: **Device info** = `bb10mt info`. Confirmation dialog before any flash.
4. **Install apps**: .bar sideload over the USB network link (`InstallTab`).
5. **Blend**: bb-fuse device setup, see [Blend tab](#blend-tab-bb-fuse).
6. **Console**: `bb10mt <any args>`; **Help** = `bb10mt --help-complete`. Covers every other command.

Shared bottom log pane (ANSI stripped, `\r` progress lines overwrite the last line), Cancel (with a
"killing a flash can brick the phone" confirmation), Save log. One bb10mt/autoloader/osascript process at a time; the Blend tab's bb-link daemon runs alongside.
Tool lookup (`bb10mt`, `bb-link`, `bb-tunnel`, `bb-blend`): File → Settings override → next to the GUI
executable → `PATH`.

## patch.txt rules (as bb10mt parses it)

- One command per line; command names case-insensitive.
- Everything after the first `#` is dropped, **even inside quotes**.
- Arguments split on spaces only (not tabs); `"` toggles quoting and is removed; no escapes.
  So an argument can never contain `"` or `#`.
- Unknown commands are reported and skipped; the run continues.
- Relative local paths (`push` source) resolve against the process cwd.

| Command | Usage |
| --- | --- |
| `mkdir` | `mkdir [-p] <path>` |
| `push` | `push <local_src> <qnx_dst>` (file or directory; dst ending in `/` keeps the name) |
| `touch` | `touch <file>` |
| `chmod` | `chmod [-R] <octal mode> <path>` |
| `chown` | `chown [-R] <uid>[:<gid>] <path>` (`.` also accepted as separator; either side may be empty) |
| `replace` | `replace <file> <old> <new>` |
| `removeapp` | `removeapp <appid> [<appid> ...]` (substring match on app names) |
| `rm` | `rm [-r\|-R\|-rf\|-fr] <path> [...]` |
| `addstring` | `addstring <file> <string>` (appends the line if not present) |

GUI model: each line is a row. `#cmd ...` with no space after `#` and a known command = a
**disabled** directive (that is how the autoroot v4 file ships `#touch /var/rootdata/use.berrycore`);
any other `#` line is a comment row. Unchanged rows are written back byte-for-byte; the original line
ending (LF/CRLF) is kept.

Validation: argument counts per the table, octal mode, numeric uid/gid, `push` source exists,
no `"`/`#` in arguments, and `removeapp` must not match `sys.appworld` (breaks autoroot v4).

Lines can be selected together (Shift/Cmd/Ctrl-click) to be switched (the checkbox of one of them, or
Space), moved, removed or dragged to a new place.

Ready-made patches (autoroot v4 blog), shown as switches. A patch is on when each of its commands has an
enabled line (same command and arguments), off when none has, partial otherwise. Switching it on enables
its lines and adds the missing ones (after its last line, or at the end under a `# name` comment);
switching it off disables them, never removes them. They are: root helpers `touch /var/rootdata/use.root`; sshd at boot
`touch /var/rootdata/use.sshd`; BerryCore as root `touch /var/rootdata/use.berrycore`; SSH authorized
key (push/chmod 644/chown 0:0 of `patchdata/var/etc/ssh/authorized_keys2`, which its **Add key…** button
writes: it appends a picked `.pub` file's keys, once each, and refuses anything that isn't a public key, and
ed25519 keys, which BB10's sshd predates); persistent SSH host keys (`ssh_host_rsa_key` chmod 600, `.pub` chmod 644,
chown 0:0), whose **Create keys** button runs `ssh-keygen -t rsa -m PEM` (old sshd reads only PEM) and never
replaces an existing pair, since that would change the phone's identity.

## bb10mt batch exit codes

0 ok · 1 input file missing · 2 OS bundle not found / compaction failed · 3 not enough disk space
(needs 4× the autoloader size) · 4 nothing to pack · 5 rebuilding an autoloader failed · 255 (-1)
UFS or LST file not found. An autoloader without a radio (an `_os.exe`) also gives 1, after leaving an
`_os.exe` and a radio-less `_radio.exe` in the output folder.

## Platform notes

- **Windows**: built with MSVC (Qt official `msvc2022_64`). Qt, the hub and Qt's OpenSSL DLLs need the
  VC++ 2015–2022 x64 runtime, so the portable zip carries it app-local
  (`%VCToolsRedistDir%\x64\Microsoft.VC14*.CRT\*.dll`, supported by Microsoft, no admin needed).
  `bb10mt.exe` is FPC-built and needs no VC runtime. OpenSSL 3 DLLs are shipped because the phone only
  speaks TLS 1.0, which Schannel refuses. The BlackBerry USB driver must be installed for the autoloaders
  and for bbinstaller's RNDIS link. No bb-fuse tools yet.
- **macOS**: universal is not needed; arm64 and x64 builds, each with the matching `bb10mt`, `bb-link`
  and `bb-tunnel` in `Contents/MacOS` and bb-fuse's `install-tunneld.sh` / `uninstall-tunneld.sh` in
  `Contents/Resources`, ad-hoc signed (`codesign --deep`) after `macdeployqt`. Min macOS 13.
- **Linux**: AppImage (Fusion style) with `bb-link` in `usr/bin` (linuxdeploy `-e` bundles its shared
  libraries). USB access for `bb10mt` needs `packaging/99-blackberry.rules`
  (vendor `0fca`) in `/etc/udev/rules.d/`; the AppImage can't install it, the README says how.

## Layout

```
CMakeLists.txt
src/main.cpp            app setup, OpenSSL backend, style
src/hubwindow.{h,cpp}   tabs, log pane, Build/Flash/Console tabs, settings
src/patchfile.{h,cpp}   patch.txt parse/format/validate (QtCore only)
src/patcheditor.{h,cpp} Patches page
src/card.h              painted rounded section
src/macwindow.{h,mm}    macOS sidebar material and title row
src/runner.{h,cpp}      QProcess wrapper for bb10mt and the autoloaders
src/fusedaemon.{h,cpp}  bb-fuse daemon protocol client
src/blendtab.{h,cpp}    Blend tab (hidden for now)
src/bb.{h,cpp}          the phone's install protocol (from bbinstaller)
src/installtab.{h,cpp}  Install apps page (from bbinstaller)
src/devicepanel.h       the connected phone under the page list
resources/devices/      phone pictures
tests/tst_patchfile.cpp, tst_fusedaemon.cpp, tst_patcheditor.cpp (drives the real widget, offscreen), tst_bb.cpp, tst_devicepanel.cpp, tst_runner.cpp (password prompt)
tests/data/bb-link-listdevices.jsonl   recorded bb-link daemon exchange (listDevices, no phone)
tests/data/*.bar        fixtures for tst_bb
third_party/bb-fuse     (submodule)
packaging/              icons, .desktop, .rc, udev rule
.github/workflows/build.yml
```

## Blend tab (bb-fuse)

Source: github.com/JBraddockm/bb-fuse (AGPL-3.0, Java 25, GraalVM native executables), submodule
`third_party/bb-fuse` at `918a992` (2026-11-13, still upstream HEAD on 2026-12-11). **The Blend client
itself (`bb-blend`) is not in the repo yet ("coming soon").** What exists is what Blend stands on:

| Tool | Role for Blend | Platforms |
| --- | --- | --- |
| `bb-link -daemon` | discovery (`listDevices`), `connect`, **pairing** (`pairDevice`, `renewPairing`, `removePairing`): pairing writes the one identity the tunnel and Blend both use to `<devicesDirectory>/<PIN>/`. The device summary carries `blendPolicy` (an integer; which values mean Blend is off isn't documented). | macOS, Linux (native USB discovery); Windows unclear |
| `bb-tunnel serve` | root broker daemon on `/tmp/bb-tunneld.sock` that brings up the bp2p Wi-Fi tunnel; Blend listens on `[device ULA]:2708` behind it. Installed once as a LaunchDaemon (`scripts/install-tunneld.sh`, removed with `uninstall-tunneld.sh`). | **macOS only** (utun) |
| `bb-blend` | the Blend client | not released |

Daemon protocol (bb-core, shared by every bb-fuse tool, so bb-blend will very likely speak it too):
line-delimited JSON on stdin/stdout. The tool first writes
`{"type":"hello","protocol":1,"tool":…,"version":…,"methods":[…]}`. A request is one line
`{"id":…,"method":…,"params":{…}}`. Answers carry the same id: `log` (`level`, `message`), `progress`,
custom events (unknown types are ignored), at most one `result` (`command`, `data`, `raw`), and exactly one
`done` (`ok`, plus `error` when false). `connect` returns `{"session":…}`; session-scoped requests pass
`params.session`; `disconnect` ends a session, `shutdown` the daemon. On end of input the daemon
finishes the requests it already accepted, then exits.
bb-link `connect` params: `host`, `pin`, `devicesDirectory` (required); `smbHost`, `tunnelCertificate`,
`tunnelKey`, `folder` (optional).
`tests/data/bb-link-listdevices.jsonl` is a real exchange (bb-link 0.1.0 from `918a992`, run from its
jar): the `hello` line with the full method list, then `listDevices` with no phone attached
(`result` `{"devices":[]}`, then `done`; the scan takes about 10 s).

State:
1. **Done**: tool lookup by name (Settings → next to the GUI → PATH) for `bb10mt`, `bb-link`,
   `bb-tunnel`, `bb-blend`. `FuseDaemon`: a long-lived QProcess speaking the protocol above
   (`call(method, params, done)`, `log`/`progress`/`event` signals per id), its line handling
   unit-tested without a process.
2. **Done: Blend tab, setup part (today's tools)**: device scan (`listDevices`), Pair (phone on USB) /
   Renew / Forget (bb-link), Device info, and on macOS the tunnel service status with Install / Remove
   (bb-fuse's LaunchDaemon scripts from `Contents/Resources`, run through the admin prompt
   `osascript … with administrator privileges`, only on click), plus a `bb-blend` status line.
   `devicesDirectory` = app data `devices/` with 0700 permissions; it holds keys, so its contents
   never reach the log. A failed login is never retried: too many wrong passwords wipe the phone.
   No `blendPolicy` warning yet (see Open items).
3. **Blend features: blocked on bb-blend.** Once it ships, read its `hello.methods` and design the UI
   from them; until then the status line says `bb-blend` is missing.

Packaging (CI, `.github/workflows/build.yml`): macOS and Linux only. `graalvm/setup-graalvm` (GraalVM
CE 25, Maven cache), then in `third_party/bb-fuse` `mvn -B -pl bb-link,bb-tunnel -am -DskipTests
package` on macOS, `-pl bb-link` on Linux. The executables land in `third_party/bb-fuse/build/`; the
step fails if one is missing, and Configure passes them with `bb10mt` in `-DBUNDLE_TOOLS`. The
AppImage gets `-e usr/bin/bb-link` so linuxdeploy bundles its libraries (native images link glibc and
zlib dynamically); on macOS `codesign --deep` re-signs them inside the app.
- The parent pom at `918a992` lists a `bb-blend-spa` module that isn't in the repo, and Maven refuses
  the whole project. While that folder is missing, CI deletes the `<module>` line for the build and
  then restores the pom; the README tells local builders the same.
- The build fails if any `.pem` is in `bb-tunnel/src/main/resources/certs/`, so no pairing identity
  can end up in a shipped bb-tunnel. (At `918a992` the pom no longer passes
  `-H:IncludeResources=certs/.*\.pem`; bb-tunnel's README still describes it.)
- GraalVM CE 25 has no macOS Intel build after 25.0.1: on `mac-x64` setup-graalvm falls back to
  25.0.1 and warns.
- Windows: no bb-fuse tools in the zip yet (see Open items).
- AGPL: the README's license section says the bb-fuse binaries are built from the submodule commit
  in the release's tagged tree.

## Open items

- Done: `bb10mt` ships prebuilt, downloaded by CMake from `BB10MT_URL` (a repository secret in CI), not tracked (built by Oleksandr, bb10root,
  0.6.0.0 beta 8, with the autoroot v4 package's `bb10mt.ini`, `loaders.dat`, `loaders.ini`); CMake picks the
  one for the platform being built. bb10mt has no releases upstream, and building it needs Lazarus,
  five packages and loader resources that aren't in its repo.
- Done: libusb ships next to `bb10mt` (CMake `LIBUSB`); `Runner` puts the program's folder first on
  `DYLD_LIBRARY_PATH` / `LD_LIBRARY_PATH`, Windows looks there by itself. CI: built from source for
  macOS 13 (Homebrew's is built for the runner's macOS only), libusb's VS2022 x64 DLL on Windows, the
  distro's on Linux. `bb10mt` also loads LZO when it starts
  and crashes without it: CMake bundles conda-forge's build the same way, and CI starts each package's bb10mt.
- `bb10mt flash` with the two .exe files, its exit codes and its password prompt: verify on a device.
- Whether the cap-based autoloaders need an x86 VC runtime on a clean Windows: verify on a clean VM.
- Whether `bb10mt.exe` (libusb) can reach the phone with BlackBerry's driver, or needs WinUSB (Zadig).
- Blend over USB: whether it also needs the tunnel (bb-tunnel keys a tunnel by "USB host−1 or Wi-Fi
  address").
- Whether bb-link works on Windows; if it does, build it on the Windows runner too (GraalVM CE 25
  has a windows-x64 build).
- Blend's own pairing and login: Blend has its own `/pairing/pair` exchange and a password/`authi`
  login per bb-tunnel's PROTOCOL.md; details are in bb-fuse's `analysis/` docs, which aren't in the
  public repo.
- `blendPolicy`: what its values mean isn't documented, so the tab doesn't warn on it yet.
- bb-fuse upstream: the missing `bb-blend-spa` module breaks every Maven build at `918a992`; drop the
  CI workaround (and the README note) once upstream fixes it.
- `mac-x64` builds the bb-fuse tools with GraalVM CE 25.0.1, the last Intel build: decide whether to
  keep that or ship the Intel package without them.
