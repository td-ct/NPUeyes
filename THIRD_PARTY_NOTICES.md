# Third-Party- und Herkunftshinweise

- Der JSON-Parser (`core/src/json.cpp`, `core/include/npe/json.hpp`) und die
  UTF-8-Texthelfer (`apps/win32/text.cpp`) wurden aus dem Schwesterprojekt
  `td-ct/OpenVINO` (OpenVINO Workbench) übernommen und auf den
  `npe`-Namespace umgestellt. Gleiches gilt für die Grundstruktur von
  CMake, Presets, CI und `.gitignore`.
- Die Landmark-Indexkonstanten in `core/include/npe/landmarks.hpp` folgen
  dem MediaPipe-Face-Mesh-Layout (478 Punkte mit Iris) aus
  [MediaPipe](https://github.com/google-ai-edge/mediapipe) (Apache License
  2.0). MediaPipe selbst wird zur Laufzeit nicht verwendet.
- OpenVINO (Apache License 2.0) wird über dessen C++-API eingebunden; die
  Runtime ist nicht Bestandteil dieses Repositories.
- Es werden keine Modelle, Bilder oder sonstigen binären Assets
  mitgeliefert; siehe [docs/MODELS.md](MODELS.md).
