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

> **Status:** WinAlign draws guides while windows are moved. It does not move
> anything itself yet: snapping and the grid are not implemented.

## Guides

While a window is moved or resized, WinAlign draws on the desktop right behind it:

- **Distances** to the four edges of the work area in pixels, the smaller one of
  each direction in blue.
- **Position and size** next to the window.
- **Alignment** with other visible windows: dashed when an edge or centre is
  close, solid when it fits exactly.

For windows of programs running as administrator, the guides only appear if
WinAlign was started as administrator, too. Otherwise Windows does not report
their movements.

## Use

- **Double click on the tray icon:** settings window.
- **Right click:** menu with settings, configuration file, log, About and Exit.

Only one instance runs at a time.

## Configuration

`%APPDATA%\WinAlign\config.jsonc`, created with comments on the first start.
The settings window writes into it and leaves comments and layout alone; saving
the file by hand applies the changes right away.

| Key           | Default | Meaning                                                  |
|---------------|---------|----------------------------------------------------------|
| `showGuides` | `true` | Guides while a window is moved or resized |
| `showAlignment` | `true` | Also alignment with other windows |
| `logToFile`   | `false` | Also write the log to a file next to the configuration   |
| `watchConfig` | `true`  | Reload the configuration as soon as the file is saved    |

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

### Icon

`WinAlign.svg` is the source for 32 pixels and up, `WinAlignSmall.svg` for 16 to
24. `WinAlign.ico` and the PNG files are rendered from them.

## License

[MIT](LICENSE)
