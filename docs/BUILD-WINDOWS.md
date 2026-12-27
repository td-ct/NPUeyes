# Windows-Build

## Voraussetzungen

- Windows 10/11 x64 auf einem Intel-Core-Ultra-Notebook
- Visual Studio 2022 mit „Desktopentwicklung mit C++“ (MSVC, Windows SDK)
- CMake ≥ 3.21 und Ninja
- OpenVINO Runtime 2024.x oder neuer mit C++-Entwicklungspaketen
  (z. B. über das Schwesterprojekt OpenVINO Workbench oder das
  Intel-Archiv); die CMake-Variable `OpenVINO_DIR` muss auf das
  OpenVINO-CMake-Paket zeigen
- Für NPU-Ausführung: aktueller Intel-NPU-Treiber (Windows Update oder
  Intel-Treiberassistent)
- Webcam; die Modelle gemäß [MODELS.md](MODELS.md) nach `models/` legen

## Build der Windows-Anwendung

In der „x64 Native Tools Command Prompt for VS 2022“:

```bat
set OpenVINO_DIR=C:\pfad\zu\openvino\runtime\cmake
cmake --preset x64-release-full
cmake --build --preset x64-release-full
ctest --preset x64-release-full
```

Die Executable liegt unter `out/build/x64-release-full/NPUeyes.exe`; der
Build kopiert `config/` automatisch neben die Executable.

Alternativ ohne Presets:

```bat
cmake -S . -B build -G Ninja -DCMAKE_CXX_COMPILER=cl.exe ^
      -DNPE_WITH_OPENVINO=ON -DOpenVINO_DIR=%OpenVINO_DIR% -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

## Nur der portable Kern (ohne OpenVINO, auch unter Linux)

```bat
cmake --preset x64-release
cmake --build --preset x64-release
ctest --preset x64-release
```

bzw. unter Linux:

```sh
cmake -S . -B build -DNPE_WITH_OPENVINO=OFF -DNPE_BUILD_TESTS=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

`NPE_WITH_OPENVINO=OFF` baut ausschließlich `npe_core` und die Tests; die
Windows-Anwendung wird dann nicht erzeugt.
