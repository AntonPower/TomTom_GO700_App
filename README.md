# TomTom GO 700: Grundlage für eigene Programme

Eigene Programme auf dem TomTom GO 700 ausführen, einem älteren Navigationsgerät mit Linux. Dieses Repository enthält ein vollständiges Beispielprogramm, die ermittelten Schnittstellen der Hardware und einen Simulator zum Testen ohne Gerät. Das Beispiel ist ein Testprogramm für Display, Touch, Fernbedienung, Ton, Mikrofon, GPS, Akku, Bewegungssensor, Bluetooth, Speicher und Helligkeit. Es erscheint im TomTom-Menü als „Testprogramm“.

*English: A starting point for writing native programs for the TomTom GO 700 sat nav: a working hardware test app, the reverse-engineered device interfaces (display, touch, remote, sound, GPS, battery, motion sensor) and a small ARM simulator. It needs only clang and Python 3. Documentation is in German.*

![Menü, Ton, Mikrofon, GPS und System](docs/screenshots.png)

*Bilder aus dem Simulator, Version 6. Die Messwerte und die Position sind erfunden; die Mikrofonseite sieht inzwischen anders aus.*

## Das Gerät

| | |
|---|---|
| Prozessor | ARM920T (ARMv4T), ohne Fließkomma- und Divisionsbefehle |
| Arbeitsspeicher | 64 MB |
| System | Linux 2.6.13, alte ARM-ABI (`swi 0x900000 + Nummer`) |
| Bildschirm | 320 x 240, Touch |
| Getestet mit | Navigationssoftware 7.903 |

Andere Modelle und Softwarestände sind nicht getestet. Vor dem ersten Versuch am besten eine Sicherung des TomTom-Laufwerks anlegen. Die Benutzung erfolgt auf eigene Gefahr.

## Stand

Version 10, 22.12.2026. Am Gerät bestätigt sind Display, Touch, alle 10 Knöpfe, Ton, GPS und die Seite „System“. Version 10 unterscheidet sich von der am Gerät gelaufenen Version 9 nur darin, dass die 60-Sekunden-Grenze der Mikrofonseite erst nach Aufnahme, Speichern und Wiedergabe zählt; das ist im Simulator geprüft, am Gerät noch nicht.

**Mikrofon nicht bestätigt:** Aufnehmen und Speichern funktionieren, es kommt aber keine Stimme an. An Eingang 2 (dem Eingang, den auch die Navigation nutzt) hängt ein Mikrofon: Sein Rauschen fällt von 500 auf 50, wenn die Mikrofonspannung aus ist. Beim lauten Zählen blieb es reines Rauschen. Wahrscheinlich ist die Mikrofonkapsel defekt oder ihre Öffnung verschlossen. Bewiesen ist das nicht; ein externes Mikrofon oder ein zweites Gerät würde es klären.

## Aufspielen

TomTom per USB verbinden, dann im Terminal (macOS), im Ordner dieses Repositories:

    COPYFILE_DISABLE=1 cp -RXn tomtom/ /Volumes/TOMTOMGO700/

    diskutil eject /Volumes/TOMTOMGO700

Es kommen nur neue Dateien hinzu: `testapp/testapp`, `SDKRegistry/testapp.cap` und die leere Datei `nowatchdog`.
`-n` überschreibt nichts; für eine neuere Fassung vorher den Ordner `testapp` auf dem TomTom löschen.

## Benutzen

Kabel abziehen, TomTom starten, auf die Karte tippen, im Hauptmenü zur letzten Seite blättern und „Testprogramm“ wählen.

- **Display:** Rot, Grün, Blau, Weiß, Schwarz, Farbbalken, Verläufe, Gitter. Weiter per Tippen, per Knopf oder von allein nach 4 Sekunden.
- **Touch:** Alle 48 Felder berühren, sie werden grün. Das Fadenkreuz muss unter dem Finger liegen. Zurück: 3 Sekunden still halten oder einen Knopf der Fernbedienung drücken.
- **Tasten:** Jeden Knopf drücken, das passende Feld wird grün. Rechts stehen Name, Code und Anzahl.
- **Ton:** spielt drei Töne, tief bis hoch. Danach JA oder NEIN antippen.
- **Mikrofon:** nimmt etwa 20 Sekunden lang acht Abschnitte mit voller Verstärkung auf: 1 Eingang 2, 2 Eingang 2 ohne Mikrofonspannung, 3 Eingang 3, 4 Eingang 1, 5 Eingang 2 mit Schalter `0x5308`, 6 Eingang 1 ohne Mikrofonspannung, 7 Vorverstärker stumm, 8 Wandler digital stumm (muss 0 ergeben). Kommen in einem Abschnitt keine Daten, wird er übersprungen und im Protokoll vermerkt. Danach speichert es mit Prozentanzeige nach `testapp/aufnahme.wav` auf dem TomTom, je Abschnitt 1,5 Sekunden, stereo. Die Datei enthält die eigene Stimme und kann nach der Auswertung gelöscht werden.
- **GPS:** zeigt Satelliten mit Signalstärke, Uhrzeit (UTC) und Position. Am besten im Freien. Endet nach 15 Minuten ohne Eingabe.
- **System:** Akkumesswert und Ladezustand, Bewegungssensor (Gerät kippen), Bluetooth, freier Speicher. „Dimmen“ senkt die Helligkeit für 1,5 Sekunden.
- **Beenden:** führt zurück zur Navigation. Ohne Eingabe endet das Programm von allein (Unterseiten nach 20 s, Ton nach 30 s, Mikrofon, System und Menü nach 60 s), auch wenn Touch und Fernbedienung beide ausfallen.

