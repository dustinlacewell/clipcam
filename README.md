# ClipCam

A Windows 11 tray app for capturing a region, window, or screen. ClipCam puts **sharp AV1 clips under 20 MB** on your clipboard by default. It keeps the original resolution and frame rate when they fit and adjusts the encode to meet the size limit.

- **Ctrl+Alt+S** takes screenshots you can annotate and copy.
- **Ctrl+Alt+R** records video with optional mic and desktop audio. Scrub, trim, and copy clips from the preview.

Find the original recordings and compressed exports in `%LOCALAPPDATA%\ClipCam\Captures`.

## Download and run

Get `ClipCam-windows-x64.zip` from [GitHub Releases](https://github.com/dustinlacewell/clipcam/releases). Extract the ZIP and run `ClipCam.exe` on Windows 11.

ClipCam builds the FFmpeg libraries into the app. The release includes the FFmpeg sources and build files in `ClipCam-ffmpeg-source.zip`.

## Build and run

Install Git, the Visual Studio 2022 C++ desktop tools, CMake, and the Windows 11 SDK. The first build downloads and builds the FFmpeg libraries.

```powershell
.\build.ps1
.\build\Release\ClipCam.exe
```

## Build a release

Push a version tag such as `v1.0.0`. The Release workflow builds the Windows ZIP and the FFmpeg source ZIP, then adds them to a draft on GitHub. Open the draft to review and publish it.

Run the workflow manually to build a ZIP you can download from the Actions run.

## License

ClipCam is available under the GNU General Public License, version 2 or later. See [LICENSE](LICENSE).
