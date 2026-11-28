# Audio Player

A lightweight, standalone Windows desktop audio player built with C++17, native Win32/GDI+, WASAPI shared-mode audio output, and embedded/hardware-accelerated decoders—compiled directly with `llvm-mingw` (zero external runtime DLLs).

![Audio Player](res/app.png)

---

## User Guide

### Quick Start
1. Run `Audio Player.exe` located in `build/Release/`.
2. **Drag & drop** any audio file (or folder) onto the window, pass a file path on the command line, or press <kbd>O</kbd> / click **Open File...**.
3. The selected track **automatically begins playing**, and the window title updates to `Audio Player - <filename>`.

### Features & Controls
- **Drag & Drop Auto-Play**: Drag and drop any supported audio file or folder directly onto the window (with a responsive dashed drop overlay) to load and play immediately.
- **Play / Pause / Stop / Loop**: Click the toolbar buttons or use keyboard shortcuts.
- **Interactive Waveform & Seekbar**: Displays the decoded waveform with played-region highlight and playhead; click or drag anywhere across the waveform or seekbar to scrub.
- **Volume Control**: Drag the volume slider or scroll the mouse wheel anywhere in the window (`±5%` steps) with a live percentage display.
- **Smart Folder Memory**: Opening a file remembers your last selected media directory.

### Keyboard & Mouse Shortcuts

| Input | Action | Description |
| :--- | :--- | :--- |
| <kbd>Spacebar</kbd> | **Play / Pause** | Toggle playback state |
| <kbd>O</kbd> / <kbd>o</kbd> | **Open File...** | Open file picker in the last selected folder |
| <kbd>L</kbd> / <kbd>l</kbd> | **Loop Toggle** | Switch loop mode between ON and OFF |
| <kbd>Mouse Wheel Up/Down</kbd> | **Volume** | Adjust volume in `±5%` steps |
| <kbd>Click / Drag</kbd> | **Seek / Scrub** | Seek anywhere on the waveform or seekbar |
| <kbd>Drag & Drop</kbd> | **Load & Auto-Play** | Drop an audio file or folder onto the window |

---

## Supported Audio Formats

| Format | Extension | Decoder Engine |
| :--- | :--- | :--- |
| **WAV** | `.wav` | `dr_wav` + Windows Media Foundation fallback |
| **MP3** | `.mp3` | `dr_mp3` + Windows Media Foundation fallback |
| **FLAC** | `.flac` | `dr_flac` + Windows Media Foundation fallback |
| **AAC** | `.aac` | Windows Media Foundation (`IMFSourceReader`) + `faad2` ADTS fallback |
| **M4A** | `.m4a` | Windows Media Foundation (`IMFSourceReader`) + `faad2` fallback |
| **OGG / Vorbis** | `.ogg` | `stb_vorbis` + Windows Media Foundation fallback |
| **AIFF / AIFC** | `.aif`, `.aiff` | Built-in IFF PCM / `sowt` / IEEE float parser |
| **WMA** | `.wma` | Windows Media Foundation (`IMFSourceReader`) |

---

## Developer Guide

### Project Layout

```text
AudioPlayerApp/
├── .zed/
│   ├── settings.json         # Editor formatting & clangd LSP settings
│   └── tasks.json            # Build, run, and clean tasks
├── src/
│   ├── Main.cpp              # wWinMain entry point, OLE/GDI+ lifecycle & CLI arg loading
│   ├── MainWindow.h / .cpp   # Win32 window, GDI+ double-buffered UI & IDropTarget
│   └── AudioEngine.h / .cpp  # WASAPI shared-mode audio output & transport state
├── lib/
│   ├── AudioDecoder.h / .cpp # Unified multi-format audio decoder & peak extractor
│   ├── ComPtr.h              # Minimal RAII COM pointer wrapper
│   ├── dr_wav.h              # Single-header WAV decoder
│   ├── dr_mp3.h              # Single-header MP3 decoder
│   ├── dr_flac.h             # Single-header FLAC decoder
│   └── stb_vorbis.c          # Single-file Ogg Vorbis decoder
├── res/
│   ├── app.rc                # Windows resource script embedding app icon
│   ├── resource.h            # Resource IDs
│   ├── player.ico            # Multi-resolution application icon
│   ├── player.webp           # Source icon asset
│   └── app.png               # Documentation screenshot
└── CMakeLists.txt            # CMake build configuration (llvm-mingw / Ninja)
```

### Building from Source

```powershell
# Configure (Release, Ninja, llvm-mingw)
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release

# Build executable
cmake --build build --config Release
```

The standalone executable is written to:
`build/Release/Audio Player.exe`
