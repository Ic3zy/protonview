# ProtonView — Dolphin Proton Prefix Identifier

**English** | [Türkçe](README.tr.md)

Shows which application each Steam Proton `compatdata` folder belongs to,
inside Dolphin. Folder names/AppIDs are never changed and Steam's files are
never touched (see the "xattr note" below).

```
steamapps/compatdata/
├── 227300        → Euro Truck Simulator 2
├── 3665324850    → YandereSimulator.exe
└── 4242424242    → (unknown — overlay only)
```

![compatdata folder in Dolphin](docs/screenshot.png)

## How it works

Two components (see [`docs/RESEARCH.md`](docs/RESEARCH.md) for the full
rationale and comparison of alternatives):

1. **Name worker** — the worker for the `file://` protocol. The name shown in
   Dolphin comes only from the KIO worker's `UDS_DISPLAY_NAME` field; this
   worker rewrites it to **"(Application Name) AppID"** for
   `.../steamapps/compatdata/<appid>` entries (e.g. `(Euro Truck Simulator 2) 227300`).
   Sorting by name and the filter bar work on this display name. Real folder
   names/AppIDs are unchanged; the worker implements all other `file://`
   operations (stat/listDir/get/put/copy/del/…) on the local filesystem.
2. **Icon overlay** — `KOverlayIconPlugin` (`kf6/overlayicon`). Adds an
   atom/proton emblem to the same folders. Nothing is written to disk.

> **Important:** While `QT_PLUGIN_PATH` includes this plugin, the worker is
> the `file://` worker for KDE applications in the session. To remove:
> delete the `.so` (+ remove the session script); the protocol falls back to
> the real `kio_file`. Known difference: ACL fields are not provided (the
> Properties ACL tab stays empty).
>
> **xattr note:** The worker also syncs the `user.xdg.comment` xattr (for
> Dolphin's Comment column; its values are only resolved when Baloo indexing
> is enabled). Disable it with `PROTONVIEW_NO_XATTR=1`.

> **Without Baloo:** You don't need Baloo to see names (the worker path).
> With Baloo enabled the Comment column also fills; without it the column
> stays empty — the name is already in the Name column.

## Requirements

- Linux, KDE Plasma 6, Dolphin, KDE Frameworks 6, Qt 6
- Native Steam (`~/.local/share/Steam` or `~/.steam/steam`)
- Build: CMake, Ninja/Make, ECM (`extra-cmake-modules`), KF6 KIO/CoreAddons dev

## Installation

User install (no root needed):

```bash
cmake -S . -B build -DCMAKE_INSTALL_PREFIX="$HOME/.local" -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
ctest --test-dir build
cmake --install build
```

Installed files (for prefix `$HOME/.local`):

- `lib/qt6/plugins/kf6/overlayicon/libprotonview_overlay.so`
- `lib/qt6/plugins/kf6/kio/libprotonview_fileworker.so` (file worker)
- `bin/protonview` (CLI)
- `share/icons/hicolor/scalable/status/protonview.svg`

**Important (user install):** KPluginMetaData only scans Qt's
`libraryPaths()`; a system Dolphin cannot find `~/.local/lib/qt6/plugins` by
default. For Dolphin to find the plugins, `QT_PLUGIN_PATH` must be set in
the session environment. On Plasma, the persistent way is a session script:

```bash
mkdir -p ~/.config/plasma-workspace/env
cat > ~/.config/plasma-workspace/env/protonview.sh <<'EOF'
#!/bin/sh
QT_PLUGIN_PATH="$HOME/.local/lib/qt6/plugins${QT_PLUGIN_PATH:+:$QT_PLUGIN_PATH}"
export QT_PLUGIN_PATH
EOF
chmod +x ~/.config/plasma-workspace/env/protonview.sh
```

Then **log out and back in** (or launch Dolphin manually for now:
`QT_PLUGIN_PATH="$HOME/.local/lib/qt6/plugins" dolphin`).

## Downloadable release (GitHub Releases)

If you don't want to build from source, grab
`protonview-vX.Y.Z-linux-x86_64.tar.xz` from the
[Releases](https://github.com/Ic3zy/protonview/releases) page
(verify with `sha256sum -c *.sha256`):

```bash
mkdir -p /tmp/protonview-release
tar -xJf protonview-v*-linux-x86_64.tar.xz -C /tmp/protonview-release --strip-components=1
cp -r /tmp/protonview-release/lib/* ~/.local/lib/
cp /tmp/protonview-release/bin/protonview ~/.local/bin/
cp -r /tmp/protonview-release/share/icons/hicolor/* ~/.local/share/icons/hicolor/
# then add the QT_PLUGIN_PATH session script above and re-login
```

The tarball root uses the `lib/`, `bin/`, `share/` layout; for a system
install, copy the same content under `/usr` (the user install + session
script is recommended for correct worker precedence, see RESEARCH.md).

## Usage

1. Open a library's `steamapps/compatdata` folder in Dolphin — every prefix
   folder appears as `(Application Name) AppID` with the atom emblem.
2. View-independent: the name is part of the folder name itself, in Icons
   view and Details view alike. Sort by name via the Name column.

CLI (mapping check / manual sync / uninstall cleanup):

```bash
protonview                   # AppID -> application name list
protonview --sync-comments   # sync xattrs now
protonview --clear-comments  # remove the xattrs we wrote (before uninstall)
protonview --sync-directory  # Baloo-free alternative: writes ".directory" Comment (Type column, opt-in)
protonview --clear-directory # removes the ".directory" files we wrote
```

Environment variables:

- `PROTONVIEW_STEAM_ROOTS` — colon-separated Steam roots (overrides default discovery)
- `PROTONVIEW_NO_XATTR=1` — plugin does not write xattrs (emblem only)

## Uninstall

```bash
protonview --clear-comments        # xattr cleanup
protonview --clear-directory       # .directory cleanup (if used)
rm -f ~/.config/plasma-workspace/env/protonview.sh   # QT_PLUGIN_PATH script
xargs -r rm < build/install_manifest.txt             # plugin + worker + CLI + icon
gtk-update-icon-cache ~/.local/share/icons/hicolor 2>/dev/null || true
```

Then log out and back in (or restart Dolphin/apps); the `file://` protocol
falls back to the real `kio_file` worker.

## Known limitations

- Names appear in the Name column as `(Application) AppID`; a standalone
  `Application` column cannot be defined via Dolphin's plugin API.
- While the `QT_PLUGIN_PATH` script is active, the worker is the `file://`
  worker for KDE applications in the session (a conscious choice; see
  uninstall above). ACL fields are not provided; the basic FileJob
  operations (open/read/write/seek/truncate) are supported.
- Prefixes whose name exists in no local metadata (deleted games/shortcuts)
  only get the emblem; no name is invented for them.
- Native Steam only; Flatpak Steam is out of scope for this release.
- Primary sources are `.acf` and `shortcuts.vdf`; parsing
  `appcache/appinfo.vdf` was deliberately left out (see RESEARCH.md).

## License

GPL-2.0-or-later — see [LICENSE](LICENSE).
