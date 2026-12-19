<p align="center">
  <img src="WinAlign256.png" alt="WinAlign" width="96">
</p>

<h1 align="center">WinAlign</h1>

<p align="center">
  Aligns windows on a grid, or on each other, with mouse, touch or keyboard.
</p>

<p align="center">
  <b>English</b> · <a href="README.de.md">Deutsch</a>
</p>

---

WinAlign is a native Win32 application in C++20 with no runtime dependencies
and no installer: one EXE that lives in the notification area.

> **Status:** WinAlign draws guides while windows are moved and snaps them when
> they are released. A fixed grid is not implemented yet.

## Guides

While a window is moved or resized, WinAlign draws on the desktop right behind it:

- **Distances** to the four edges of the work area in pixels, the smaller one of
  each direction with a filled label.
- **Position and size** next to the window.
- **Alignment** with the work area and other visible windows: dashed when an edge or centre is
  close, solid when it fits exactly.

The crosshair (distances, position and size) and the edges (alignment) can be
switched on and off independently of each other. The lines of an aligned centre
are edges, but appear only when both are on: across the whole screen they look
like a crosshair themselves.

Normally only the windows on the same monitor count. With **Edges across all
monitors** (tray menu or settings, `edges.acrossMonitors`) the windows on the
other monitors do as well: the line then runs across the gap between the
screens, and the window snaps to them, too. The crosshair stays on its monitor.

Windows lines the monitors up in pixels. If they differ in pixel density, or
one stands higher than the display settings say, such a line is broken on the
desk. **Calibrate monitors...** (tray menu or settings) fixes that: on each
other monitor, drag the orange middle line onto the blue middle line of the
primary monitor (this moves all three), then the upper or lower orange line
onto its blue one (the outer lines spread around the middle), and press OK. WinAlign stores scale and shift per monitor
in `edges.monitors` and from then on draws each piece of a line, and snaps,
where it physically continues.

## Guide lines of your own

Besides the edges of the windows and of the screen, fixed lines of your own
can be placed. Windows align with them and snap to them like to the edge of
another window: every edge and the centre, when moving as when dragging an
edge. While a window is moved they show dotted (orange) on its monitor; when
one fits, it is drawn over as an edge. At the same offset the work area wins,
then the own lines, then other windows.

**Edit guide lines...** (tray menu or settings) puts a dark, see-through layer
over all monitors:

- With a **finger, pen or mouse**: tap where the line should go, then
  **+ Vertical** or **+ Horizontal** (buttons at the lower right of the primary
  monitor). There are also **Delete**, **Pixels/Percent**,
  **This monitor/All monitors** for the selected line, and **Snap** to turn
  snapping off and on.
- **Double click** or **double tap** adds a vertical line, with **Shift** a
  horizontal one; **V** and **H** do the same at the mouse.
- **Drag** a line to move it. It snaps to the middle, the thirds and quarters
  of the monitor, the edges of the work area and the edges of the windows
  behind; with **Ctrl** it moves freely.
- **Drag it off** its monitor, press **Delete**, **right click** it or press **Del** to remove it.
- The selected line: the **arrow keys** move it (with Shift by 10), **P**
  switches between pixels and percent of the monitor, **A** between this
  monitor and all monitors, **Tab** selects the next one.
- **OK** or **Enter** saves, **Cancel** or **Esc** discards.

They are stored in `guideLines.lines`, one line per entry, and can be edited by
hand just as well:

```jsonc
"guideLines": {
  "show": true,
  "lines": [
    { "x": 640, "monitor": "DEL41A8#5&2c7a6b2&0&UID4353" },  // on this monitor only
    { "y": "50%" },                                          // on every monitor
  ],
},
```

`x` is a vertical line, `y` a horizontal one, in pixels from the left or top of
the monitor or in percent of its width or height. Without `monitor` the line is
on every monitor. Lines under the taskbar do not count.

## Snapping

When the window is released at a dashed line, i.e. at most 8 pixels (set with
`edges.tolerance`) off (at
100 % scaling), WinAlign puts it exactly there. A moved window keeps its size;
of a resized one only the dragged edges snap. A dragged edge also snaps to the
centre of another window or of the screen, so a window can be made half as
large as the one below it.

Hold **Ctrl** while releasing to leave the window where it is. If Windows itself
has docked or maximized it at the edge of the screen, WinAlign does not interfere.

## Programs running as administrator

