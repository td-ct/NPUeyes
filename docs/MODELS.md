# Modelle und Formate

NPUeyes wird ohne Modelle ausgeliefert. Zur Laufzeit werden zwei Modelle
benötigt (ein zweites ist optional), die als ONNX oder OpenVINO IR
vorliegen und über `config/models.json` eingebunden werden. Es ist kein
Python zur Laufzeit erforderlich; die Konvertierung nach OpenVINO IR bzw.
die INT8-Quantisierung ist ein einmaliger Vorbereitungsschritt.

## 1. Face-Landmark-Modell (Pflicht)

- **Aufgabe:** 478 Landmarks pro Gesicht inkl. Iris-Ringe (MediaPipe Face
  Mesh mit Iris-Refinement). Ein 468-Punkte-Modell **ohne** Iris wird vom
  Engine-Load absichtlich abgelehnt, weil die Blickrichtung auf den
  Iris-Zentren (Indices 468/473) beruht.
- **Eingabe:** ein Gesichtsausschnitt, 4D-Tensor, NCHW (`[1,3,H,W]`) oder
  NHWC (`[1,H,W,3]`); H/W werden aus dem kompilierten Modell gelesen
  (typisch 192×192). Die Normalisierung stellst du über `scale` und `shift`
  in `config/models.json` ein; für MediaPipe-Exporte ist
  `scale = 1/255 ≈ 0.00392156862745098`, `shift = 0` üblich – maßgeblich
  ist der konkrete Export.
- **Ausgabe:** 478 × 2 oder 478 × 3 Floatwerte (x, y [, z]) in auf den
  Ausschnitt normierten Koordinaten [0,1]. Die Engine skaliert zurück in
  Frame-Pixelkoordinaten.
- **Bezug:** MediaPipe Face Landmarker (mit Iris) als ONNX exportieren oder
  eine entsprechende ONNX-Community-Bereitstellung verwenden; danach mit
  OpenVINO (`ovc`/`mo`) nach IR konvertieren. Prüfe nach dem Export die
  Ausgabedimension (1434 oder 956 Werte) und die Normalisierung anhand eines
  Testbildes, bevor du kalibrierst.

## 2. Face-Detektor (optional, empfohlen)

- **Aufgabe:** Gesichtsausschnitt für das Landmark-Modell finden.
- **Eingabe:** komplettes Kamerabild, 4D-Tensor NCHW/NHWC; Normalisierung
  über `detectorScale`/`detectorShift`.
- **Ausgabe:** OMZ-Detektionslayout `[1,1,N,7]` mit Zeilen
  `(image_id, label, confidence, x_min, y_min, x_max, y_max)` in normierten
  Koordinaten. Danach richtet sich z. B. Intels
  `face-detection-0200` aus dem Open Model Zoo; Schwellwert über
  `confidence`, Ausschnittvergrößerung über `cropMargin`.
- Ohne Detektor nutzt die Engine einen zentrierten quadratischen
  Bildausschnitt maximaler Größe. Das funktioniert nur, wenn das Gesicht
  den Bildmittelpunkt weitgehend füllt.

## Quantisierung und NPU

- Die NPU führt INT8-quantisierte Modelle am effizientesten aus. Für das
  Landmark-Modell ist eine NNCF-Quantisierung (INT8, symmetrisch) mit einem
  repräsentativen Kalibrier-Datensatz (Gesichter, verschiedene
  Lichtverhältnisse) der empfohlene Weg; kontrolliere danach die
  Landmark-Genauigkeit, Regression reagiert empfindlicher auf Quantisierung
  als Klassifikation.
- FP32-Modelle funktionieren ebenfalls, laufen auf der NPU aber ggf. über
  einen langsameren Pfad oder werden vom Plugin auf die CPU zurückgefallen.
  `--check` und die Startmeldung („Landmark-Modell läuft auf: …“) zeigen das
  tatsächlich gewählte Gerät.
- Detector und Landmarks nutzen standardmäßig dasselbe Gerät
  (`device` in `models.json`); bei Fehlern fällt die Engine auf CPU zurück
  und meldet das im Klartext.

## Energie

Der Steuerungs-Loop verarbeitet nur, wenn die Kamera liefert; die NPU
übernimmt die Faltung des Landmark-Modells (und optional des Detektors),
alle Gesten- und Blickberechnungen sind wenige Mikrosekunden CPU-Code. Eine
Watt-Messung ist nicht Bestandteil dieses Projekts – für
Energievergleiche mit CPU-/GPU-Varianten siehe das Schwesterprojekt OpenVINO
Workbench (Benchmark-Methodik dort).
