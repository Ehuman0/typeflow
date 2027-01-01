# TYPEFLOW

A lightweight Windows typing practice app with timed & word-count tests, PDF/Word/text document practice, and a music playlist that slows down and lowers volume when you mistype.

## How to Install (Windows 10 / 11)

1. Download **`TypeFlow-Setup.exe`** from the [Releases](../../releases) page.
2. Double-click **`TypeFlow-Setup.exe`**.
   - If Windows SmartScreen appears, click **More info** -> **Run anyway** (the installer is unsigned).
3. Follow the prompt to install. TypeFlow installs per-user into `%LOCALAPPDATA%\Programs\TypeFlow` (no admin rights required), adds a **TypeFlow** shortcut to your Start Menu, and launches automatically.

### Uninstalling
Open **Windows Settings -> Apps -> Installed apps**, search for **TypeFlow**, and click **Uninstall**.

## Features

- **Typing Modes (`type` tab):** `15s`, `30s`, `60s`, `25 words`, and `50 words` tests with live WPM, raw WPM, accuracy %, blinking vertical beam caret, live QWERTY keycap & missed-key visualizer, `Ctrl+Backspace` to delete words, and `Tab` / `Esc` to restart.
- **Document Practice (`Documents` tab):** Upload `.pdf`, `.txt`, `.md`, or `.docx` files. Long documents are split into ~70-word passages with saved progress.
- **Music Playlist & Typo Ducking (`Playlist` tab):**
  - Add local `.mp3`, `.wav`, `.flac`, `.m4a`, `.aac`, or `.wma` files.
  - Paste YouTube or Spotify track URLs (requires [`yt-dlp`](https://github.com/yt-dlp/yt-dlp) on your `PATH`, e.g. `winget install yt-dlp`).
  - Typing correctly plays at your set volume and `1.0x` speed; a wrong key smoothly ducks to `25%` volume and `0.6x` speed until 3 correct keys in a row or ~1.5s pass.
- **Themes:** Switch in the top-right between **light**, **dark**, and **spark**.
- **History (`History` tab):** Saves completed sessions locally in `%APPDATA%\TypeFlow\data.json`.
- **In-App Updates (`v0.2.0` tab):** Pre-configured with `Ehuman0/typeflow` to check GitHub Releases 4 times a day (every 6 hours), view patch notes, and toggle **Auto-Update** or update in-place without reinstalling.