For their windows, guides and snapping only work if WinAlign was started as
administrator, too. Otherwise Windows does not report the movements.

## Use

- **Double click on the tray icon:** settings window.
- **Right click:** menu with *Paused*, *Edges across all monitors*, *Calibrate monitors*, *Edit guide lines*, settings, configuration file, backup, log, *Check for updates* (*Update to ...* when a newer release is out), About and Exit.
- **Paused** (top of the tray menu, as in MinFlyout): no guides and no snapping until it
  is clicked again; window movements are not watched meanwhile. The tooltip of the tray
  icon says *Paused*. Every start begins unpaused.
- **`WinAlign.exe /settings`** (also `-settings` or `--settings`): opens the
  settings window. If WinAlign is already running, the running instance opens it.
- **Exit** is also at the bottom left of the settings window, below the pages.

Only one instance runs at a time.

## Configuration

`%APPDATA%\WinAlign\config.jsonc`, created with comments on the first start.
The settings window writes into it and leaves comments and layout alone; saving
the file by hand applies the changes right away.

| Key           | Default | Meaning                                                  |
|---------------|---------|----------------------------------------------------------|
| `theme` | `"system"` | `system`, `light` or `dark`: settings window, tray menu and guides |
| `showGuides` | `true` | Crosshair: distances, position and size while a window is moved or resized |
| `showAlignment` | `true` | Edges: alignment lines with the work area and other windows |
| `crosshair.colorLight` / `colorDark` | `"#1C6FE8"` | Colour of the crosshair in the light / dark theme |
| `crosshair.opacity` | `100` | Opacity of the crosshair in percent (10-100) |
| `crosshair.style` | `"solid"` | Line style: `solid`, `dashed` or `dotted` |
| `crosshair.units` | `"px"` | Distances, position and size in `px` or `percent` of the work area |
| `labels.backgroundLight` / `backgroundDark` | `"#FFFFFF"` / `"#202020"` | Background of the value boxes in the light / dark theme |
| `labels.textLight` / `textDark` | `"auto"` | Text and border of the value boxes; `auto` = line colour |
| `edges.colorLight` / `colorDark` | `"#1C6FE8"` | Colour of the edges in the light / dark theme |
| `edges.opacity` | `100` | Opacity of the edges in percent (10-100) |
| `edges.style` | `"auto"` | `auto` (dashed when close, solid when exact), `solid`, `dashed`, `dotted` |
| `edges.tolerance` | `8` | How close an edge counts as aligned and snaps (pixels at 100 %, 0-50) |
| `edges.acrossMonitors` | `false` | Also align with windows on the other monitors (also in the tray menu) |
| `edges.monitors` | – | Scale and shift per monitor, written by *Calibrate monitors...* |
| `guideLines.show` | `true` | Draw your own guide lines while a window is moved (windows align with them either way) |
| `guideLines.colorLight` / `colorDark` | `"#F7630C"` | Colour of your own guide lines in the light / dark theme |
| `guideLines.style` | `"dotted"` | `solid`, `dashed` or `dotted`; their opacity is that of the edges |
| `guideLines.lines` | `[]` | The lines, written by *Edit guide lines...* or by hand |
| `snap` | `true` | Snap to close edges when the window is released |
| `logToFile`   | `false` | Also write the log to a file next to the configuration   |
| `watchConfig` | `true`  | Reload the configuration as soon as the file is saved    |
| `checkForUpdates` | `true` | Ask GitHub for a newer release a minute after the start and every six hours |

### Carrying the configuration between machines

A machine keeps its configuration in `%APPDATA%`; a person keeps several machines. Two
tray menu entries bridge that, and both appear **only where they can work**. The settings
window has the same two under *General → Backup*; there they are always listed, greyed out
with the reason where they cannot work:

| Entry | Appears when | Does |
|---|---|---|
| *Back up configuration as `<COMPUTERNAME>`.config.jsonc* | `P:\Sachen\Settings` exists | copies `config.jsonc` to `P:\Sachen\Settings\WinAlign\<COMPUTERNAME>.config.jsonc` |
| *Compare with the backup in Beyond Compare* | that folder exists **and** Beyond Compare 5 is installed | opens `P:\Sachen\Settings\WinAlign` against `%APPDATA%\WinAlign` |

One file per machine, named after it, so one folder holds them all. The file is
**copied**, not written afresh from the parsed values, so its comments survive. An existing
backup for this computer is overwritten.

