# Third-Party- und Herkunftshinweise

- JSON-Parser, UTF-8-Texthelfer, SHA-256 sowie die Grundideen für
  Abhängigkeitskatalog, Download, Runtime-Laden, Archiv-/Installer-Prozesse und
  Authenticode-Prüfung wurden aus dem Schwesterprojekt `td-ct/OpenVINO`
  (OpenVINO Workbench) übernommen und für NPUeyes angepasst. Gleiches gilt für
  die Grundstruktur von CMake, Presets, CI und `.gitignore`.
- Die Landmark-Indexkonstanten in `core/include/npe/landmarks.hpp` folgen dem
  MediaPipe-Face-Mesh-Layout (478 Punkte mit Iris) aus
  [MediaPipe](https://github.com/google-ai-edge/mediapipe) (Apache License 2.0).
  MediaPipe selbst wird zur Laufzeit nicht verwendet.
- Das gepinnte Face-Landmarker-ONNX stammt aus
  [yakhyo/mediapipe-face-mesh-onnx](https://github.com/yakhyo/mediapipe-face-mesh-onnx)
  (Apache-2.0). Das Projekt dokumentiert die Übernahme der Google-MediaPipe-
  Gewichte und die ONNX-Exporte. Hash und Format stehen in `docs/MODELS.md`.
- Der Face-Detektor `face-detection-0200` stammt aus dem Intel
  [Open Model Zoo](https://github.com/openvinotoolkit/open_model_zoo). XML und
  BIN werden als separate, hashgepinnte Artefakte geladen.
- OpenVINO (Apache License 2.0) wird über dessen C++-API eingebunden. Runtime
  und Modelle sind nicht Bestandteil dieses Repositories, sondern optionale
  Enabler-Downloads von den dort dokumentierten Quellen.
- Es werden keine Modelle, Bilder oder sonstigen binären Assets im Repository
  mitgeliefert.
