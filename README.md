# ClipCam

A Windows 11 tray app for capturing a region, window, or screen. ClipCam puts **sharp AV1 clips under 20 MB** on your clipboard by default. It keeps the original resolution and frame rate when they fit and adjusts the encode to meet the size limit.

- **Ctrl+Alt+S** takes screenshots you can annotate and copy.
- **Ctrl+Alt+R** records video with optional mic and desktop audio. Scrub, trim, and copy clips from the preview.

Find the original recordings and compressed exports in `%LOCALAPPDATA%\ClipCam\Captures`.

## Build and run

Install Visual Studio 2022 C++ desktop tools, CMake, and the Windows 11 SDK. Put a full FFmpeg build with `ffmpeg.exe` and `ffprobe.exe` on `PATH`.

```powershell
.\build.ps1
.\build\Release\ClipCam.exe
```
