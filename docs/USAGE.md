# Bedienung und Konfiguration

## Kommandozeile

```bat
NPUeyes.exe --check              Systemcheck: OpenVINO, Geräte, Kameras, Modelle, Konfiguration
NPUeyes.exe --calibrate          5-Punkt-Kalibrierung durchführen
NPUeyes.exe --run                Steuerungs-Loop (Esc oder Q beendet)
NPUeyes.exe                      interaktives Menü
NPUeyes.exe --config D:\npe      alternatives Konfigurationsverzeichnis
NPUeyes.exe --device CPU         OpenVINO-Gerät überschreiben (Standard: NPU)
NPUeyes.exe --width 640 --height 480 --fps 30   Kamera überschreiben
```

Empfohlene Reihenfolge nach der Installation: `--check`, Modelle nach
`models/` legen und `config/models.json` anpassen, `--calibrate`, `--run`.

## Kalibrierung

Die Kalibrierung zeigt nacheinander fünf Fadenkreuze im Fullscreen-Overlay:
vier Bildschirmecken (jeweils 5 % Rand) und ein Kreuz im Zentrum. Pro Punkt
gilt: Kreuz ansehen, Kopf ruhig halten, nach kurzer Einschwingzeit werden
1,5 s Blickproben gemittelt. Esc bricht ab. Anschließend berichtet das
Programm den Restfehler pro Punkt (normiert auf die Bildschirmgröße):

- unter ~0,05: sehr gut für die 5-Zonen-Steuerung
- 0,05–0,15: brauchbar, Dwell-Radius ggf. vergrößern
- über 0,15: wiederholen (Licht, Kameraabstand, Kopfhaltung)

Gespeichert wird `config/calibration.json` (Mapping-Koeffizienten plus
persönliche Baselines für offene Augen und neutrale Mundbreite). Die Datei
Die Datei ist ein lokal abgeleitetes biometrisches Profil und wird von git ignoriert.
Bei sichtbarer Verschlechterung (anderer Raum, andere Kamera) neu
kalibrieren.

## Gesten

| Geste | Erkennung | Standard-Hotkey |
|---|---|---|
| `blink_left` | EAR linkes Auge unter Schwellwert | `MEDIA_PLAY_PAUSE` |
| `blink_right` | EAR rechtes Auge unter Schwellwert | `MEDIA_NEXT_TRACK` |
| `mouth_open` | inneren Lippenabstand / Mundbreite | `VOLUME_MUTE` |
| `smile` | Mundwinkel gehoben **und** Mund verbreitert | `SPACE` |
| `mouth_corner_left` | einseitiges Anheben linker Mundwinkel | `VOLUME_DOWN` |
| `mouth_corner_right` | einseitiges Anheben rechter Mundwinkel | `VOLUME_UP` |
| `eyebrows_up` | beidseitiger Brauenabstand über Schwellwert | `MEDIA_PREV_TRACK` |
| `shock` | Kombination: Brauen hoch + Augen weit + Mund auf | `MEDIA_STOP` |

„Links/rechts“ bezieht sich auf die anatomische Seite der Person (durch die
gespiegelte Selfie-Ansicht entspricht das der Bildseite). Die Zungen-Gesten
sind nicht enthalten (siehe [ARCHITECTURE.md](ARCHITECTURE.md)).

Damit normales Blinzeln und Sprechen keine Hotkeys auslösen, muss jede Geste
`activateMs` lang gehalten werden, erst nach `releaseMs` wieder scharf
schalten und unterliegt einer `cooldownMs`-Sperre. Alle Zeiten stehen in
`config/gestures.json`.

## Dwell-Bestätigung („schauen und bestätigen“)

Unabhängig von den Hotkeys: Ruht der geglättete Blickpunkt `dwellMs`
innerhalb eines Radius `dwellRadius` (normierte Bildschirmkoordinaten),
öffnet sich ein Bestätigungsfenster von `confirmWindowMs`. Ein Blinzeln
(beider Seiten) darin löst einen **Linksklick** aus. Ohne Blinzeln verfällt
das Fenster lautlos. Damit lassen sich große UI-Ziele ohne Maus bestimmen.

## Mauszeiger folgen (optional)