Whether the share is mounted and Beyond Compare is installed is found out on a worker
thread, once at startup and again after each time the menu closes; the menu only reads
the answer and never waits for a network drive. A drive mounted while WinAlign runs shows
up the next time the menu is opened. Beyond Compare is looked for in its registry key, its
default install folder and `App Paths\BCompare.exe`; a path found only through the last
one is accepted when the executable's version resource says 5.

`P:\Sachen\Settings` is a single constant at the top of `SettingsBackup.h`. It is the same
share and the same layout as in MinFlyout.

## Updates

WinAlign asks GitHub for the [latest release](https://github.com/kokolorix/WinAlign/releases/latest)
a minute after the start and then every six hours (off with `checkForUpdates`, or in the
settings under *General → Updates*). A release is newer when the version in its tag
(`Version1.0.0.46`) is larger than the running one. It is announced once with a balloon at the
tray icon, and the tray menu entry becomes *Update to 1.0.0.46...*. Nothing is installed without
being asked.

*Check for updates...* (tray menu, or *Check now* in the settings under *General* or *About*) opens the update dialog and
checks right away. There:

- **Update and restart** downloads the ZIP of the release for the running platform
  (`WinAlign.Version.<version>.x64.zip` or `...ARM64.zip`), checks it against the SHA-256
  GitHub publishes for the asset, and takes every file of its platform folder: `WinAlign.exe`,
  `WinAlign.pdb` and `WinAlign.version.json`. The executable must match the marker (size,
  SHA-256, link time) and the processor of the running build. Each file is written next to
  the running one as `<name>.new`; the running one is renamed to `<name>.old` and the new one
  takes its name. WinAlign then starts the new executable and ends; the new one waits for the
  old process and deletes the `.old` files.
- **Release page** opens the release in the browser, for the release notes or to download the
  ZIP by hand - for example when WinAlign runs from a folder it cannot write to.

A release therefore needs one ZIP per platform whose name ends in `.<platform>.zip` and which
holds a folder of that name (`x64/`, `ARM64/`) with the files of the Release build.

## Log

The log goes to the debugger output, with `logToFile` also to
`%APPDATA%\WinAlign\WinAlign.exe-Debug.log` (rotated at 8 MB to
`...-Debug1.log`). The format is the one of MinFlyout and ClipWatch - ten tab
separated columns including the call stack - so LogViewer opens it directly.

## Build

Open `WinAlign.slnx` in Visual Studio 2026 (toolset v145, "Desktop development
with C++"), or:

```
msbuild WinAlign.slnx -p:Configuration=Release -p:Platform=x64
```

A Release build also writes `WinAlign.version.json` and deploys to
`P:\Sachen\SW\Tools\WinAlign\<platform>` if that folder exists.

### Version

`Version.txt` holds `major.minor.patch`. The pre-build step
(`Tools\GenerateVersion.ps1`) adds the commit count as the fourth field and
writes commit, branch and dirty state to `Version.h` and `Version.doxyfile`.

### Documentation

Build the `Docs` project, or run `doxygen WinAlign.dox`; the result is
`WinAlign\html\index.html`. Needs Doxygen and Graphviz on the PATH.

### Release

Build the `Release` project (under *Tools* in the solution; it is never part of a normal
build) to publish a GitHub release:

1. Write what is new in `release\ReleaseNotes.md` (Markdown; `{version}` is replaced by the
   version), commit and push.
2. Build `Release`. It builds WinAlign in Release for x64 and ARM64, packs each into
   `WinAlign.Version.<version>.<platform>.zip` (folder `<platform>\` with `WinAlign.exe`,
   `WinAlign.pdb` and `WinAlign.version.json`, the layout the updater expects), creates the
   tag `Version<version>` on the built commit and the release `Version <version>` with the
   notes as its text and the ZIPs as its assets. The ZIPs stay in `WinAlign\release`.

It stops with an error on uncommitted changes, on a commit that is not pushed yet and on a
tag that exists already. Needs the [GitHub CLI](https://cli.github.com), signed in with
`gh auth login`. `msbuild release\Release.vcxproj -p:ReleaseDraft=true` creates a draft
instead, which the updater does not see until it is published.

### Icon

The icon is maintained in `WinAlign.gfie` (Greenfish Icon Editor, each size
with its own layers) and exported from there as `WinAlign.ico` and the PNG
files. `WinAlign.svg` is drawn by hand after the 256 px image and has to be
updated separately when the icon changes.

## License

[MIT](LICENSE)
