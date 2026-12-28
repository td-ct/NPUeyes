# Architektur

## Module

```text
Win32-Konsole, Enabler-Menü, Kalibrierung und Live-Preview
        |
        v
Application-Orchestrierung (apps/win32/app.cpp)
        |
        +--> SetupManager --------> Abhängigkeitskatalog und Runtime-Zustand
        |       +--> WinHTTP -----> Allowlist, Redirects, Größe, SHA-256
        |       +--> tar/Installer -> portable Runtime, VC Redist (bestätigt)
        |       +--> Authenticode -> Herausgeberprüfung für Installer
        |
        +--> Media-Foundation-Kamera --> BGR24-Frames (gespiegelt)
        |
        +--> OpenVINO-Engine ----------> OMZ-Detektor + 478-Landmarks
        |       +--> statische Batch-Shape, NPU mit CPU-Fallback
        |       +--> RGB/BGR, quadratische ROIs, Presence-Logit
        |
        +--> portabler Kern (core/)
        |       +-- Mimik-Metriken und Gesten-Erkennung
        |       +-- Blickrichtung aus Iris-Offset
        |       +-- Kalibrierung, ROI-/Koordinatenmathematik
        |       +-- One-Euro-Filter und EMA
        |       +-- Gesten-State-Machine und Dwell-Bestaetigung
        |       +-- JSON, Hotkeys, Abhängigkeiten, SHA-256
        |
        +--> TrackingPreview --------> Webcam, Mesh, Iris, Blick, Mimik
        |
        +--> SendInput-Adapter --------> Maus und Hotkeys nur im Steuerungsmodus
```

## Plattformunabhängiger Kern

`core/` enthält keine Windows- oder OpenVINO-Aufrufe:

- Landmark-Konstanten und Geometrie (EAR, Iris-Offset, Brauenabstand) für das
  MediaPipe-Face-Mesh-Layout mit 478 Punkten
- skaleninvariante Mimik-Metriken und Schwellwert-Erkennung aller Gesten
- Blickrichtungsschätzung aus dem Iris-Offset beider Augen (einäugig bei Blinzeln)
- affine Kalibrierungsabbildung per Kleinste-Quadrate-Ausgleich inklusive
  Residuum-Bericht
- zentrierte und detektorbasierte quadratische ROIs sowie Umrechnung normierter
  und Crop-Pixel-Landmark-Koordinaten
- One-Euro-Filter und EMA
- entprellte Gesten-State-Machine und Dwell-Bestätigung mit injizierbaren
  Zeitstempeln
- JSON-Parser, Konfigurations- und Hotkey-Parsing mit Validierung
- Kalibrierungsprofil und persönliche Baselines
- Abhängigkeitskatalog, Quellen-Allowlist, Download-Validierung und SHA-256

Dadurch laufen Steuerungslogik, Geometrie und Enabler-Kataloge mit synthetischen
Daten unter Linux und Windows in der CI.

## Windows-Adapter

`apps/win32/` enthält:

- `camera.cpp`: Media-Foundation-Capture, RGB32 → BGR24 top-down und
  horizontale Spiegelung für die Selfie-Ansicht
- `engine.cpp`: OpenVINO-C++-Adapter mit statischer Batch-Shape, NCHW/NHWC,
  RGB/BGR, Multi-Output, Presence-Logit und Zero-Padding
- `setup.cpp`: Menüaktionen, Bestätigungen, Runtime-Zustand und Neustart-Schutz
- `downloader.cpp`: HTTPS mit bis zu fünf geprüften Redirects, temporärer
  `.part`-Datei, Größen-/SHA-256-Prüfung und atomarem Verschieben
- `runtime.cpp`: portable Runtime über `AddDllDirectory` und `LoadLibraryEx`;
  entgegengesetzte Debug-/Release-Verzeichnisse werden übersprungen
- `process.cpp` und `security.cpp`: Archiv-Extraktion, bestätigte Installer,
  offizielle Seiten und Authenticode-Herausgeberprüfung
- `overlay.cpp`: Fullscreen-Fadenkreuz und Fortschrittsbogen für Kalibrierung
- `preview.cpp`: doppelgepufferte GDI-Anzeige von Kamera, Landmarks, Konturen,
  Irisringen, Blickvektor, FPS, Konfidenz, Metriken und Gesten
- `input.cpp`: `SendInput` für Tastentaps, Mausklicks und Mauspositionen
- `app.cpp`: CLI, Haupt-/Enabler-Menü, Kalibrierung und Steuerungs-Loop

## Vorschau und Aktionen

`--preview` beziehungsweise Menü **V** arbeitet ohne Kalibrierungszwang und ohne
Maus-/Hotkey-Auslösung. `--run --show-preview` beziehungsweise Menü **P** zeigt
dasselbe Live-Bild während der aktiven Steuerung. `--run` beziehungsweise **R**
verzichtet auf die zusätzliche Bildkonvertierung und GDI-Ausgabe. Das Fenster
und Esc/Q beenden jeweils den aktuellen Loop.

## bewusstes Design: Geometrie statt zweitem Netz

Blickrichtung und Mimik werden aus denselben 478 Landmarks geometrisch
berechnet. Es gibt kein separates Gaze-Netz und keinen Emotions-Klassifikator.
Die gesamte Interpretation liegt in kleinem CPU-Code und ist über
`config/gestures.json` nachjustierbar.

Grenze: Kopfrotation wird nur implizit über die Kalibrierung kompensiert. Auch
die ROI wird mit dem OMZ-Detektor nicht über Augenpunkte gerollt. Große
Kopfbewegungen oder starke Schräglage verschlechtern daher die Genauigkeit.

## Erweiterungspunkt Zungen-Erkennung

Das 478-Punkte-Modell enthält keine Zungen-Landmarks. Eine Zungen-Erkennung
würde ein zusätzliches Segmentierungsmodell benötigen. Der Integrationspunkt
ist `Engine::infer`: Eine optionale Zungen-Maske könnte einen `tongue`-Metrik-
Block in `core/npe/mimic.hpp` speisen und anschließend wie andere Gesten über
`config/hotkeys.json` verknüpft werden. `tongue_*` erzeugt bis dahin absichtlich
einen Konfigurationsfehler.
