# Modelle und Formate

NPUeyes liefert keine binären Modelle mit. Der Enabler (**Menü E**) lädt die unten gepinnten Artefakte nach ausdrücklicher Bestätigung herunter und prüft Größe sowie SHA-256. Die Pfade in `config/models.json` und `config/dependencies.json` zeigen relativ zum Konfigurationsverzeichnis standardmäßig nach `../models/`.

## 1. Face Landmarker mit 478 Punkten (Pflicht)

- **Artefakt:** `face-landmarks.onnx`, 4.864.717 Bytes
- **SHA-256:** `111795f8703cdeb6d0c68a9f3cc966a0f23f8786bb00f4577a11f461fc4276ac`
- **Quelle:** [yakhyo/mediapipe-face-mesh-onnx](https://github.com/yakhyo/mediapipe-face-mesh-onnx), Release-Tag `weights`, Apache-2.0; Modell und Gewichte stammen aus Google MediaPipe Face Landmarker
- **Eingabe:** dynamischer Batch, NCHW, 256×256, RGB, Float32 in [0,1]. NPUeyes formt den Batch vor dem Kompilieren auf 1 um und setzt `rgb: true`, `scale: 1/255`, `shift: 0`.
- **Ausgaben:** zuerst `landmarks` mit 478×(x,y,z), danach `score` als Face-Presence-Logit. Die Graphdimensionen können symbolisch sein; NPUeyes prüft die Tensorgrößen erst nach der Inferenz.
- **Koordinaten:** x/y in Crop-Pixeln der 256×256-Eingabe. `outputUnits: "inputPixels"` skaliert sie mit `cropSize / 256` zurück in Kamerakoordinaten. `confidence: 0.5` wendet Sigmoid auf den Presence-Logit an und verwirft schwache Treffer.
- **ROI:** quadratisch, lange Detektorboxseite × 1,5 (`cropMargin: 0.25`), bei Bildrändern mit Zero-Padding. Eine Roll-Korrektur über Detector-Augenpunkte ist mit dem OMZ-Detektor nicht verfügbar.

Ein 468-Punkte-Modell ohne Iris wird nach der Inferenz abgelehnt, weil die Blickrichtung die Iris-Zentren 468 und 473 benötigt.

## 2. OMZ Face Detection 0200 (empfohlen)

Der Enabler lädt zwei zusammengehörige Dateien:

| Datei | Bytes | SHA-256 |
|---|---:|---|
| `face-detection-0200.xml` | 185.187 | `d2ec6662d34de2fb751ce5efe8f60c48837d4515e9355fea819b6990aef18afa` |
| `face-detection-0200.bin` | 7.269.196 | `d06255d4371e501c8f012d41b37990857c1842b6e2ca380978a20267e9771929` |

- **Quelle:** Intel Open Model Zoo, `repositories/open_model_zoo/temp/face-detection-0200/FP32/`
- **Eingabe:** `[1,3,256,256]`, BGR, Float32; in der Konfiguration `rgb: false`, `scale: 1`, `shift: 0`
- **Ausgabe:** `[1,1,200,7]` mit Zeilen `(image_id, label, confidence, x_min, y_min, x_max, y_max)` in normierten Koordinaten
- **Auswahl:** konfidenzstärkstes Gesicht oberhalb `confidence: 0.5`

Ohne Detektor verwendet NPUeyes einen zentrierten quadratischen Bildausschnitt maximaler Größe. Das ist weniger robust und nur für mittig gut ausgeleuchtete Gesichter geeignet.

## Eigene Modelle

`config/models.json` unterstützt NCHW und NHWC, `scale`/`shift`, wählbare RGB-Reihenfolge, normierte oder Crop-Pixel-Ausgabekoordinaten sowie einen optionalen Presence-Logit. Eigene Modelle müssen zu diesen Schaltern und zur MediaPipe-Indexreihenfolge passen. Die gepinnten Artefakte in `config/dependencies.json` sollten nicht ohne neue Hash-Prüfung verändert werden.

## Runtime und NPU

Der Enabler kann das portable Intel-OpenVINO-Archiv aus `config/dependencies.json` nach `../runtime/` entpacken. Beim nächsten Start wird diese Runtime vor der Systemruntime geladen. Nach Runtime-Installation oder einem System-Installer erzwingt NPUeyes einen Neustart, bevor erneut inferiert wird.

Die gepinnten Modelle liegen als FP32 vor. Das ist **keine Zusicherung nativer INT8-NPU-Ausführung**. Je nach OpenVINO-/NPU-Plugin werden sie auf der NPU, mit plugininternem Fallback oder auf der CPU ausgeführt. Die Startmeldung und der Systemcheck zeigen das tatsächlich gewählte Gerät. Eine eigene NNCF-INT8-Quantisierung ist ein separater späterer Schritt und muss die Landmark-Genauigkeit erneut validieren.

## Energie und Vorschau

Im Steuerungs-Loop ohne Preview werden nur Kamera und Inferenz sowie kleiner CPU-Geometriecode ausgeführt. Die Live-Vorschau konvertiert zusätzlich jedes Bild nach BGRA und zeichnet es mit GDI; sie ist deshalb bewusst optional und für Diagnose/Kalibrierung gedacht. Eine Watt-Messung ist nicht Bestandteil dieses Projekts.
