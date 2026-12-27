# NPUeyes

Native C++20-Anwendung für energieeffizientes Eye-Tracking und Mimik-Steuerung über die eingebaute Webcam auf Intel-Core-Ultra-Notebooks mit NPU. Blickrichtung und Gesichtsmimik werden mit OpenVINO auf der NPU verarbeitet; Maus und Hotkeys gehen per `SendInput` an Windows, z. B. zur Media-Player-Steuerung. Wie das Schwesterprojekt [OpenVINO Workbench](https://github.com/td-ct/OpenVINO) benötigt die Laufzeit kein Python.

## Funktionen

- 5-Punkt-Kalibrierung (4 Bildschirmecken + Kreuz im Zentrum) mit Fullscreen-Overlay, Fehlerbericht pro Punkt und gespeichertem Kalibrierungsprofil
- Blickrichtungsschätzung aus der Iris-Position relativ zu den Augenwinkeln, geglättet mit One-Euro-Filter
- Dwell-Bestätigung: Blick ruht auf einem Punkt, Blinzeln innerhalb des Bestätigungsfensters löst einen Linksklick aus („schauen und bestätigen“)
- Mimik-Gesten aus 478 Face-Landmarks (inkl. Iris), skaleninvariant normalisiert:
  Blinzeln links/rechts, Mund auf, Lächeln, Mundwinkel links/rechts anziehen, Augenbrauen hoch, geschockt (Kombination aus Brauen, weiten Augen und offenem Mund)
- Entprellte Gesten-State-Machine (Aktivierungs-, Release- und Cooldown-Zeiten), damit normales Blinzeln und Sprechen keine Fehlalarme auslösen
- Frei konfigurierbares Mapping Gesten → Hotkeys/Mausaktionen in `config/hotkeys.json` (Tastentap inkl. Modifikatoren, Mausklick, Maus-Zielzone)
- Optionaler Mauszeiger-Folg-modus (`runtime.mouseFollowGaze`)
- NPU-Ausführung mit CPU-Fallback, Kamera-Capture über Media Foundation, deutschsprachige Konsole mit Menü und CLI

## Wichtiger Status

Der plattformunabhängige Kern (`core/`) ist mit 15 Testgruppen abgedeckt (Mimik-Geometrie, Gesten-Erkennung, Blickrichtung, Kalibrierungs-Mathematik, Filter, State-Machine, Dwell, Konfigurations-Parsing, Profil-Roundtrip) und läuft in der CI auf Ubuntu und Windows. Die Windows-Anwendung (`apps/win32/`) ist noch **nicht auf dem Zielnotebook kompiliert und validiert** – siehe [docs/VERIFICATION.md](docs/VERIFICATION.md). Die benötigten Modelle werden **nicht mitgeliefert**; ihre Bezugsquellen und erwarteten Ein-/Ausgabeformate stehen in [docs/MODELS.md](docs/MODELS.md). Die Zungen-Erkennung ist bewusst nicht Teil des Landesmark-Modells und als Erweiterungspunkt vorgesehen (siehe Architektur-Doku).

## Schnellstart nach dem Windows-Build

```bat
NPUeyes.exe --check
NPUeyes.exe --calibrate
NPUeyes.exe --run
```

Ohne Kommandozeilenargumente startet das interaktive Menü (`K` Kalibrierung, `R` Steuerung, `C` Systemcheck, `Q` Beenden). Vor dem ersten Lauf müssen die Modelle nach `models/` gelegt und in `config/models.json` eingetragen werden.

## Dokumentation

- [Windows-Build](docs/BUILD-WINDOWS.md)
- [Bedienung und Konfiguration](docs/USAGE.md)
- [Architektur](docs/ARCHITECTURE.md)
- [Modelle und Formate](docs/MODELS.md)
- [Verifikation und bekannte Grenzen](docs/VERIFICATION.md)
