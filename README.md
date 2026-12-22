# ZYX Tools

A small app for downloading YouTube audio or video. Paste a link, pick the format/quality, and save it locally.

- **Windows**: native **C++ + WebView2** desktop app (single portable `.exe`, tools bundled).
- **Android**: WebView app using the same HTML/CSS/JS UI, with a `youtubedl-android` (yt-dlp + FFmpeg) backend.

![ZYX Tools screenshot](docs/screenshot.png)

## Why it looks like this

The UI is plain **HTML/CSS/JS**. I used a web UI because it's much easier for me to build a clean interface that way than with raw Win32 controls.

- Windows frontend is the web UI hosted in WebView2; the backend (yt-dlp/ffmpeg process, file dialogs, download/cancel) is C++.
- Android reuses the same UI in an Android WebView; the backend uses the prebuilt `youtubedl-android` libraries.

## Features

- Audio: MP3, M4A, Opus, OGG, FLAC, WAV (bitrate picker)
- Video: MP4, WebM, MKV (resolution up to 4K)
- Progress, cancel, and "open folder"
- No telemetry; downloads run locally on your device

## Download

Grab **`Build Output.zip`** from the **Releases** page (built by GitHub Actions). It contains:
- Windows: `ZYXTools-win-x64.exe` / `ZYXTools-win-x86.exe`
- Android: per-ABI debug APKs + universal APK (sideload)

> Windows requires the [Microsoft Edge WebView2 Runtime](https://developer.microsoft.com/microsoft-edge/webview2/) (already included on Windows 11).

## Build (Windows)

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

## Build (Android)

Prereqs:
- JDK 17
- Android SDK (platform 35)

```bash
cd android
./gradlew :app:assembleDebug
```

APK output: `android/app/build/outputs/apk/debug/`. (The repo reuses `ui/` as the Android WebView assets during build.)

## Notes

- The Windows exe is large because it bundles `ffmpeg` and `yt-dlp` (tradeoff for a single-file app). On first run it extracts them to `%LocalAppData%\ZYXTools\bin`.
- The Android APK is also large because it bundles the Python/yt-dlp/FFmpeg runtime for Android ABIs.
- Only download content you own or have permission to save. Downloading from YouTube may violate its Terms of Service.

## Credits

- [yt-dlp](https://github.com/yt-dlp/yt-dlp)
- [FFmpeg](https://ffmpeg.org/)
- [youtubedl-android](https://github.com/yausername/youtubedl-android) (Android build)

## License

[MIT](LICENSE). You're free to use, copy, and modify this project - just please credit **@ItzZyann**.

c ItzZyann 2026
