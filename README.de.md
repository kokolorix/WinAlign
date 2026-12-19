<p align="center">
  <img src="WinAlign256.png" alt="WinAlign" width="96">
</p>

<h1 align="center">WinAlign</h1>

<p align="center">
  Richtet Fenster an einem Raster oder aneinander aus, mit Maus, Touch oder Tastatur.
</p>

<p align="center">
  <a href="README.md">English</a> · <b>Deutsch</b>
</p>

---

WinAlign ist eine native Win32-Anwendung in C++20, ohne Laufzeitabhängigkeiten
und ohne Installer: eine einzige EXE, die im Infobereich sitzt.

> **Stand:** WinAlign zeigt beim Bewegen von Fenstern Hilfslinien an und
> rastet sie beim Loslassen ein. Ein festes Raster ist noch nicht umgesetzt.

## Hilfslinien

Solange ein Fenster verschoben oder in der Größe geändert wird, zeichnet
WinAlign direkt dahinter auf den Desktop:

- **Abstände** zu den vier Rändern des Arbeitsbereichs in Pixeln, der jeweils
  kleinere pro Richtung mit gefüllter Beschriftung.
- **Position und Größe** am Fenster.
- **Ausrichtung** am Arbeitsbereich und an anderen sichtbaren Fenstern: gestrichelt, wenn eine Kante
  oder Mitte nahe ist, durchgezogen, wenn sie genau passt.

Fadenkreuz (Abstände, Position und Größe) und Kanten (Ausrichtung) lassen sich
unabhängig voneinander ein- und ausschalten. Die Linien einer ausgerichteten
Mitte sind Kanten, erscheinen aber nur, wenn beides an ist: über den ganzen
Bildschirm sehen sie selbst wie ein Fadenkreuz aus.

Normalerweise zählen nur die Fenster auf demselben Monitor. Mit **Edges across
all monitors** (Tray-Menü oder Einstellungen, `edges.acrossMonitors`) auch die
auf den anderen Monitoren: die Linie läuft dann über die Lücke zwischen den
Bildschirmen, und das Fenster rastet auch dort ein. Das Fadenkreuz bleibt auf
seinem Monitor.

Windows reiht die Monitore in Pixeln aneinander. Haben sie eine andere
Pixeldichte oder steht einer höher, als die Anzeigeeinstellungen meinen, ist so
eine Linie auf dem Tisch geknickt. **Calibrate monitors...** (Tray-Menü oder
Einstellungen) gleicht das aus: auf jedem anderen Monitor zuerst die orange
Mittellinie auf die blaue Mittellinie des Hauptmonitors ziehen (das verschiebt
alle drei), dann die obere oder untere orange Linie auf ihre blaue (die
äusseren spreizen sich um die Mitte), dann OK.
WinAlign speichert Massstab und Versatz pro Monitor in `edges.monitors` und
zeichnet jedes Stück einer Linie, und rastet ein, wo sie physisch weiterläuft.

## Eigene Hilfslinien

Neben den Kanten der Fenster und des Bildschirms lassen sich eigene,
feste Linien setzen, an denen sich Fenster ausrichten und einrasten wie an der
Kante eines anderen Fensters: jede Kante und die Mitte, beim Verschieben wie
beim Ziehen einer Kante. Solange ein Fenster bewegt wird, sind sie auf seinem
Monitor gepunktet (orange) zu sehen; passt eine, wird sie als Kante darüber
gezeichnet. Bei gleichem Abstand gewinnt der Arbeitsbereich, danach die eigenen
Linien, danach andere Fenster.

**Edit guide lines...** (Tray-Menü oder Einstellungen) legt eine dunkle,
durchscheinende Fläche über alle Monitore:

- Mit **Finger, Stift oder Maus**: dorthin tippen, wo die Linie hin soll, dann
  **+ Vertical** oder **+ Horizontal** (Schaltflächen unten rechts auf dem
  Hauptmonitor). Dort sind auch **Delete**, **Pixels/Percent**,
  **This monitor/All monitors** für die gewählte Linie und **Snap** zum Ein- und
  Ausschalten des Einrastens.
- **Doppelklick** oder **Doppeltippen** setzt eine senkrechte Linie, mit
  **Umschalt** eine waagrechte; **V** und **H** tun dasselbe an der Mausposition.
- **Ziehen** verschiebt eine Linie. Sie rastet dabei auf Mitte, Dritteln und
  Vierteln des Monitors, den Rändern des Arbeitsbereichs und den Kanten der
  Fenster dahinter ein; mit **Strg** frei.