Beim Beenden schreibt das Programm die Ergebnisse nach `testapp/ergebnis.txt` auf dem TomTom. Die Position steht nicht darin, nur ob eine gefunden wurde.

Fehlernummern bei Ton und Mikrofon: Tausender = Schritt (1 Start, 2 Wiedergabe, 3 Mikrofon öffnen, 4 Puffer, 5 Einblenden, 6 Aufnahme starten, 7 Position, 8 Datei anlegen, 9 Datei schreiben), Rest = Linux-Fehlernummer.

## Knopfcodes

Am Gerät abgeglichen (22.12.2026):

| Code | Knopf | Code | Knopf |
|---|---|---|---|
| 1 | Menütaste rechts | 6 | Menütaste links |
| 2 | Tastatur (Mitte unten) | 7 | Pfeil links |
| 3 | Pfeil hoch | 8 | Pfeil runter |
| 4 | Pfeil rechts | 9 | Lautstärke minus (links oben) |
| 5 | Lautstärke plus (rechts oben) | 10 | OK |

## Warum `nowatchdog`?

Während des Tests wird die Navigation angehalten, weil sie sonst Eingaben wegliest und ins Bild malt. Ihr Watchdog würde das Gerät dabei neu starten.
Das Navigationsprogramm fragt selbst nach der Datei `nowatchdog` und lässt den Watchdog dann aus. Solange sie da ist, startet das Gerät bei einem Absturz der Navigation nicht mehr von selbst neu; dann hilft die Reset-Taste.

## Entfernen

`testapp`, `SDKRegistry/testapp.cap` und `nowatchdog` vom TomTom löschen.

## Bauen und prüfen

`./build.sh` baut das Programm, `./test.sh` baut es und spielt es im Simulator durch. Nötig sind nur `clang` (unter macOS die Xcode-Befehlszeilenwerkzeuge) und `python3`. Entwickelt unter macOS. Ein ARM-Linker ist nicht nötig, das übernimmt `tools/link.py`.

## Schnittstellen für eigene Programme

Aus Kernel und Navigationsprogramm ermittelt. Mit (G) markierte sind am Gerät bestätigt. Umsetzung in `src/tomtom.c`.

| Bauteil | Gerät | Format |
|---|---|---|
| Display (G) | `/dev/fb` | hochkant 240x320, RGB565 |
| Touch (G) | `/dev/ts` | 8 Byte: s16 Druck, x, y, frei |
| Fernbedienung (G) | `/dev/remote` | 8 Byte: u32 Kennung, u8 Batterie, u8 Code, frei |
| Ton (G) | `/dev/dsp` | nur Ausgabe, 16 Bit stereo, 16000 Hz |
| Mikrofon (nur Rauschen) | `/dev/barc-snd` | ioctl `0x40145314` {Rate, Kanäle, 16, Größe in Abtastwerten, 2 = Aufnahme}, dann mmap; Position (`0x4004531a`) in Bytes |
| GPS (G) | `/var/run/gpspipe`, sonst `/dev/gpsdata` | NMEA-Zeilen |
| Akku (G) | `/dev/battery` | ioctl `0x80084203`, 8 Byte: u16 Messwert, u16 zweiter Wert, u8 Ladezustand |
| Bewegung (G) | `/dev/acc` | 28 Byte je Satz, Achsen ab Byte 4 |
| Helligkeit (G) | `/dev/pwm` | setzen `0x40045409` (0 bis 100), lesen `0x8004540b` |

Aufbau: `src/app.c` ist die Oberfläche ohne Systemaufrufe, `src/tomtom.c` der Gerätezugriff, `tools/armtest.c` der Simulator, `tests/` die Abläufe.

## Eintrag im TomTom-Menü

Eine Textdatei `SDKRegistry/<name>.cap` meldet ein Programm an. Das Laufwerk heißt auf dem Gerät `/mnt/sdcard`. Beispiel mit eigenem Symbol:

```
Version|100|
AppName|meinprogramm|
AppPath|/mnt/sdcard/meinprogramm/|
AppIconFile||
AppMainTitle|Mein Programm|
AppPort||
COMMAND|CMD|start|symbol.bmp|Mein Programm|
```

`AppName` ist der Name der Programmdatei im Ordner `AppPath`. Das Symbol liegt neben der `.cap`-Datei in `SDKRegistry`: BMP, unkomprimiert, 24 Bit, höchstens 90 x 60 Bildpunkte. Reines Rot (255, 0, 0) ist durchsichtig. Ohne Symbol zeigt das Menü ein Fragezeichen.

## Ein neues Programm darauf aufbauen

1. Diesen Ordner kopieren und umbenennen.
2. Die Oberfläche in `src/app.c` ändern: `app_draw` zeichnet, `app_touch` und `app_key` nehmen Eingaben an, `app_tick` läuft etwa alle 20 ms. Fließkommazahlen und Bibliotheken gibt es nicht.
3. Soll es neben dem Testprogramm stehen, den Namen `testapp` in `build.sh`, `test.sh`, `src/tomtom.c` (`BASE`), `tomtom/testapp/` und `tomtom/SDKRegistry/testapp.cap` ersetzen.
4. Abläufe in `tests/` anpassen, dann `./build.sh` und `./test.sh` ausführen und die Bilder in `build/bilder/` ansehen.

Beibehalten: Navigation anhalten und wieder starten, `nowatchdog`, die Zeitgrenze ohne Eingabe und den Alarm nach 20 Sekunden. Sie sorgen dafür, dass man immer zur Navigation zurückkommt.

## Beispiel

[DoomTom](https://github.com/AntonPower/DoomTom) ist auf dieser Grundlage entstanden: Doom für den TomTom GO 700.

TomTom ist eine Marke von TomTom. Dieses Projekt ist privat und steht mit dem Unternehmen in keiner Verbindung.
