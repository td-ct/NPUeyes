# Architektur

## Module

```text
Win32-Konsole und Kalibrierungs-Overlay
        |
        v
Application-Orchestrierung (apps/win32/app.cpp)
        |
        +--> Media-Foundation-Kamera --> BGR24-Frames (gespiegelt)
        |
        +--> OpenVINO-Engine ----------> Face-Detektor (optional) + 478-Landmarks
        |                                 auf NPU, CPU-Fallback
        |
        +--> portabler Kern (core/)
        |       +-- Mimik-Metriken und Gesten-Erkennung
        |       +-- Blickrichtung aus Iris-Offset
        |       +-- Kalibrierung (affine Abbildung Blick -> Bildschirm)
        |       +-- One-Euro-Filter und EMA
        |       +-- Gesten-State-Machine und Dwell-Bestaetigung
        |       +-- JSON-Konfiguration und Hotkey-Mapping
        |
        +--> SendInput-Adapter --------> Maus und Hotkeys an Windows
```

## Plattformunabhängiger Kern

`core/` enthält keine Windows- oder OpenVINO-Aufrufe:

- Landmark-Konstanten und Geometrie (EAR, Iris-Offset, Brauenabstand) für das
  MediaPipe-Face-Mesh-Layout mit 478 Punkten
- skaleninvariante Mimik-Metriken und Schwellwert-Erkennung aller Gesten
- Blickrichtungsschätzung aus dem Iris-Offset beider Augen (einäugig bei Blinzeln)
- affine Kalibrierungsabbildung per Kleinste-Quadrate-Ausgleich inklusive
  Residuum-Bericht; löst 3x3-Lineargleichungen selbst (Gauss mit Pivotisierung)
- One-Euro-Filter und EMA
- entprellte Gesten-State-Machine und Dwell-Bestätigung mit injizierbaren
  Zeitstempeln (deterministisch testbar)
- JSON-Parser, Konfigurations- und Hotkey-Parsing mit Validierung
- Kalibrierungsprofil (Serialisierung der Mapping-Koeffizienten und der
  persönlichen Baselines)

Dadurch läuft die gesamte Steuerungslogik mit synthetischen Landmarks unter
Linux und Windows in der CI.

## Windows-Adapter

`apps/win32/` enthält:

- `camera.cpp`: Media-Foundation-Capture des Standard-Videogeräts, RGB32 →
  BGR24 top-down, horizontale Spiegelung (Selfie-Ansicht; Bild-links =
  anatomisch links der Person, darauf beruhen die Landmark-Konstanten)
- `engine.cpp`: OpenVINO-C++-Adapter; liest Ein-/Ausgabeformen aus den
  kompilierten Modellen (NCHW/NHWC), NPU mit CPU-Fallback
- `overlay.cpp`: randloses Topmost-Fullscreen-Fenster mit Fadenkreuz und
  Dwell-Fortschrittsbogen für die Kalibrierung; Esc bricht ab
- `input.cpp`: `SendInput` für Tastentaps (mit Modifikatoren), Mausklicks und
  absolute Mauspositionen
- `app.cpp`: CLI, Menü, Kalibrierungsablauf und Steuerungs-Loop

## bewusstes Design: Geometrie statt zweitem Netz

Blickrichtung und Mimik werden aus denselben 478 Landmarks geometrisch
berechnet. Es gibt kein separates Gaze-Netz und kein Emotions-Klassifikator:
Die NPU führt nur ein Modell (plus optional den Detektor) aus, die gesamte
Interpretation liegt in Few-Microsecond-CPU-Code. Das hält den Energiebedarf
niedrig und macht jede Geste über Schwellwerte in `config/gestures.json`
nachjustierbar.

Grenze: Die Kopfrotation wird nur implizit über die Kalibrierung kompensiert.
Große Kopfbewegungen nach der Kalibrierung verschlechtern die
Blickgenauigkeit; für den Zielanwendungsfall (5 grobe Zielregionen,
Dwell-Bestätigung) ist das akzeptabel, für pixelgenaue Zeiger nicht.

## Erweiterungspunkt Zungen-Erkennung

Das 478-Punkte-Modell enthält keine Zungen-Landmarks. Eine Zungen-Erkennung
(raus/links/rechts) würde ein zusätzliches Segmentierungsmodell auf der NPU
benötigen. Der vorgesehene Integrationspunkt ist `Engine::infer` in
`apps/win32/engine.cpp`: Ein optionales drittes Modell liefert eine
Zungen-Maske pro Frame; daraus würde ein `tongue`-Metrik-Block in
`core/npe/mimic.hpp` gespeist, der dann wie die anderen Gesten über
`config/hotkeys.json` verknüpfbar ist. Bis dahin liefert
`parseGestureName` für `tongue_*` absichtlich einen Konfigurationsfehler.
