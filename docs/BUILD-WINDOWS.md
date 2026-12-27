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

## Visual Studio 2022 und VS Code

### Visual Studio 2022

Setze `OpenVINO_DIR` vor dem Start als Umgebungsvariable und öffne den
Projektordner über **Datei > Öffnen > Ordner...**. VS 2022 verwendet
standardmäßig `CMakePresets.json`; wähle `x64-debug-full` oder
`x64-release-full` sowie das passende Build- und Test-Preset.

Alternativ enthält `CMakeSettings.json` dieselben vier Konfigurationen für
den klassischen CMake-Einstellungseditor. Dafür unter **Extras > Optionen >
CMake** die Option **Never use CMake Presets** auswählen und das Projekt neu
öffnen. Die Full-Konfigurationen übernehmen `OpenVINO_DIR` aus der Umgebung.

### Visual Studio Code

Installiere die empfohlenen Extensions **C/C++** und **CMake Tools** und
öffne den Projektordner. `OpenVINO_DIR` muss in der Umgebung des
VS-Code-Prozesses gesetzt sein. Die automatische Konfiguration beim Öffnen
und bei Änderungen ist bewusst deaktiviert.

Wähle in der CMake-Tools-Leiste für Configure, Build und Test jeweils das
Preset `x64-debug-full` (oder das entsprechende Release-Preset). Die
mitgelieferten Tasks unter **Terminal > Task ausführen...** verwenden
`x64-debug-full` direkt:

- **CMake: configure x64-debug-full**
- **CMake: build x64-debug-full** (auch als Standard-Build-Task)
- **CMake: test x64-debug-full** (auch als Standard-Test-Task)

CMake Tools stellt dabei die MSVC-Umgebung bereit. Die beiden
F5-Konfigurationen bauen vor dem Start und führen den Systemcheck
beziehungsweise das interaktive Menü aus. Ihr Arbeitsverzeichnis ist
`out/build/x64-debug-full`, damit die dorthin kopierte `config/` gefunden wird.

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