- Vom Monitor **wegziehen**, **Delete**, **Rechtsklick** oder **Entf** entfernt sie.
- Die gewählte Linie: **Pfeiltasten** verschieben (mit Umschalt um 10),
  **P** wechselt zwischen Pixeln und Prozent des Monitors, **A** zwischen diesem
  und allen Monitoren, **Tab** wählt die nächste.
- **OK** oder **Enter** speichert, **Cancel** oder **Esc** verwirft.

Gespeichert wird in `guideLines.lines`, eine Zeile pro Linie, und von Hand
genauso bearbeitbar:

```jsonc
"guideLines": {
  "show": true,
  "lines": [
    { "x": 640, "monitor": "DEL41A8#5&2c7a6b2&0&UID4353" },  // nur auf diesem Monitor
    { "y": "50%" },                                          // auf jedem Monitor
  ],
},
```

`x` ist eine senkrechte, `y` eine waagrechte Linie, in Pixeln ab dem linken
bzw. oberen Rand des Monitors oder in Prozent seiner Breite bzw. Höhe. Ohne
`monitor` gilt die Linie auf jedem Monitor. Linien unter der Taskleiste zählen
nicht.

## Einrasten

Wird das Fenster an einer gestrichelten Linie losgelassen, also höchstens
8 Pixel (einstellbar mit `edges.tolerance`) daneben (bei 100 % Skalierung), setzt WinAlign es genau darauf. Beim
Verschieben bleibt die Größe gleich, bei einer Größenänderung rasten nur die
gezogenen Kanten ein. Eine gezogene Kante rastet auch auf der Mitte eines anderen
Fensters oder des Bildschirms ein, so lässt sich ein Fenster halb so groß machen
wie das darunterliegende.

Mit gedrückter **Strg-Taste** beim Loslassen bleibt das Fenster, wo es ist. Hat
Windows es am Bildschirmrand selbst angedockt oder maximiert, greift WinAlign
nicht ein.

## Programme mit Administratorrechten

Bei deren Fenstern funktionieren Hilfslinien und Einrasten nur, wenn auch
WinAlign als Administrator gestartet wurde. Windows meldet die Bewegungen sonst
nicht.

## Bedienung

- **Doppelklick auf das Tray-Icon:** Einstellungsfenster.
- **Rechtsklick:** Menü mit *Paused*, *Edges across all monitors*, *Calibrate monitors*, *Edit guide lines*, Einstellungen, Konfigurationsdatei, Backup, Log, *Check for updates* (*Update to ...*, sobald ein neueres Release da ist), About und Exit.
- **Paused** (oben im Tray-Menü, wie bei MinFlyout): keine Hilfslinien und kein Einrasten,
  bis der Eintrag nochmals angeklickt wird; Fensterbewegungen werden solange nicht
  beobachtet. Der Tooltip des Tray-Icons zeigt *Paused*. Jeder Start beginnt unpausiert.
- **`WinAlign.exe /settings`** (auch `-settings` oder `--settings`): öffnet das
  Einstellungsfenster. Läuft WinAlign schon, öffnet es die laufende Instanz.
- **Exit** gibt es auch unten links im Einstellungsfenster, unter den Seiten.

Es läuft immer nur eine Instanz.

## Konfiguration

`%APPDATA%\WinAlign\config.jsonc`, beim ersten Start mit Kommentaren angelegt.
Das Einstellungsfenster schreibt dort hinein und lässt Kommentare und Layout
stehen; von Hand gespeicherte Änderungen wirken sofort.

