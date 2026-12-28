# Verifikation und bekannte Grenzen

## Geprüft

### Portabler Kern

- Der Kern baut unter GCC mit `-Wall -Wextra -Wpedantic` warnungsfrei.
- **19 Testgruppen** in `tests/test_main.cpp` bestehen lokal unter Linux; die CI
  führt sie auf Ubuntu und Windows aus. Abgedeckt sind:
  - Mimik-Metriken und alle acht Gesten an synthetischen Landmarks
  - Blickrichtung bei zentrierter/verschobener Iris und ein-/beidseitigem Blinzeln
  - Kalibrierung inklusive exakter affiner Rückgewinnung, Residuen und Singularität
  - One-Euro-Filter, EMA, Gesten-State-Machine und Dwell-Bestätigung
  - Konfigurations-Parsing, Profil-Roundtrip und Fehlerfälle
  - zentrierte/detektorbasierte ROIs und Crop-Pixel-Skalierung
  - SHA-256, Abhängigkeitskatalog, Quellen-Allowlist und Download-Validierung
- `CMakeSettings.json`, `CMakePresets.json` und `.vscode/*.json` wurden als JSON
  sowie auf Preset-Namen, vererbte Werte, Task-Abhängigkeiten und Launch-Tasks
  geprüft. `cmake --list-presets` und `git diff --check` waren erfolgreich.

### Modellartefakte und echte OpenVINO-Inferenz

- Die drei gepinnten Modelldateien wurden während der Entwicklung heruntergeladen;
  ihre Größe und SHA-256-Werte stimmen mit `config/dependencies.json` überein.
- Die ONNX-Graphsignatur wurde direkt aus der Datei gelesen: NCHW-Eingabe mit
  dynamischem Batch und 256×256, Ausgaben `landmarks` und `score`, ONNX-Opset 17.
  Die OMZ-XML bestätigt `[1,3,256,256]` und `[1,1,200,7]`.
- Mit **OpenVINO 2026.3.1** wurde nach dem Reshape auf Batch 1 eine statische
  Ausgabeform `[1,478,3]` beziehungsweise `[1,1]` bestätigt.
- Der tatsächliche Adapter `apps/win32/engine.cpp` wurde mit GCC 14 im C++20-Modus
  gegen die OpenVINO-C++-Header kompiliert, gelinkt und auf CPU ausgeführt. Dabei
  wurden zwei C++-API-Fehler gefunden und vor dem erfolgreichen Lauf korrigiert.
- Mit dem öffentlichen Testbild `man_smiling.jpg` (1400×2100) aus der Modellquelle:
  - OMZ-Detektor-Confidence etwa **0,99996**
  - C++-Engine `faceFound = true`, Presence etwa **0,99999785**
  - 478×3 Landmark-Werte und ein Presence-Logit
  - annotierte C++- und Python-Ergebnisse wurden visuell geprüft; Iris und
    Gesichtskonturen liegen plausibel ohne starke systematische Fehlausrichtung
  - C++ gegen den unabhängigen Python-Lauf: mittlere Koordinatendifferenz etwa
    **3,18 px**, Maximum etwa **8,80 px** auf dem 1400×2100-Bild. Die Differenz
    kommt aus Detektor-/Resize-/Interpolationsunterschieden und ist für dieses
    große Bild kein Hinweis auf eine systematisch falsche Koordinatenabbildung.

## Noch nicht verifiziert

- **MSVC und die übrigen Win32-Dateien:** `engine.cpp` wurde unter Linux kompiliert;
  `app.cpp`, `setup.cpp`, `downloader.cpp`, `preview.cpp`, `process.cpp`,
  `runtime.cpp`, `security.cpp`, Kamera und Overlay wurden nicht mit MSVC oder
  unter Windows kompiliert. Der erste Windows-Build bleibt auf dem Notebook zu
  validieren.
- **Enabler-End-to-End:** Die Modelldateien wurden für die Prüfung mit `curl`
  geladen, nicht durch den neuen WinHTTP-Adapter. Redirects, `.part`-Handling,
  portable DLL-Registrierung, Archiv-Extraktion, Authenticode und Installer wurden
  nicht end-to-end ausgeführt. Runtime- und VC-Redist-Katalogeinträge stammen aus
  dem Schwesterprojekt und wurden hier nicht erneut vollständig heruntergeladen.
- **Live-Fenster und echten Webcam-/NPU-Betrieb:** GDI-Darstellung,
  Media-Foundation-Capture, Kalibrierung mit echter Kamera, Hotkeys, NPU-Ausführung
  und das Zusammenspiel der Menüs wurden nicht auf dem Zielnotebook getestet.
- **IDE-Konfigurationen:** VS 2022 und VS Code wurden nicht gestartet.
- **INT8 und Energie:** Die gepinnten Modelle sind FP32. Native INT8-NPU-Ausführung,
  erreichbare TOPS und Watt-Einsparung wurden nicht gemessen.

## Bekannte Grenzen

- Blickgenauigkeit ist für grobe Zielregionen und Dwell-Bestätigung ausgelegt,
  nicht für pixelgenaue Zeiger. Kopfbewegung und Schräglage verschlechtern die
  Abbildung; die OMZ-ROI wird nicht über Detector-Augenpunkte gerollt.
- Mausabsolute Positionierung adressiert den primären Monitor; Multi-Monitor ist
  nicht normiert.
- Ein Gesicht pro Frame (der Detektor wählt das konfidenzstärkste).
- Die Live-Vorschau erzeugt zusätzliche BGRA-Konvertierung und GDI-Last und ist
  deshalb optional.
- Zungen-Erkennung ist nicht enthalten (Erweiterungspunkt, siehe
  [ARCHITECTURE.md](ARCHITECTURE.md)).
- `config/calibration.json` enthält ein personenbezogenes, aus dem Gesicht
  abgeleitetes Profil und sollte nicht geteilt werden.
