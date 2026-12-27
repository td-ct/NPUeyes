# Verifikation und bekannte Grenzen

## Geprüft

- Der plattformunabhängige Kern baut warnungsfrei mit `-Wall -Wextra
  -Wpedantic` (GCC) bzw. `/W4 /permissive-` (MSVC) und ist durch 15
  Testgruppen in `tests/test_main.cpp` abgedeckt:
  - Mimik-Metriken und alle acht Gesten an synthetischen Landmarks mit
    exakt bekanntem Geometrie-Setup (neutrales Gesicht, Blinzeln, Mund auf,
    Lächeln, einseitiger Mundwinkel, Brauen, Schock-Kombination)
  - Blickrichtung: zentrierte/verschobene Iris, beidseitiges und
    einseitiges Blinzeln
  - Kalibrierung: exakte Wiedergewinnung einer bekannten affinen Abbildung,
    Residuen bei verrauschten Zielen, Abbruch bei zu wenigen Punkten und
    bei singulärer (kollinearer) Punktlage
  - One-Euro-Filter und EMA (Konvergenz, Reset)
  - Gesten-State-Machine: Aktivierungs-/Release-Zeiten, Cooldown,
    einmalige Auslösung
  - Dwell-Bestätigung: Fensteröffnung, Bestätigung per Blinzeln, Verfall,
    Radius-Verletzung, Reset bei ungültigem Blick
  - Konfigurations-Parsing inkl. Fehlerfälle (unbekannte Geste, ungültiger
    Button) und Profil-Serialisierungs-Roundtrip
- Die Tests liefen lokal unter Linux (GCC, Release) erfolgreich; die CI
  (`.github/workflows/core-tests.yml`) führt sie auf Ubuntu und Windows aus.

## Noch nicht verifiziert

- **Die Windows-Anwendung wurde in der Entwicklungsumgebung nicht
  kompiliert** (kein MSVC/Windows/OpenVINO dort). `apps/win32/` ist daher
  als unvalidiert zu behandeln, bis der erste Build auf dem Zielnotebook
  gelaufen ist. Bekannte Risikostellen: Media-Foundation-Aushandlung des
  RGB32-Formats je nach Kameratreiber, OpenVINO-Versionsunterschiede bei
  `get_versions`, Overlay-Fensterverhalten.
- **Die IDE-Konfigurationen wurden nicht in Visual Studio 2022 oder VS Code
  ausgeführt.** `CMakeSettings.json` und die Dateien unter `.vscode/` werden
  als JSON validiert und gegen die vorhandenen CMake-Presets geprüft; der
  erste IDE-Build bleibt auf dem Zielnotebook zu validieren.
- **Keine Messung mit echten Modellen und echter Kamera.** Die
  Landmark-Indizes folgen dem MediaPipe-Face-Mesh-Layout; die tatsächlich
  verwendete ONNX-Quelle muss darauf geprüft werden (Ausgabereihenfolge,
  Normalisierung, Koordinatenkonvention). Erst danach sind die
  Schwellwerte in `config/gestures.json` sinnvoll justierbar.
- **Keine Watt-Messung.** Die Energieeinsparung durch NPU-Nutzung ist
  plausibel, aber in diesem Projekt nicht vermessen.

## Bekannte Grenzen

- Blickgenauigkeit: für 5 grobe Zielregionen und Dwell-Bestätigung
  ausgelegt, nicht für pixelgenaue Zeiger. Große Kopfbewegungen nach der
  Kalibrierung verschlechtern die Abbildung (keine explizite
  Kopfposen-Kompensation).
- Mausabsolute Positionierung adressiert den primären Monitor; Multi-Monitor
  ist nicht normiert.
- Ein Gesicht pro Frame (der Detektor wählt das konfidenzstärkste).
- Zungen-Erkennung nicht enthalten (Erweiterungspunkt, siehe
  [ARCHITECTURE.md](ARCHITECTURE.md)).
- `config/calibration.json` enthält ein aus dem Gesicht abgeleitetes
  personenbezogenes Profil; die Datei ist in `.gitignore` aufgenommen und
  sollte nicht geteilt werden.
