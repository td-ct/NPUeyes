# NPUeyes

Native C++20-Anwendung für energieeffizientes Eye-Tracking und Mimik-Steuerung über die eingebaute Webcam auf Intel-Core-Ultra-Notebooks mit NPU. Blickrichtung und Gesichtsmimik werden mit OpenVINO verarbeitet; Maus und Hotkeys gehen per `SendInput` an Windows, z. B. zur Media-Player-Steuerung. Wie das Schwesterprojekt [OpenVINO Workbench](https://github.com/td-ct/OpenVINO) benötigt die Laufzeit kein Python.

## Funktionen

- Enabler-Menü für portable OpenVINO-Runtime, gepinnte Face-Modelle, VC Redistributable sowie NPU-/Grafiktreiber- und Windows-Update-Links
- HTTPS-Downloads mit Allowlist, Redirect-Prüfung, Größenkontrolle und SHA-256; Installer zusätzlich mit Authenticode-Herausgeberprüfung und ausdrücklicher Bestätigung
- Live-Vorschau mit Webcam, 478 Landmarks, Augen-/Mund-/Brauen-Konturen, Irisringen, Blickvektor, FPS, Konfidenz, Metriken und allen Mimik-Gesten
- Separater Vorschau-Modus ohne Maus- oder Hotkey-Aktionen; optional Live-Bild während der aktiven Steuerung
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

Der plattformunabhängige Kern (`core/`) ist mit 19 Testgruppen abgedeckt und läuft in der CI auf Ubuntu und Windows. Die Modellartefakte und ihre Graphsignaturen wurden geprüft und mit SHA-256 gepinnt; der tatsächliche C++-Engine-Adapter wurde mit OpenVINO 2026.3.1 auf CPU kompiliert und mit einem öffentlichen Testbild einschließlich annotierter Sichtprüfung ausgeführt. Die übrigen Windows-Module, die echten Enabler-Downloads, die Live-Anzeige und die NPU-Ausführung sind noch **nicht auf dem Zielnotebook validiert** – siehe [docs/VERIFICATION.md](docs/VERIFICATION.md). Modelle und Runtime werden nicht im Repository mitgeliefert, sondern auf ausdrückliche Bestätigung über den Enabler bereitgestellt. Die Zungen-Erkennung ist bewusst nicht Teil des Landmark-Modells und als Erweiterungspunkt vorgesehen.

## Schnellstart nach dem Windows-Build

```bat
NPUeyes.exe
```

Im Menü:

1. **E → 1** für das Gesamt-Setup und Download bestätigen. Nach einer Runtime-Installation oder einem System-Installer die Anwendung neu starten.
2. **V** für die Live-Vorschau ohne Aktionen. Hier werden Kamera, Tracking und Mimik ohne Kalibrierung sichtbar.
3. **K** für die 5-Punkt-Kalibrierung.
4. **P** für Steuerung mit Live-Bild oder **R** für Steuerung ohne Preview.

Alternativ über die CLI:

```bat
NPUeyes.exe --setup
NPUeyes.exe --check
NPUeyes.exe --preview
NPUeyes.exe --calibrate
NPUeyes.exe --run --show-preview
```

## Dokumentation

- [Windows-Build](docs/BUILD-WINDOWS.md)
- [Bedienung und Konfiguration](docs/USAGE.md)
- [Architektur](docs/ARCHITECTURE.md)
- [Modelle und Formate](docs/MODELS.md)
- [Quellen und Sicherheit](docs/SOURCES-AND-SECURITY.md)
- [Verifikation und bekannte Grenzen](docs/VERIFICATION.md)