| Schlüssel     | Standard | Bedeutung                                                   |
|---------------|----------|-------------------------------------------------------------|
| `theme`       | `"system"` | `system`, `light` oder `dark`: Einstellungsfenster, Tray-Menü und Hilfslinien |
| `showGuides`  | `true`   | Fadenkreuz: Abstände, Position und Größe beim Verschieben   |
| `showAlignment` | `true` | Kanten: Ausrichtung am Arbeitsbereich und anderen Fenstern  |
| `crosshair.colorLight` / `colorDark` | `"#1C6FE8"` | Farbe des Fadenkreuzes im hellen / dunklen Theme |
| `crosshair.opacity` | `100` | Deckung des Fadenkreuzes in Prozent (10–100)                |
| `crosshair.style` | `"solid"` | Linienstil: `solid`, `dashed` oder `dotted`             |
| `crosshair.units` | `"px"` | Abstände, Position und Größe in `px` oder `percent` des Arbeitsbereichs |
| `labels.backgroundLight` / `backgroundDark` | `"#FFFFFF"` / `"#202020"` | Hintergrund der Wertekästchen im hellen / dunklen Theme |
| `labels.textLight` / `textDark` | `"auto"` | Schrift und Rand der Wertekästchen; `auto` = Linienfarbe |
| `edges.colorLight` / `colorDark` | `"#1C6FE8"` | Farbe der Kanten im hellen / dunklen Theme |
| `edges.opacity` | `100`  | Deckung der Kanten in Prozent (10–100)                      |
| `edges.style` | `"auto"` | `auto` (nah gestrichelt, genau durchgezogen), `solid`, `dashed`, `dotted` |
| `edges.tolerance` | `8`  | Ab diesem Abstand gilt eine Kante als ausgerichtet und rastet ein (Pixel bei 100 %, 0–50) |
| `edges.acrossMonitors` | `false` | Auch an Fenstern auf den anderen Monitoren ausrichten (auch im Tray-Menü) |
| `edges.monitors` | – | Massstab und Versatz pro Monitor, geschrieben von *Calibrate monitors...* |
| `guideLines.show` | `true` | Eigene Hilfslinien zeichnen, solange ein Fenster bewegt wird (ausgerichtet wird auch ohne) |
| `guideLines.colorLight` / `colorDark` | `"#F7630C"` | Farbe der eigenen Hilfslinien im hellen / dunklen Design |
| `guideLines.style` | `"dotted"` | `solid`, `dashed` oder `dotted`; die Deckkraft ist die der Kanten |
| `guideLines.lines` | `[]` | Die Linien, geschrieben von *Edit guide lines...* oder von Hand |
| `snap`        | `true`   | Beim Loslassen an nahen Kanten einrasten                    |
| `logToFile`   | `false`  | Log zusätzlich in eine Datei neben der Konfiguration        |
| `watchConfig` | `true`   | Konfiguration neu laden, sobald die Datei gespeichert wird  |
| `checkForUpdates` | `true` | Eine Minute nach dem Start und dann alle sechs Stunden bei GitHub nach einem neueren Release fragen |

### Konfiguration zwischen Rechnern

Jeder Rechner hat seine Konfiguration in `%APPDATA%`. Zwei Einträge im Tray-Menü
verbinden sie, und beide erscheinen **nur, wo sie funktionieren**. Das Einstellungsfenster
hat dieselben zwei unter *General → Backup*; dort stehen sie immer, ausgegraut und mit
Begründung, wo sie nicht funktionieren:

| Eintrag | Erscheint, wenn | Macht |
|---|---|---|
| *Back up configuration as `<COMPUTERNAME>`.config.jsonc* | `P:\Sachen\Settings` existiert | kopiert `config.jsonc` nach `P:\Sachen\Settings\WinAlign\<COMPUTERNAME>.config.jsonc` |
| *Compare with the backup in Beyond Compare* | der Ordner existiert **und** Beyond Compare 5 installiert ist | öffnet `P:\Sachen\Settings\WinAlign` gegen `%APPDATA%\WinAlign` |

Eine Datei pro Rechner, nach ihm benannt. Die Datei wird **kopiert**, nicht neu
geschrieben, damit die Kommentare erhalten bleiben. Ein vorhandenes Backup dieses Rechners
wird überschrieben.

Ob das Share erreichbar und Beyond Compare installiert ist, wird in einem Worker-Thread
ermittelt, beim Start und jedes Mal, nachdem das Menü geschlossen wurde; das Menü liest nur
das Ergebnis und wartet nie auf ein Netzlaufwerk. Ein während der Laufzeit verbundenes
Laufwerk erscheint beim nächsten Öffnen des Menüs. Beyond Compare wird im eigenen
Registry-Schlüssel, im Standard-Installationsordner und unter `App Paths\BCompare.exe`
gesucht; ein nur über letzteren gefundener Pfad zählt erst, wenn die Versionsressource 5 sagt.

`P:\Sachen\Settings` ist eine einzige Konstante oben in `SettingsBackup.h` – dasselbe
Share und dieselbe Ablage wie bei MinFlyout.

## Updates

WinAlign fragt GitHub eine Minute nach dem Start und danach alle sechs Stunden nach dem
[neuesten Release](https://github.com/kokolorix/WinAlign/releases/latest) (abschaltbar mit
`checkForUpdates` oder in den Einstellungen unter *General → Updates*). Ein Release ist neuer,
wenn die Version in seinem Tag (`Version1.0.0.46`) größer ist als die laufende. Es wird einmal mit
einer Sprechblase am Tray-Icon gemeldet, und der Eintrag im Tray-Menü heißt dann
*Update to 1.0.0.46...*. Installiert wird nur auf Anfrage.

