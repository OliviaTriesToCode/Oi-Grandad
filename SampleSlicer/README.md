# Sample Slicer

A personal-use JUCE VST2 sample capture and editing tool for FL Studio on Windows.

## Build

Prerequisites:

- Windows 10/11
- Visual Studio 2022 with C++ workload
- CMake 3.22+
- The VST2 SDK headers

Configure and build:

```powershell
cmake -S SampleSlicer -B build -G "Visual Studio 17 2022" -A x64 `
  -DVST2_SDK_DIR=C:\VST2_SDK
cmake --build build --config Release --parallel
```

The result is a VST2 `.dll`. This project intentionally does not build VST3 or create an installer.

## MVP controls

- **R**: arm/disarm recording
- **C**: capture the last selected bar count
- **Space**: play/stop selection
- **S**: slice at the playhead/cursor
- **Delete**: delete selection
- **T**: trim to selection
- **F**: toggle fade-in/fade-out
- **V**: reverse selection
- **N**: normalize selection
- **Ctrl+E**: export selection
- **P**: pin the editor on top

Capture requires a host BPM and host PPQ-capable playhead. If the host has no BPM, 140 BPM is used.
