# bb10mt-gui — plan

A Qt 6 Widgets (C++17, CMake) desktop hub for Windows, macOS and Linux that drives the
`bb10mt` CLI and embeds `bbinstaller`. The CLI is used as a black box: only its commands,
arguments and exit codes matter.

## Sources reused

| What | How |
| --- | --- |
| `bb10mt` (FPC CLI, GPLv3, github.com/bb10root/bb10mt) | Bundled binary next to the GUI executable, run with `QProcess`. |
| `bbinstaller` (Qt 6, GPL-3.0, github.com/zsavajji/bbinstaller) | Git submodule `third_party/bbinstaller`; compile `src/bb.cpp` + `src/mainwindow.cpp` into the hub and show its `MainWindow` (a plain `QWidget`) as a tab. Not `add_subdirectory` (it would drag in its exe, CPack and CTest). |

License of the hub: GPL-3.0 (it links bbinstaller code).

## Tabs

1. **Patches**: open/edit/save `patch.txt`.
2. **Build**: `bb10mt batch -i <autoloader.exe> -s <patch.txt> -o <outdir> [-c]`, cwd = folder of patch.txt
   (so relative `push "patchdata/..."` sources resolve). Produces `<name>_os.exe`, `<name>_radio.exe`.
3. **Flash**
   - Windows: run `<name>_os.exe`, then `<name>_radio.exe` (autoroot v4 flow). The error the OS
     autoloader shows at the end is expected. Each autoloader gets its own console window
     (it may ask for the device password).
   - macOS/Linux: `bb10mt flash -i <file>[,<file>]` with the OS and radio bundles from the build folder.
   - All: **Device info** = `bb10mt info`. Confirmation dialog before any flash.
4. **Install apps**: bbinstaller's widget (.bar sideload over the USB network link).
5. **Console**: `bb10mt <any args>`; **Help** = `bb10mt --help-complete`. Covers every other command.

Shared bottom log pane (ANSI stripped, `\r` progress lines overwrite the last line), Cancel (with a
"killing a flash can brick the phone" confirmation), Save log. One process at a time.
`bb10mt` lookup: Settings override → next to the GUI executable → `PATH`.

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

Templates (autoroot v4 blog): root helpers `touch /var/rootdata/use.root`; sshd at boot
`touch /var/rootdata/use.sshd`; BerryCore as root `touch /var/rootdata/use.berrycore`; SSH authorized
key (push/chmod 644/chown 0:0 of `patchdata/var/etc/ssh/authorized_keys2`); persistent SSH host keys
(`ssh_host_rsa_key` chmod 600, `.pub` chmod 644, chown 0:0).

## bb10mt batch exit codes

0 ok · 1 input file missing · 2 OS bundle not found / compaction failed · 3 not enough disk space
(needs 4× the autoloader size) · 4 nothing to pack · 5 rebuilding an autoloader failed · 255 (-1)
UFS or LST file not found.

## Platform notes

- **Windows**: built with MSVC (Qt official `msvc2022_64`). Qt, the hub and Qt's OpenSSL DLLs need the
  VC++ 2015–2022 x64 runtime, so the portable zip carries it app-local
  (`%VCToolsRedistDir%\x64\Microsoft.VC14*.CRT\*.dll`, supported by Microsoft, no admin needed).
  `bb10mt.exe` is FPC-built and needs no VC runtime. OpenSSL 3 DLLs are shipped because the phone only
  speaks TLS 1.0, which Schannel refuses. The BlackBerry USB driver must be installed for the autoloaders
  and for bbinstaller's RNDIS link.
- **macOS**: universal is not needed; arm64 and x64 builds, each with the matching `bb10mt` in
  `Contents/MacOS`, ad-hoc signed after `macdeployqt`. Min macOS 13.
- **Linux**: AppImage (Fusion style). USB access for `bb10mt` needs `packaging/99-blackberry.rules`
  (vendor `0fca`) in `/etc/udev/rules.d/`; the AppImage can't install it, the README says how.

## Layout

```
CMakeLists.txt
src/main.cpp            app setup, OpenSSL backend, style
src/hubwindow.{h,cpp}   tabs, log pane, Build/Flash/Console tabs, settings
src/patchfile.{h,cpp}   patch.txt parse/format/validate (QtCore only)
src/patcheditor.{h,cpp} Patches tab
src/runner.{h,cpp}      QProcess wrapper for bb10mt and the autoloaders
tests/tst_patchfile.cpp
third_party/bbinstaller (submodule)
packaging/              icons, .desktop, .rc, udev rule
.github/workflows/build.yml
```

## Open items

- Where CI gets the `bb10mt` binaries (build from source with lazbuild, or bb10mt releases).
  For now CMake option `BB10MT_BINARY` and CI's drop-in folder `third_party/bb10mt-bin/<platform>/`.
- Which files `bb10mt flash` expects on macOS/Linux (OS `.unsigned` + radio `.signed` bundles, or the
  `_os.exe`): verify on a device.
- Whether the cap-based autoloaders need an x86 VC runtime on a clean Windows: verify on a clean VM.
- Download location of the BlackBerry USB driver for the README.