*Check for updates...* (Tray-Menü oder *Check now* in den Einstellungen unter *General* oder *About*) öffnet den Update-Dialog
und prüft sofort. Dort:

- **Update and restart** lädt das ZIP des Releases für die laufende Plattform
  (`WinAlign.Version.<Version>.x64.zip` oder `...ARM64.zip`), prüft es gegen den SHA-256, den
  GitHub für das Asset veröffentlicht, und übernimmt alle Dateien aus seinem Plattform-Ordner:
  `WinAlign.exe`, `WinAlign.pdb` und `WinAlign.version.json`. Die EXE muss zum Marker passen
  (Größe, SHA-256, Linkzeit) und zum Prozessor des laufenden Builds. Jede Datei wird neben die
  laufende als `<Name>.new` geschrieben; die laufende wird in `<Name>.old` umbenannt, und die neue
  bekommt ihren Namen. Danach startet WinAlign die neue EXE und beendet sich; die neue wartet auf
  den alten Prozess und löscht die `.old`-Dateien.
- **Release page** öffnet das Release im Browser, für die Release Notes oder um das ZIP von Hand
  zu holen – etwa wenn WinAlign aus einem Ordner läuft, in den es nicht schreiben darf.

Ein Release braucht deshalb pro Plattform ein ZIP, dessen Name auf `.<Plattform>.zip` endet und
das einen gleichnamigen Ordner (`x64/`, `ARM64/`) mit den Dateien des Release-Builds enthält.

## Log

Das Log geht an die Debugger-Ausgabe, mit `logToFile` zusätzlich nach
`%APPDATA%\WinAlign\WinAlign.exe-Debug.log` (ab 8 MB umbenannt in
`...-Debug1.log`). Das Format ist dasselbe wie bei MinFlyout und ClipWatch –
zehn durch Tabs getrennte Spalten samt Callstack –, LogViewer öffnet es direkt.

## Bauen

`WinAlign.slnx` in Visual Studio 2026 öffnen (Toolset v145, „Desktopentwicklung
mit C++“), oder:

```
msbuild WinAlign.slnx -p:Configuration=Release -p:Platform=x64
```

Ein Release-Build schreibt zusätzlich `WinAlign.version.json` und kopiert nach
`P:\Sachen\SW\Tools\WinAlign\<Plattform>`, falls dieser Ordner existiert.

### Version

`Version.txt` enthält `major.minor.patch`. Der Pre-Build-Schritt
(`Tools\GenerateVersion.ps1`) ergänzt die Anzahl der Commits als viertes Feld
und schreibt Commit, Branch und Dirty-Status nach `Version.h` und
`Version.doxyfile`.

### Dokumentation

Das Projekt `Docs` bauen oder `doxygen WinAlign.dox` aufrufen; das Ergebnis ist
`WinAlign\html\index.html`. Doxygen und Graphviz müssen im PATH sein.

### Release

Das Projekt `Release` (in der Solution unter *Tools*, nie Teil eines normalen Builds)
veröffentlicht ein GitHub-Release:

1. In `release\ReleaseNotes.md` beschreiben, was neu ist (Markdown; `{version}` wird durch die
   Version ersetzt), committen und pushen.
2. `Release` bauen. Es baut WinAlign in Release für x64 und ARM64, packt beides in
   `WinAlign.Version.<Version>.<Plattform>.zip` (Ordner `<Plattform>\` mit `WinAlign.exe`,
   `WinAlign.pdb` und `WinAlign.version.json`, so wie der Updater es erwartet), legt das Tag
   `Version<Version>` auf den gebauten Commit und das Release `Version <Version>` mit den Notes
   als Text und den ZIPs als Assets an. Die ZIPs bleiben in `WinAlign\release`.

Es bricht mit einem Fehler ab bei nicht committeten Änderungen, bei einem noch nicht
gepushten Commit und bei einem schon vorhandenen Tag. Braucht die
[GitHub CLI](https://cli.github.com), angemeldet mit `gh auth login`.
`msbuild release\Release.vcxproj -p:ReleaseDraft=true` legt stattdessen einen Entwurf an,
den der Updater erst sieht, wenn er auf GitHub veröffentlicht ist.

### Icon

Das Icon wird in `WinAlign.gfie` gepflegt (Greenfish Icon Editor, jede Größe
mit eigenen Ebenen) und von dort als `WinAlign.ico` und PNG-Dateien
exportiert. `WinAlign.svg` ist nach dem 256er-Bild von Hand gezeichnet und
muss nach Änderungen am Icon separat angepasst werden.

## Lizenz

[MIT](LICENSE)