`runtime.mouseFollowGaze` in `config/gestures.json` auf `true` setzen: Der
geglättete Blickpunkt bewegt dann kontinuierlich den Mauszeiger (absolute
Position, primärer Monitor). Standard ist `false`, weil dauerhafte
Mausbewegung bei Media-Player-Steuerung meist stört; für reine
Blickzeiger-Nutzung einschalten und mit den One-Euro-Parametern in
`app.cpp` (derzeit `OneEuroFilter(1.0, 0.03, 1.0)`) experimentieren.

## config/hotkeys.json

```json
{
  "bindings": [
    { "gesture": "blink_left",
      "on_activate": { "type": "key_tap", "keys": ["CTRL", "LEFT"] },
      "on_deactivate": { "type": "none" } }
  ]
}
```

Aktionstypen:

- `key_tap`: `keys` ist eine Liste; alle Einträge außer dem letzten werden
  als Modifikatoren gehalten, der letzte getippt. Beispiel:
  `["MEDIA_PLAY_PAUSE"]`, `["ALT", "F4"]`, `["CTRL", "LEFT"]`.
- `mouse_click`: `button` ist `left`, `right` oder `middle`.
- `mouse_move_zone`: `zone` mit `x`/`y` in [0,1] springt die Maus auf eine
  normierte Bildschirmposition.
- `none`: keine Aktion (z. B. für `on_deactivate`).

Jede Bindung akzeptiert optional `"enabled": false`. Unbekannte Gesten,
Aktionstypen, Tasten oder Buttons führen beim Start zu einer Fehlermeldung
statt zu stillen Fehlfunktionen.

Unterstützte Tastennamen: `A`–`Z`, `0`–`9`, `F1`–`F24`, `SPACE`, `ENTER`,
`ESC`/`ESCAPE`, `TAB`, `BACKSPACE`, `DELETE`, `INSERT`, `HOME`, `END`,
`PAGEUP`, `PAGEDOWN`, `LEFT`, `RIGHT`, `UP`, `DOWN`, `CTRL`/`CONTROL`,
`SHIFT`, `ALT`, `WIN`/`LWIN`/`RWIN`, `MEDIA_PLAY_PAUSE`,
`MEDIA_NEXT_TRACK`, `MEDIA_PREV_TRACK`, `MEDIA_STOP`, `VOLUME_UP`,
`VOLUME_DOWN`, `VOLUME_MUTE`/`MUTE`, `PRINTSCREEN` (Groß-/Kleinschreibung
ist egal).

## config/gestures.json

- `thresholds`: Schwellwerte auf den normierten Metriken. `baselineEar` und
  `neutralMouthWidth` werden durch die Kalibrierung überschrieben; die Werte
  hier sind Startwerte. `blinkEarRatio` ist relativ zur persönlichen
  Open-Eye-Basis (0,65 = Auge gilt unter 65 % der offenen EAR als zu).
- `timing`: `activateMs`, `releaseMs`, `cooldownMs`, `dwellMs`,
  `confirmWindowMs`, `dwellRadius`.
- `runtime`: `mouseFollowGaze`.

## config/models.json

Pfadangaben sind relativ zum Konfigurationsverzeichnis. `faceLandmarks` ist
Pflicht, `faceDetection` optional (ohne Detektor wird ein zentrierter
quadratischer Bildausschnitt verwendet – deutlich weniger robust). Details
zu Formaten und Normalisierung: [MODELS.md](MODELS.md).

## Problemlösung

- **„Kein gültiger Blick für Kalibrierpunkt“**: Gesicht zu klein/dunkel,
  Landmark-Modell läuft auf dem falschen Ausschnitt → Detektor einsetzen,
  Licht verbessern, `scale`/`shift` in `models.json` prüfen.
- **Fehlalarme beim Sprechen**: `mouthOpenRatio` erhöhen oder
  `activateMs`/`cooldownMs` vergrößern.
- **Blinzeln wird nicht erkannt**: `blinkEarRatio` Richtung 0,8 erhöhen
  (empfindlicher) oder Kalibrierung wiederholen (Baseline zu hoch).
- **NPU nicht verfügbar**: `--check` zeigt die Geräte; Treiber prüfen, notfalls
  `--device CPU` (deutlich höherer Energiebedarf).
