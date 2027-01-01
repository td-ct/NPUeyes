# Profil-Vorlagen

Die JSON-Dateien in diesem Ordner sind **Vorlagen** für eigene Profile:

- `default.json` – Mauszeiger folgt dem Blick (Augen), Mimik-Gesten auf
  Mausklicks und Medien-Tasten
- `youtube.json` – reine Hotkey-Steuerung ohne Mauszeiger (z. B. für
  Video-Portale)

Ein Profil wird über `config/active_profile.txt` aktiviert (oder im Hauptmenü
unter `[P] Profile und Belegungen`).

## Wichtig: Kalibrierung anpassen

Die Vorlagen enthalten **keine** gültige Kalibrierung für dein Setup. Die
Blick-Kalibrierung muss **mindestens** neu erstellt werden, wenn sich eines
der folgenden Merkmale ändert:

- **Kamera** (anderes Kameramodell)
- **Objektiv** (Brennweite / Bildwinkel)
- **Bildschirmgröße** und Auflösung
- **Betrachtungsabstand** (Abstand zur Kamera und zum Bildschirm)

Dafür im Hauptmenü `[C] Kalibrierung` wählen und dort `[N]` für eine neue
Kalibrierung drücken. Die Kalibrierung wird im aktiven Profil gespeichert.

**Hinweis zu persönlichen Daten:** Sobald du selbst kalibriert hast, enthält
die Profil-Datei deiner aktiven Kalibrierung personenbezogene, biometrisch
abgeleitete Werte. Diese Änderungen nicht ins Git-Repository committen (vgl.
`.gitignore`-Regel für `config/calibration.json`).
