# Quellen und Sicherheit

## Katalog und Allowlist

`config/dependencies.json` beschreibt Runtime, Modelle, Installer und manuelle
Treiber-links. `core/src/dependency_catalog.cpp` akzeptiert nur HTTPS-Ziele aus
einer expliziten Allowlist. Dazu gehören Intel/OpenVINO, Microsoft, das
Open-Model-Zoo-Repository und die dokumentiert eingebundene MediaPipe-ONNX-
Quelle von `yakhyo/mediapipe-face-mesh-onnx`.

Die MediaPipe-Quelle ist eine Community-Bereitstellung unter Apache-2.0, keine
Intel- oder Google-Downloadadresse. Ihre Herkunft und Lizenz sind in
`THIRD_PARTY_NOTICES.md` und `docs/MODELS.md` offengelegt. Die inhaltliche
Bindung erfolgt über Dateigröße und SHA-256, nicht über den Ruf des Hosts.

## Downloads und Redirects

- Maximal fünf Redirects; jedes Ziel wird erneut gegen die Allowlist geprüft.
- Absolute HTTPS-, protokollrelative und wurzelrelative Redirects werden
  unterstützt. Signierte Redirect-URLs werden nicht ausgegeben.
- Downloads werden zuerst als `.part` geschrieben.
- Dateigröße und SHA-256 müssen zum Katalog passen; erst danach ersetzt die
  Datei das Ziel atomar.
- Bei einem Fehler wird die temporäre Datei gelöscht.
- Portable Abhängigkeiten benötigen zwingend einen SHA-256-Eintrag.

## Bestätigung und Systemänderungen

Downloads und Installationen erfordern eine ausdrückliche `y`-/`j`-Bestätigung.
Der VC-Redistributable-Installer wird zusätzlich mit `runas` gestartet und
verlangt eine Administratorbestätigung durch Windows. Vor dem Start prüft
NPUeyes dessen Authenticode-Signatur und den erwarteten Herausgeber
`Microsoft Corporation`.

Treiber werden nicht still installiert. Das Menü öffnet stattdessen die
Intel-Treiberseite oder Windows Update. Nach einer Runtime-Installation oder
einem System-Installer blockiert NPUeyes weitere Inferenz bis zum Neustart.
Dadurch werden nicht versehentlich zwei OpenVINO-Runtimes in einem Prozess
verwendet.

## Portable Runtime

Das Intel-Archiv wird nach `../runtime/openvino_2026.3.1` entpackt. Beim nächsten
Start registriert NPUeyes dessen Verzeichnisse mit `AddDllDirectory` und lädt
`openvino.dll` beziehungsweise `openvinod.dll` explizit. Die entgegengesetzte
Debug-/Release-Konfiguration wird übersprungen. Ohne portable Runtime wird eine
vorhandene Systeminstallation verwendet.

## Lokale Daten

`models/`, `runtime/`, `downloads/` und Build-Verzeichnisse sind in `.gitignore`
aufgenommen. `config/calibration.json` enthält ein personenbezogenes, aus dem
Gesicht abgeleitetes Profil und wird ebenfalls nicht committed. Die Live-Vorschau
zeigt das Kamerabild nur lokal im eigenen Fenster; NPUeyes enthält keine
Upload-Funktion.
