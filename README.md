<h1 align="center">
  <img src="icon.png" width="40" alt="" align="top">
  Crimson Trailblazer
</h1>

A lightweight, click-through cursor trail for Windows, inspired by the trail in rhythm games such as osu!. A fork of Cursor Trailblazer.

Code is very highly assisted by Claude

<p align="center">
  <img src="https://img.shields.io/badge/claude-%23D97757.svg?style=for-the-badge&logo=claude&logoColor=white" alt="Claude" />
  <img src="https://img.shields.io/badge/c%2B%2B-%2300599C.svg?style=for-the-badge&logo=cplusplus&logoColor=white" alt="C++" />
  <img src="https://img.shields.io/badge/LICENSE-MIT-informational?style=for-the-badge" alt="LICENSE">
  <img src="https://img.shields.io/github/actions/workflow/status/KhoiCookie/cursor-trailblazer/build.yml?style=for-the-badge" alt="BUILD STATUS">
</p>

![hello, written by five cursor trails](preview.png)

## Two editions

| File | What you get |
| --- | --- |
| `CrimsonTrailblazer.exe` | The app window, plus the tray icon |
| `CursorTrailblazer-Tray.exe` | Tray icon only, like the classic |

They share the same settings. Run one at a time.

## Features

- Glow ribbon or classic dots
- Cyan, pink, gold, purple, green or rainbow
- Three lengths, and any size from 0.1x to 2x: drag, type it, or step it with the arrows (Shift for bigger steps)
- Import an osu! skin (`.osk`) to use its cursor and cursor trail
- Glowing dot cursor in your chosen color (turn it off with **Dot cursor** in the tray menu)
- App window with live previews, search, details pages and animations
- Tray menu with pause, start with Windows and exit
- Written in C++ with the Win32 API and GDI+, no third-party libraries

## Use

Run `CrimsonTrailblazer.exe`, then click the tray icon to change settings. They are saved in `%APPDATA%\CursorTrailblazer.ini`.

If the app is force-closed (for example from Task Manager) and the dot stays behind, open the app and choose **Exit** to get your normal cursor back.

### osu! skins

Choose **Import .osk** in the app window. Only `cursor.png` and `cursortrail.png` are taken from the skin, using the `@2x` versions when it has them, and saved in `%APPDATA%\CursorTrailblazer\skin`. If a skin has just one of the two, the built-in one covers the other. Picking a built-in color or style switches back from the skin's trail; **Use skin** turns it on again.

`skin.ini` is not read, so the cursor is always centered and does not rotate or expand, and `cursormiddle.png` is ignored.

The tray-only edition (`CursorTrailblazer-Tray.exe`) keeps the original name and has no skin import.

Known limits:

- Games and apps that draw their own cursor (such as Roblox) keep it instead of the dot.
- The trail may not show over games in exclusive fullscreen, or over the Start menu and some other Windows panels.

## Build

With MinGW-w64 installed (on Linux, or in an MSYS2 shell on Windows):

```sh
sh build.sh
```

## Contributing

Issues and pull requests are welcome. Ideas for a start: custom trail images and sparkles.

## License

The app window uses the [Rubik](https://github.com/googlefonts/rubik) font under the [SIL Open Font License](fonts/OFL.txt). The code is under the [MIT license](LICENSE). This project is not affiliated with or endorsed by osu! or ppy Pty Ltd.
