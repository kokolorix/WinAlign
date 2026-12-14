# WinAlign

WinAlign soll Fenster an einem Raster oder aneinander ausrichten, mit Maus,
Touch oder Tastatur. Bisher zeigt es beim Bewegen eines Fensters Hilfslinien
und rastet es beim Loslassen ein; ein festes Raster ist noch nicht umgesetzt.

## Aufbau

| Baustein | Aufgabe |
|----------|---------|
| walign::AppController | Unsichtbares Steuerfenster: Tray-Icon, Menü, Konfiguration |
| walign::MoveWatcher   | WinEvent-Hook: meldet Beginn, Schritte und Ende einer Bewegung |
| GuideGeometry.h       | Berechnet Abstände, Ausrichtung und Einrastposition, ohne zu zeichnen |
| walign::GuideOverlay  | Zeichnet die Hilfslinien direkt hinter dem bewegten Fenster und rastet es ein |
| walign::ConfigStore   | Liest und schreibt `%%APPDATA%\WinAlign\config.jsonc` |
| walign::ConfigWatcher | Meldet gespeicherte Änderungen der Konfigurationsdatei |
| SettingsWindow.h      | Einstellungsfenster im Stil von Windows 11 (Direct2D) |
| AboutDialog.h         | Version, Commit und Bedienung |
| DarkMode.h            | Dunkles Tray-Menü |
| Log.h                 | `WRITE_DEBUG_LOG` und Verwandte |

Alle Ereignisse laufen als Nachrichten auf dem UI-Thread im Steuerfenster
zusammen. Eigene Threads haben nur der ConfigWatcher und der Log-Writer.

## Ablauf einer Änderung im Einstellungsfenster

1. Das Fenster schreibt genau diesen einen Wert in die Datei
   (walign::json::SetValue); Kommentare und Layout bleiben.
2. Es meldet `WM_WALIGN_SETTINGS` an das Steuerfenster, das neu lädt.
3. Die Meldung des ConfigWatcher dazu ist ein Echo und bleibt ohne Balloon.

## Versionierung

`Version.txt` enthält `major.minor.patch`. `Tools/GenerateVersion.ps1` erzeugt
daraus und aus git vor jedem Build `Version.h` und `Version.doxyfile`.
