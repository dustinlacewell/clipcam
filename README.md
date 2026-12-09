# ClipCam

A Windows 11 tray app for capturing a region, window, or screen. ClipCam puts **sharp AV1 clips under 20 MB** on your clipboard by default. It keeps the original resolution and frame rate when they fit and adjusts the encode to meet the size limit.

- **Ctrl+Alt+S** takes screenshots you can annotate and copy.
- **Ctrl+Alt+R** records video with optional mic and desktop audio. Scrub, trim, and copy clips from the preview.

In **Window** mode, hover over a Chrome page to select its content, or hover over the tabs or toolbar to select the whole window.

To choose where ClipCam records audio from, right-click its tray icon and open **Desktop audio device** or **Microphone device**. Use the speaker and mic buttons in the recording toolbar to turn each source on or off.

Find the original recordings and compressed exports in `%LOCALAPPDATA%\ClipCam\Captures`.

## Download and run

Download ClipCam for Windows 11 from [GitHub Releases](https://github.com/dustinlacewell/clipcam/releases/latest).

- **Installer.** Run `ClipCam-windows-x64-setup.exe`. Choose whether ClipCam starts when you sign in. Search for ClipCam in Start to open it or pin it to the taskbar.
- **Portable ZIP.** Extract `ClipCam-windows-x64.zip` and run `ClipCam.exe`.

ClipCam builds the FFmpeg libraries into the app. The release includes the FFmpeg sources and build files in `ClipCam-ffmpeg-source.zip`.

## Build and run

Install Git, the Visual Studio 2022 C++ desktop tools, CMake, and the Windows 11 SDK. The first build downloads and builds the FFmpeg libraries.

```powershell
.\build.ps1
.\build\Release\ClipCam.exe
```

## Build a release

Push a version tag such as `v1.0.0`. The Release workflow builds the Windows installer, portable ZIP, and FFmpeg source ZIP. It adds all three to a draft on GitHub. Open the draft to review and publish it.

Run the workflow manually to build the downloads without creating a release.

## License

ClipCam is available under the GNU General Public License, version 2 or later. See [LICENSE](LICENSE).
