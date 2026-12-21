# ZYX Tools

A small Windows desktop app for downloading YouTube audio or video. Paste a link, pick the format/quality, and save it locally.

![ZYX Tools screenshot](docs/screenshot.png)

## Why it looks like this

The UI is plain **HTML/CSS/JS** hosted inside a native **C++ + WebView2** app. I used a web UI because it's much easier for me to build a clean interface that way than with raw Win32 controls — so the frontend is the web UI, and the backend (yt-dlp/ffmpeg process, file dialogs, download/cancel) is C++.

## Features

- Audio: MP3, M4A, Opus, OGG, FLAC, WAV (bitrate picker)
- Video: MP4, WebM, MKV (resolution up to 4K)
- Progress, cancel, and "open folder"
- Single portable `.exe` (tools are bundled and prepared on first run)
- No telemetry; it only runs `yt-dlp` locally

## Download

Grab a prebuilt exe from the **Releases** page (Windows x64 / x86).

> Requires the [Microsoft Edge WebView2 Runtime](https://developer.microsoft.com/microsoft-edge/webview2/) (already included on Windows 11).

## Build

Prereqs:
- Windows 10/11
- Visual Studio 2022 with the **Desktop development with C++** workload (includes CMake)

1. Fetch the bundled tools into `tools/`:
   ```powershell
   .\download-tools.ps1
   # or: .\download-tools.ps1 -Arch x64|x86
   ```
2. Configure and build:
   ```bat
   cmake -S . -B build -G "Visual Studio 17 2022" -A x64
   cmake --build build --config Release
   ```
   The app is at `build\Release\ZYXTools.exe`. (Use `-A Win32` for 32-bit, and pass `-Arch x86` to the download script.)

## Notes

- The built exe is large because it bundles `ffmpeg` and `yt-dlp` (tradeoff for a single-file app). On first run it extracts them to `%LocalAppData%\ZYXTools\bin`.
- Only download content you own or have permission to save. Downloading from YouTube may violate its Terms of Service.

## Credits

- [yt-dlp](https://github.com/yt-dlp/yt-dlp)
- [FFmpeg](https://ffmpeg.org/)

## License

[MIT](LICENSE). You're free to use, copy, and modify this project — just please credit **@ItzZyann**.

© ItzZyann 2026

