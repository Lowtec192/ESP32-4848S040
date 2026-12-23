# Wandpanel

Eigene Firmware für das **GUITION ESP32-4848S040** (4"-Touchpanel, 480 × 480, 86er-Dose). Die Oberfläche läuft mit LVGL 9, die Seiten entstehen im Designer der Web-Oberfläche. ioBroker wird über einen eigenen Adapter per WebSocket angebunden.

Stand: **0.4.0 (Alpha)**, läuft auf dem Panel.

## Geräte

| Gerät | Display | Build-Ziel | Firmware-Datei |
|---|---|---|---|
| GUITION ESP32-4848S040 | 480 × 480 | `wandpanel` (Vorgabe) | `Wandpanel-x.y.z.bin` |
| BigTreeTech Panda Touch | 800 × 480 | `pandatouch` | `PandaTouch-x.y.z.bin` |

Pins, Timings und Ausstattung stehen in `Wandpanel/Board4848S040.h` und `Wandpanel/BoardPandaTouch.h`. In der Arduino IDE wird das Panda Touch über `#define BOARD_PANDA_TOUCH` in `config.h` gewählt. Jede Firmware trägt eine Gerätekennung; ein Abbild für das falsche Gerät lehnt das Panel beim Update ab.

Das Panda Touch hat keine Relais, keinen SD-Steckplatz und keinen Anschluss für einen Summer, Sicherung, Verläufe und Diashow laufen dort über den [ioBroker-Adapter](#speicher-in-iobroker). Drehen geht nur um 180°.

Der passende ioBroker-Adapter liegt in [Lowtec192/ioBroker.esp32-4848s040](https://github.com/Lowtec192/ioBroker.esp32-4848s040). Fertige Firmware-Dateien gibt es unter [Releases](https://github.com/Lowtec192/ESP32-4848S040/releases).

## Funktionen

- Kachel-Seiten im Raster (2–6 Spalten/Zeilen, Panda Touch bis 8 Spalten), Wechsel per Wischen in der richtigen Richtung
- Kacheltypen: **Wert**, **Schalter**, **Taster** (mit Rückmeldung), **Szene** (mehrere Datenpunkte auf einmal), **Seite öffnen** (springt direkt auf eine andere Seite, auch im Schnellmenü), **Schieberegler/Dimmer**, **Rollladen** (Auf/Stopp/Ab, Position), **Farbe/Farbtemperatur** (Farbwahl-Fenster), **Thermostat** (Ist/Soll mit − / +, optional Ein/Aus und Betriebsart im Fenster), **Verlauf** (Diagramm mit bis zu 5 Linien, im Panel aufgezeichnet), **Farbkreis** (Farbe direkt auf der Kachel wählen, optional mit Helligkeit und Ein/Aus; kleine Kacheln öffnen ein Fenster mit großem Kreis und Farbvorlagen), **Uhr**, **Text**
- Je Kachel: Schriftgröße für Beschriftung und Wert, Hintergrundfarbe, Rückfrage vor dem Auslösen, zweite Aktion bei langem Drücken
- Helles oder dunkles Design, Akzentfarbe, Hintergrundbild mit halbtransparenten Kacheln
- 126 Material-Design-Icons plus eigene Icons (PNG/SVG hochladen), Schrift Source Sans 3 mit Umlauten
- **Startanimation**: Matrix-Regen, der den Panelnamen bildet und dann die Oberfläche freispült, Icon mit Fortschrittsring, eigenes Bild oder aus; Antippen überspringt sie, nach einem Absturz entfällt sie
- Bildschirmschoner: abdunkeln oder große Uhr mit Datum und einem Wert (z. B. Außentemperatur); erste Berührung weckt nur auf
- Optionaler Summer an einem freien GPIO für einen Klickton
- **Schnellmenü** über die Kopfzeile (nach unten ziehen oder antippen): Helligkeit, Putzmodus (30 s Touch-Sperre), Bildschirm aus, Status (WLAN, IP, Adapter, Firmware), Hinweis auf neue Firmware mit Installieren-Knopf, bis zu 4 eigene Kacheln, WLAN-Wechsel mit Bildschirmtastatur
- **SD-Karte** (FAT32/exFAT) mit **Dateibrowser** im Web-UI für Karte und internen Speicher: hochladen (auch per Drag & Drop), herunterladen, umbenennen, löschen, Ordner anlegen, Vorschau für Bilder und Textdateien
- **Sicherung** auf der SD-Karte (automatisch nach Änderungen und von Hand), Zurückspielen mit Auswahl; ein neues Panel bietet beim ersten Start an, die Sicherung zu übernehmen (Klonen)
- **Speicher in ioBroker** (Adapter ab 0.5.0): Sicherung, Verläufe bis über ein Jahr, Diashow, Ereignisprotokoll und Firmware-Updates ohne SD-Karte, siehe [unten](#speicher-in-iobroker)
- **Update von der SD-Karte** ohne Internet, Hinweis im Schnellmenü
- **wifi.txt** im Hauptordner der Karte richtet das WLAN ohne Einrichtungsmodus ein; auf Wunsch liegt sie auch im internen Speicher und bringt das Panel nach dem Neuaufspielen der factory-Datei von selbst wieder ins WLAN
- **Diashow** als Bildschirmschoner (JPEG aus `/wandpanel/diashow` auf der Karte oder Bilder aus ioBroker, optional mit Uhr und Wert)
- Verlaufsdiagramme bis 30 Tage mit bis zu 5 Linien je Kachel (Legende mit aktuellen Werten, optional eine eigene rechte Skala), mit SD-Karte zusätzlich fein (alle 5 Minuten, 30 Tage) bzw. über den ioBroker-Adapter bis zu einem Jahr, auch über Neustarts hinweg; Antippen öffnet ein großes Diagramm mit Zeitraum-Wahl, Min/Max/Ø und Wert je Punkt, zwei Finger auseinander/zusammen zoomen
- **Datenpunkt-Auswahl** im Designer: durchsucht den ioBroker-Objektbaum über den Adapter (ab Adapter 0.2.0)
- **Patsch-Geste**: flache Hand aufs Display löst eine einstellbare Aktion aus und wird an ioBroker gemeldet; Touch-Test im Web-UI zeigt live, was der Touch-Chip meldet
- **Matrix-Regen** („digitaler Regen“) über den ganzen Bildschirm in voller Farbe, mit halbbreiten Katakana wie im Film, Leuchten am Tropfenkopf und optionalem Text, der sich beim Durchregnen aufbaut; läuft synchron mit Bedienteil, Statusdisplays und ioBroker-Adapter (UDP, [docs/matrix-sync.md](docs/matrix-sync.md)). Start im Schnellmenü, in der Übersicht des Web-UI oder als Bildschirmschoner (nur hier oder auf allen Geräten); eine Berührung beendet ihn am Panel. Zeichengröße einstellbar (16 × 20, 12 × 15, 10 × 12). Bildschirmschoner **„Uhr aus Matrix-Zeichen“**: die Uhrzeit entsteht aus dem Zeichenfeld, der Regen fällt in der Ziffernform, Datum und Wert stehen klar darunter
- **Ereignisprotokoll** (Start, WLAN, Adapter, Bedienungen, Updates, Sicherungen) im Web-UI und auf der Karte
- Eigenes Hintergrundbild je Seite
- Beleuchtung mit gleichmäßiger Kennlinie, weichem Überblenden und Abgleich des nutzbaren Bereichs (PWM-Frequenz, Unter-/Obergrenze) unter **Einstellungen → Anzeige**
- Optionale PIN (bis 8 Ziffern) für WLAN-Wechsel und Update am Panel; ein neues WLAN wird erst getestet und bei Fehlschlag nach 20 s auf das alte zurückgestellt
- **Farben je Kachel** für Hintergrund, Schrift und Icon, das Icon bei „aus“ getrennt einstellbar
- **Alarmanlage** scharf und unscharf schalten: Kachel mit Rückmeldung, Countdown, offenen Meldern und Störung, eigene PIN mit Sperre nach Fehlversuchen; bei Alarm wacht das Panel auf und zeigt die Kachel
- **Bilder** aus ioBroker-Datenpunkten (Adresse, Datei oder `data:`-URL), auf Wunsch regelmäßig neu geladen, z. B. für Kameras
- **Kacheln sperren** über einen Datenpunkt, z. B. im Urlaub oder wenn niemand da ist
- **Zeitpläne** für Schalter, Taster, Szenen, Regler, Rollläden, Thermostate und Farbkreise: Wochentage, Uhrzeit oder Sonnenauf-/-untergang mit Versatz; einrichten im Designer oder am Panel durch langes Drücken auf die Kachel. Kachel **„Zeitschaltuhr“** mit den nächsten Schaltungen und einer Übersicht zum Ein-/Ausschalten. Geschaltet wird im ioBroker-Adapter (ab 0.7.0), auch wenn das Panel aus ist
- Web-Oberfläche im USB-Gate-Design: Übersicht, Seiten-Designer mit Live-Vorschau, Einstellungen, System
- **Zufälliges Hintergrundbild am Panel** von [picsum.photos](https://picsum.photos) (Designer → Hintergrundbild): das Panel lädt das Bild selbst, wechselt alle 15 min bis täglich oder nur auf Knopfdruck, Unschärfe, schwarz-weiß und Abdunkeln einstellbar; das letzte Bild bleibt über einen Neustart erhalten. Gefällt eins, speichert „In die Diashow“ es auf der Karte oder in ioBroker
- Optional zufälliges Hintergrundbild für die Web-Oberfläche von [picsum.photos](https://picsum.photos) (Einstellungen → Oberfläche): neues Bild bei jedem Aufruf, stündlich oder täglich, Unschärfe, schwarz-weiß, Transparenz, „Anderes Bild“ und „dieses Bild dauerhaft verwenden“. Das Bild lädt der Browser, das Panel selbst braucht dafür kein Internet
- WLAN-Einrichtung über einen eigenen Access Point mit QR-Code auf dem Display
- Firmware-Update per Datei oder online aus den GitHub-Releases (tägliche Prüfung, TLS mit Zertifikatsprüfung, SHA-256-Kontrolle)
- Relais der Relais-Variante als Datenpunkte `relay:1` bis `relay:3`
- Bildschirmfoto über `/api/screen.bmp`
- **Panel live in der Übersicht**: das Web-UI zeigt den aktuellen Bildschirm (nur geänderte Bildteile werden übertragen) und lässt sich dort mit der Maus oder per Touch bedienen wie am Panel selbst

## Build

Die fertigen Releases (Web-Installer, Online-Update) baut GitHub Actions mit **pioarduino** (`platformio.ini`). Dabei werden die Arduino-Bibliotheken mit angepasster ESP-IDF-Konfiguration neu übersetzt: Programmcode läuft aus dem PSRAM, und die Display-Interrupts liegen im internen RAM. Ohne das verrutscht das Bild nach dem Speichern. Lokal: `pio run -e wandpanel` oder `pio run -e pandatouch`, der erste Build dauert lange.

Die Arduino IDE geht weiterhin (GitHub Actions prüft das bei jedem Push mit), dort fehlen aber diese Einstellungen.

## Arduino IDE

**Boardverwalter:** esp32 von Espressif, getestet mit **3.3.8**

**Bibliotheken** (Bibliotheksverwalter):

| Bibliothek | getestet |
|---|---|
| lvgl | 9.6.0 |
| GFX Library for Arduino (moononournation) | 1.7.0 |
| WebSockets (Markus Sattler) | 2.7.2 |
| ArduinoJson (Benoit Blanchon) | 7.4.2 |

**Wichtig:** `extras/lv_conf.h` in den Bibliotheksordner kopieren, also **neben** den Ordner `lvgl`:

```
Arduino/libraries/lv_conf.h
Arduino/libraries/lvgl/
```

**Board-Einstellungen:**

| Einstellung | Wert |
|---|---|
| Board | ESP32S3 Dev Module |
| Flash Size | 16MB (128Mb) |
| Flash Mode | QIO 80MHz |
| PSRAM | OPI PSRAM |
| Partition Scheme | 16M Flash (3MB APP/9.9MB FATFS) |
| USB CDC On Boot | Disabled |

Hochgeladen wird über den CH340 (COM-Port). Bleibt der Upload hängen: BOOT halten, RESET kurz drücken, BOOT loslassen.

## Erstes Flashen (ohne Arduino IDE)

Am einfachsten mit dem **Web-Installer** in Chrome oder Edge: https://lowtec192.github.io/ESP32-4848S040/

Alternativ mit esptool:

`Wandpanel-0.1.0-factory.bin` enthält Bootloader, Partitionstabelle und Firmware und wird an Adresse 0 geschrieben:

```
esptool --chip esp32s3 --port COM5 --baud 460800 write_flash 0x0 Wandpanel-0.1.0-factory.bin
```

Die alte Tasmota-Partitionierung wird dabei ersetzt. Das Dateisystem (FFat) wird beim ersten Start automatisch formatiert.

Spätere Updates gehen direkt am Panel über **System → Online-Update aus GitHub** oder mit `Wandpanel-x.y.z.bin` über **System → Firmware-Update von Datei**.

## Einrichtung

1. Nach dem ersten Start zeigt das Panel „WLAN einrichten“ mit einem QR-Code.
2. QR-Code scannen oder mit dem offenen WLAN `Wandpanel-xxxx` verbinden.
3. Die Einrichtungsseite öffnet sich, sonst `http://192.168.4.1` aufrufen.
4. Unter **Einstellungen → WLAN** suchen, Netz wählen, Passwort eintragen, speichern.
5. Danach ist das Panel unter `http://wandpanel-xxxxxx.local` oder seiner IP erreichbar.

Der Einrichtungs-AP startet nur, wenn seit dem Einschalten noch keine Verbindung zustande kam (kein WLAN eingetragen oder 20 s ohne Verbindung). Fällt das WLAN später aus, verbindet sich das Panel selbst neu.

### SD-Karte

Der Steckplatz hängt an CS 42, MISO 41, SCK 48 und MOSI 47 (SCK/MOSI teilt er sich mit der Initialisierung des Displays, die nur beim Start läuft). Karte mit FAT32 oder exFAT formatieren. Ohne Karte läuft alles wie bisher; eine nachträglich gesteckte Karte bindet das Panel ein, sobald der Bildschirm abgedunkelt ist, oder sofort über **Dateien → Karte einlesen**.

```
/wifi.txt                    WLAN-Ersteinrichtung (wird danach gelöscht)
/Wandpanel-x.y.z.bin         Firmware für das Update von der Karte (auch in /wandpanel)
/wandpanel/diashow/          JPEG-Bilder für den Bildschirmschoner (nur Baseline-JPEG)
/wandpanel/sicherung/<name>/ info.json, settings.json (mit Passwörtern!), daten/ (interner Speicher)
/wandpanel/verlauf/          Verlauf der Diagrammkacheln (*.bin grob, *.r5 alle 5 min über 30 Tage)
/wandpanel/protokoll/        ereignisse.log (rotiert bei 256 kB)
```

`wifi.txt`:

```
ssid=MeinWLAN
passwort=geheim
# optional
name=Wandpanel Flur
hostname=wandpanel-flur
behalten=ja        # Datei nicht löschen, z. B. um mehrere Panels einzurichten
```

Die Sicherung enthält alle Passwörter im Klartext – die Karte entsprechend aufbewahren.

### wifi.txt im internen Speicher

**Einstellungen → WLAN → Zugang zusätzlich als `wifi.txt` ablegen** schreibt den WLAN-Zugang in den internen Speicher und hält ihn aktuell. Sind die Einstellungen weg (z. B. nach dem Neuaufspielen der factory-Datei ohne „Erase Flash“), übernimmt das Panel ihn beim Start. Die Datei lässt sich auch von Hand unter **Dateien → Interner Speicher** hochladen. Das Passwort steht im Klartext darin; über die Web-Oberfläche lesbar ist die Datei nur, wenn ein Web-Passwort gesetzt ist.

### Speicher in ioBroker

Ab Firmware 0.19.0 und Adapter 0.5.0 dient der [ioBroker-Adapter](https://github.com/Lowtec192/ioBroker.esp32-4848s040) als Ersatz oder Ergänzung für die SD-Karte. Eingerichtet werden muss am Panel nichts; alle Verbindungen baut der Adapter auf.

- **Sicherung:** nach jeder Änderung und einmal täglich, dazu von Hand unter **System → Speicher in ioBroker**. Passwörter sind nur enthalten, wenn ein API-Schlüssel oder ein Web-Passwort gesetzt ist, der WLAN-Zugang nie. Ein Panel ohne eigenes Layout bietet an, eine vorhandene Sicherung zu übernehmen – auch die eines anderen Panels.
- **Verläufe:** Der Adapter zeichnet die Werte aller Diagramm-Linien alle 5 Minuten auf, das Panel holt sie bei Bedarf. Steckt eine SD-Karte, gilt bis 30 Tage weiter deren Aufzeichnung.
- **Diashow:** Bilder liegen einmal in ioBroker, jedes Panel bekommt sie in seiner Größe.
- **Hintergrundbilder:** Im Designer legt „Aus ioBroker …“ eines dieser Bilder als allgemeinen Hintergrund oder als Seitenbild auf das Panel (Adapter ab 0.5.2). Es liegt danach im internen Speicher und braucht ioBroker nicht mehr.
- **Firmware:** Der Adapter sucht und lädt neue Versionen; installiert wird erst auf Knopfdruck.
- **Ereignisse:** gehen an den Adapter und bleiben dort (Vorgabe ein Jahr).

Ohne Verbindung zum Adapter läuft das Panel normal weiter, nur neue Bilder, Verläufe und Sicherungen gibt es dann nicht.

Als Vorgabe-Layout sind die drei Seiten aus dem alten HASPmota-Panel hinterlegt: Zuhause, Heizung und Saugroboter mit den bekannten ioBroker-IDs.

## Schnittstellen

Ist ein Passwort gesetzt, gilt Basic-Auth oder der Header `X-API-Key`.

| Methode | Pfad | Zweck |
|---|---|---|
| GET | `/api/status` | Zustand, Systemwerte |
| GET/POST | `/api/settings` | Einstellungen (POST nimmt auch einzelne Felder, z. B. `{"uiBg":true,"uiChange":60,"uiBlur":0,"uiGray":false,"uiTrans":30,"uiPin":""}` für das Hintergrundbild der Web-Oberfläche) |
| GET/POST | `/api/layout` | Seiten-Layout (JSON) |
| GET | `/api/sched` | nächste Schaltzeiten der Zeitpläne, wie vom Adapter gemeldet: `{"n":{"<sid>":{"ts","a","r"}},"note","known","adapter"}` |
| POST | `/api/layout/reset` | Vorgabe-Layout |
| GET/POST | `/api/values` | Werte lesen / setzen `{"id":"wert"}` |
| POST | `/api/page` | `{"page":0}` |
| POST | `/api/display` | `{"wake":true}`, `{"toast":"Text","ms":3000}`, `{"brightness":60}`, Abgleich: `{"blTest":35,"blFreq":500}` (Tastgrad in % für 5 s) |
| POST | `/api/relay` | `{"relay":1,"on":true}` |
| GET/POST | `/api/picsum` | Hintergrund von picsum.photos: Status (Bild-ID, Fotograf, geladen, nächstes, Fehler); POST `{"next":true}` neues Bild, `{"save":true}` auf die SD-Karte (`/wandpanel/diashow/picsum-<id>.jpg`) |
| GET | `/api/picsum.jpg`, `/api/picsum/img` | aktuelles picsum-Bild als JPEG bzw. RGB565 |
| GET | `/api/screen.bmp` | Bildschirmfoto (blockiert das Panel ca. 1 s) |
| GET | `/api/screen.diff?s=<id>[&full=1]` | Live-Ansicht: nur seit dem letzten Abruf dieser Ansicht geänderte 32×32-Blöcke, binär (`WPD1`, u16 Breite, u16 Höhe, u8 Blockgröße, u16 Anzahl, je Block u8 bx, u8 by, RGB565 LE) |
| GET/POST | `/api/bg` | Hintergrundbild (Bildschirmgröße, RGB565, multipart), `POST /api/bg/delete` |
| GET/POST | `/api/alarm/pins` | eigene PINs der Alarm-Kacheln: lesen liefert nur die Kennungen, schreiben `{"Kennung":"1234"}`; nicht mehr benutzte löscht das nächste Speichern des Layouts |
| GET/POST | `/api/boot/img` | Bild der Startanimation: 8 Byte Kopf (`WB`, Breite, Höhe, Hintergrundfarbe, je 16 Bit little endian), dann RGB565; höchstens Bildschirmgröße. `POST /api/boot/img/delete` |
| POST | `/api/boot/test` | Startanimation einmal zeigen, Angaben wie `boot` im Layout |
| GET | `/api/bgs` | Seitenbilder; `GET/POST /api/bgs/<name>` (Bildschirmgröße, RGB565), `POST /api/bgs/<name>/delete` |
| GET | `/api/files?fs=sd\|int&path=/` | Dateiliste; `GET /api/files/get?fs&path[&dl=1]`, `POST /api/files/upload?fs&path` (multipart), `POST /api/files/op` (`{"op":"delete\|mkdir\|rename","fs","path","to"}`) |
| POST | `/api/sd/mount` | SD-Karte neu einbinden |
| GET/POST | `/api/backup` | Sicherungen auflisten; `{"action":"create"}`, `{"action":"restore","name","files","settings","wifi","identity"}`, `{"action":"delete","name"}` |
| GET | `/api/backup/manifest` | für den ioBroker-Adapter: Gerät, Einstellungen und Dateiliste des internen Speichers; Passwörter nur, wenn sich die Anfrage mit API-Schlüssel oder Web-Passwort ausweist |
| POST | `/api/slide` | nächstes Bild der Diashow vom Adapter (JPEG, roh); wird verworfen, wenn gerade keins erwartet wird |
| POST | `/api/tileimg` | Bild für eine Bild-Kachel vom Adapter: 64 Byte Kopf `WPI1 <n> <w> <h> <565\|565a8\|jpg> <tag>`, dann die Bilddaten; wird abgelehnt, wenn das Panel es nicht angefragt hat |
| GET/POST | `/api/update/sd` | Firmware-Dateien auf der Karte; `{"path":"/Wandpanel-x.y.z.bin"}` installiert |
| GET | `/api/events` | Ereignisprotokoll (letzte 150 Einträge) |
| GET | `/api/touch` | aktuelle Touch-Punkte (`n`, `large`, `maxSize`, `points` mit `x`,`y`,`s`) |
| GET/POST | `/api/matrix` | Matrix-Regen: Zustand und Teilnehmer; `{"cmd":"start","scope":"all\|local","dur":60,"spd":100,"dens":60,"col":"#00ff41","txt":"","save":true}`, `{"cmd":"stop","scope":"all\|local","fade":1000}` |
| GET | `/api/icons` | Liste der eigenen Icons; `GET/POST /api/icons/<name>` (40×40 A8), `POST /api/icons/<name>/delete` |
| POST | `/api/update` | Firmware (multipart) |
| GET/POST | `/api/update/github` | Online-Update: Stand abfragen, `{"action":"check"}`, `{"action":"install"}` |
| POST | `/api/restart` | Neustart |

**mDNS:** `_http._tcp` mit TXT `device=wandpanel`, `version`, `ws=81`, `name`

### WebSocket (Port 81) für den ioBroker-Adapter

Der Client meldet sich zuerst an:

```json
{"t":"hello","role":"adapter","key":"<API-Schlüssel oder leer>"}
```

Das Panel antwortet mit `info` einschließlich der Liste aller verwendeten IDs:

```json
{"t":"info","device":"wandpanel","version":"0.6.1","name":"…","serial":"a1b2c3","rev":3,"page":0,"pages":3,"ids":["…"],"titles":["Zuhause","…"]}
```

| Richtung | Nachricht | Bedeutung |
|---|---|---|
| Adapter → Panel | `{"t":"vals","v":{"id":"wert",…}}` | Anfangswerte |
| Adapter → Panel | `{"t":"val","id":"…","val":"…"}` | Wert geändert |
| Panel → Adapter | `{"t":"set","id":"…","val":"…"}` | Bedienung am Panel → `setState` |
| Panel → Adapter | `{"t":"ids","rev":4,"ids":[…],"titles":[…]}` | Layout geändert → neu abonnieren |
| Panel → Adapter | `{"t":"st","page":0,"sleep":0,"brightness":80,"backlight":80,"sd":true,"update":"","relays":[…]}` | Zustand, bei jeder Änderung (ab 0.6.1) |
| Panel → Adapter | `{"t":"page","page":1}` | Seite gewechselt |
| Adapter → Panel | `{"t":"page","page":1}`, `{"t":"wake"}`, `{"t":"toast","text":"…","ms":3000}` | Steuerung |
| Web-UI → Panel | `{"t":"tp","x":240,"y":300,"d":1}` (`d`:0 = loslassen) | Finger aus der Live-Ansicht, logische Koordinaten 0–479 |
| Panel → Adapter | `{"t":"palm"}` | flache Hand erkannt (ab 0.7.0) |
| Panel → Adapter | `{"t":"objq","to":3,"req":1,"q":"wohnzimmer soll","type":"number","write":true,"room":"","adapter":""}` | Datenpunkt-Suche aus dem Designer, vom Web-UI weitergereicht (ab 0.7.0) |
| Adapter → Panel | `{"t":"objr","to":3,"req":1,"list":[…],"rooms":[…],"adapters":[…],"more":false}` | Antwort, geht ungeparst an Web-UI-Client `to`; `t` und `to` müssen zuerst stehen, höchstens ~12 kB |
| Adapter → Panel | `{"t":"screen","on":false}`, `{"t":"brightness","v":60}`, `{"t":"relay","n":1,"on":true}` | Steuerung (ab 0.6.1) |
| Adapter → Panel | `{"t":"sched","n":{"a1b2c3":{"ts":1798000000,"a":"on","r":0}},"off":["d4e5f6"],"note":"…"}` | nächste Schaltung je Zeitplan (Unix-Zeit in s), `off` = im Adapter gesperrt (Notfallebene, ab Adapter 0.8.0), `note` z. B. „Standort fehlt“; nach jedem Verbinden, jeder Schaltung, jeder Layout-Änderung und um Mitternacht (ab 0.26.0) |

Speicher im Adapter (ab 0.19.0, Adapter 0.5.0): `info` enthält zusätzlich `"board"`, `"w"`, `"h"`, `"store":1`, `"fw":"PandaTouch"` und `"fresh":true`, solange es kein eigenes Layout gibt.

| Richtung | Nachricht | Bedeutung |
|---|---|---|
| Adapter → Panel | `{"t":"store","hist":true,"bak":true,"last":<ms>,"slides":12,"fw":{"version","size","notes"},"fwOk":true}` | was der Adapter bietet; `fw` = `null`, wenn es nichts Neueres gibt |
| Panel → Adapter | `{"t":"histq","req":1,"id":"…","h":24,"n":96}` | Verlauf anfordern |
| Adapter → Panel | `{"t":"hist","req":1,"id":"…","h":24,"v":[21.5,null,…]}` | gleich lange Abschnitte, der letzte endet jetzt; `null` = Lücke |
| Panel → Adapter | `{"t":"slideq","w":800,"h":480,"shuffle":true}` | nächstes Bild; Antwort als `POST /api/slide` oder `{"t":"slide","none":true}` |
| Panel → Adapter | `{"t":"imgq","n":7,"id":"…","w":212,"h":166,"fit":"contain","tag":"…"}` | Bild für eine Kachel; Antwort als `POST /api/tileimg` oder `{"t":"img","n":7,"none"\|"same":true}` bzw. `"error":"…"` |
| Panel → Adapter | `{"t":"bak"}` | Einstellungen oder Dateien geändert |
| Adapter → Panel | `{"t":"bakoffer","id":7,"name":"…","ts":<ms>,"same":false}` | Sicherung für ein frisches Panel; Bestätigung mit `{"t":"bakrestore","id":7}` |
| Adapter → Panel | `{"t":"progress","text":"…","pct":40}` | Fortschrittsanzeige, `pct` -1 schließt sie |
| Panel → Adapter | `{"t":"ev","list":[{"t":<ms>,"m":"…"}]}` | Ereignisse |
| Panel → Adapter | `{"t":"fwcheck"}`, `{"t":"fwq"}` | auf GitHub nachsehen bzw. Firmware liefern (kommt als `POST /api/update`); Fehler: `{"t":"fwerr","msg"}` |
| Web-UI ↔ Adapter | `{"t":"iobq","req","cmd":"backups\|backup\|restore\|picsave\|images\|thumb\|bgset",…}` / `{"t":"iobr","to",…}` | über das Panel weitergereicht wie `objq`/`objr` |

Werte werden immer als Text übertragen. Den Typ (Zahl/Bool) wandelt der Adapter anhand von `common.type` um.

## Layout-Format

```json
{"v":1,"grid":{"cols":4,"rows":4},"theme":{"accent":"#7ac143"},
 "pages":[{"title":"Zuhause","icon":"home","tiles":[
   {"type":"switch","col":0,"row":0,"w":2,"h":1,"label":"Licht","icon":"lightbulb","state":"0_userdata.0.licht"}
 ]}]}
```

| Typ | Felder |
|---|---|
| `value` | `state`, `unit`, `decimals`, `map` („true=Offen;false=Zu“) |
| `switch` | `state`, `onValue`, `offValue`, `map`, `iconOff` (eigenes Icon bei „aus“, `icon` gilt dann für „an“) |
| `wheel` | Farbkreis: `state` (#RRGGBB), optional `target` (Helligkeit) mit `min`/`max` (Vorgabe 0–100, Anzeige in %), `power` (Ein/Aus, `powerOn`/`powerOff`), `popup` (immer als Fenster; 1×1, 2×1, 1×2 öffnen immer ein Fenster) |
| `button` | `state`, `value`, `fb`, `fbValue`, `iconOff` (mit `fb`: Icon bei „aus“) |
| `scene` | `actions` (je Zeile `ID=Wert`, `page=2`), `fb`, `fbValue`, `iconOff` (mit `fb`: Icon bei „aus“) |
| `goto` | `page` (Zielseite, 1 = erste); ohne `label`/`icon` gelten Titel und Icon der Zielseite |
| `alarm` | `state` (Befehl), `fb` (gemeldeter Zustand), `alarmModes` (Liste aus `k` off/away/home/night, `cmd` gesendeter Wert, `fb` zugehöriger Zustand, ohne Angabe wie `cmd`, mehrere mit Komma, `label`, `pin`), optional `trig` (Alarm), `rest` (Restzeit in s), `arming` (Zustandswert „wird scharf“, Vorgabe 9), `open` (offene Melder: Anzahl oder Text), `fault` (Störung), `stay` (bei Alarm nicht auf die Seite springen) |
| `image` | `state` (Datenpunkt mit Adresse, ioBroker-Datei oder `data:`-Bild), `fit` (`cover` = Kachel ausfüllen, sonst ganz zeigen), `every` (neu laden alle … Sekunden, mindestens 5) – braucht den ioBroker-Adapter ab 0.6.0 |
| `slider` | `state`, `min`, `max`, `step`, `unit`, `decimals` |
| `shutter` | `state` (Position), `target` (Sollposition), `up`/`down`/`stop` + `upValue`/`downValue`/`stopValue`, `invert` |
| `color` | `state` (`#RRGGBB`), `ct` (Farbtemperatur), `ctMin`, `ctMax`, `ctMired` |
| `thermostat` | `state` (Ist), `target` (Soll), `step`, `min`, `max`, `decimals`, `unit`, optional `power` (Ein/Aus) mit `powerOn`/`powerOff`, `mode` (Betriebsart) mit `modes` („OFF=Aus;HEAT=Heizen;AUTO=Auto“); Antippen öffnet ein Fenster mit allen Bedienelementen |
| `chart` | `state`, `hours` (1/3/6/12/24/168/720/8760), `unit`, `decimals`, `min`, `max`; Linie 1: `name`, `lineColor`; weitere Linien in `lines` (bis 4): `[{"state","name","unit","color":"#4fc3f7","axis":"r"}]`, `axis` `r` = rechte Skala mit `min2`/`max2` |
| `clock` | `bg` |
| `text` | `text`, `bg` |
| `timer` | Zeitschaltuhr: zeigt die nächsten Schaltungen aller Kacheln mit Zeitplan, Antippen öffnet die Übersicht |

Seiten: `title`, `icon`, `bg` (Name eines Seitenbilds, `-` = keins, leer = allgemeines Hintergrundbild), `tiles`.

Alle Kacheln: `col`, `row`, `w`, `h`, `label`, `icon` (eingebaut oder `u:name` für eigene), `color` (Hintergrund), `textColor`, `iconColor` (bei Kacheln mit Zustand die Farbe bei „an“), `iconOffColor` (Farbe bei „aus“, ohne Angabe wie `iconColor`), `labelSize` (s/m/l), `valueSize` (s/m/l/xl), `confirm`, `longAction` (wie `actions`), `lock` und `lockValue`.

- **Farben:** `#RRGGBB`. Ohne `textColor` wählt das Panel dunkle oder helle Schrift, wenn die normale auf `color` kaum lesbar wäre.
- **Zeitpläne:** `sched` an Schalter, Taster, Szene, Regler, Rollladen, Thermostat und Farbkreis: `{"sid":"a1b2c3","on":true,"edit":true,"rules":[{"d":31,"k":"t","t":"06:30","a":"on"},{"d":127,"k":"ss","o":-15,"a":"off"}]}`. `sid` kennzeichnet den Plan, `on` schaltet ihn ab, `edit:false` sperrt das Bearbeiten am Panel. Je Regel: `d` Wochentage (Bit 0 = Mo … Bit 6 = So), `k` `t` (Uhrzeit `t`) oder `sr`/`ss` (Sonnenauf-/-untergang, Versatz `o` in Minuten, ±240), `a` die Aktion: `on`/`off` (Schalter; Thermostat und Farbkreis mit `power`), `trig` (Taster, Szene), `up`/`down` (Rollladen), eine Zahl (Regler, Sollwert, Rollladen in % offen) oder `#rrggbb` (Farbkreis). Höchstens 8 Regeln. Das Panel führt die Pläne nicht aus, das macht der ioBroker-Adapter (ab 0.7.0): Er holt das Layout bei jeder neuen Revision, speichert die Pläne und schaltet auch, wenn das Panel aus ist. Am Panel geänderte Pläne speichert das Panel sofort ins Layout (neue Revision); ein im Web-UI geöffneter Designer sollte danach neu geladen werden.
- **Sperren:** Solange der Datenpunkt `lock` den Wert `lockValue` hat (ohne Angabe: `true`/`1`/`on`), ist die Kachel abgedunkelt, trägt ein Schloss und reagiert nicht. Ohne bekannten Wert ist sie frei. Das ist eine Bediensperre am Panel, kein Zugriffsschutz: Der Datenpunkt lässt sich über ioBroker und die Web-Oberfläche weiter setzen.
- **Alarmanlage:** Das Panel ist nur das Bedienteil, Überwachung und Verzögerungen laufen in ioBroker. Angezeigt wird nur der gemeldete Zustand, nie der eigene Befehl; ohne Bestätigung innerhalb von 8 s steht dort „keine Rückmeldung“. Jeder Schaltzustand hat seine eigene PIN-Regel (`pin`): `=` Standard-PIN aus den Einstellungen (`alarmPin`, Vorgabe für unscharf), `-` keine PIN (Vorgabe für die anderen) oder die Kennung einer eigenen PIN. Die PINs selbst stehen nie im Layout; nach dem Import auf einem anderen Panel bleibt ein Zustand mit eigener PIN gesperrt, bis sie dort neu gesetzt ist. Nach 5 falschen Eingaben ist die betroffene PIN 1 Minute gesperrt, dann jeweils doppelt so lang (höchstens 15 Minuten), auch über einen Neustart. Den Befehls-Datenpunkt kann die Web-Oberfläche nicht direkt setzen; ohne Web-Passwort lassen sich dort aber PINs und Layout ändern. In der Sicherung auf der SD-Karte fehlen die PINs.
- **Wischen:** Verschoben werden fertige Seitenbilder (`Snap.cpp`): die aktuelle Seite aus dem Bildspeicher, die Nachbarseiten werden im Leerlauf streifenweise vorbereitet. Dafür braucht es 1,2 MB (4848S040) bzw. 2 MB PSRAM (Panda Touch). Fehlt der Platz oder wird er anderswo gebraucht (Diashow, Matrix-Regen, picsum), schiebt LVGL selbst, das ist deutlich langsamer. Ob geblättert wird, entscheidet `Gui.cpp` (Schwung oder mindestens 30 % der Seite). Der Touch wird auch zwischen den Streifen eines Bildes abgefragt, und der Interrupt der Bildausgabe läuft auf Kern 0, damit Kern 1 fürs Zeichnen frei ist. Dieser Interrupt (`fill()` in `Board.cpp`) holt die Zeilen beim Wischen direkt aus den Seitenbildern und übernimmt die Verschiebung nur am Bildanfang, so reißt das Bild nicht. Wie flüssig es läuft, zeigt *System → Wischen* (`swipeMs`, `swipeFast`, `swipePics` in `/api/status`)

Außerdem auf oberster Ebene: `theme` (`mode` dark/light, `accent`, `bgImage`, `tileOpa`), `boot` (Startanimation: `mode` matrix/logo/image/off, ohne Angabe matrix; `text`, ohne Angabe der Name des Panels; `icon` für logo), `saver` (`mode` dim/clock/slides/matrix/mxclock, `state`, `label`, `unit`, `decimals`, für die Diashow `interval` in s, `shuffle`, `source` auto/sd/iobroker, `overlay` clock/none, `bright` in % (Diashow und Matrix), für den Matrix-Regen `mxAll` = auf allen Geräten) und `quick` (`tiles`: bis zu 4 Kacheln des Schnellmenüs, `row` 0, `h` 1, `col` 0–3).

## Entwicklung

- GitHub Actions kompiliert bei jedem Push, legt ein Release an, sobald sich `FW_VERSION` in `config.h` ändert, und aktualisiert den Web-Installer (`flasher/`) auf GitHub Pages

- `web/` ändern, danach `python3 tools/build_web.py` ausführen (erzeugt `Wandpanel/WebAssets.h`)
- Zeichensatz des Matrix-Regens: `python3 tools/make_matrix_glyphs.py <NotoSansJP.ttf> <SourceSans3.ttf>` erzeugt `Wandpanel/MatrixGlyphs.h` (drei Zeichengrößen und die großen Ziffern für die Uhr-Form); Probebilder des Regens am PC (alle Größen, normal und als Uhr) mit `g++ -O2 -I Wandpanel tools/matrix_preview.cpp -o /tmp/mxp && /tmp/mxp` (prüft dabei die Hash-Prüfwerte aus dem Protokoll)
- Icons in `tools/icons.txt` ergänzen, danach `python3 tools/make_fonts.py` ausführen (braucht Node.js und `npm i lv_font_conv @mdi/font @mdi/js @fontsource/source-sans-3` in `tools/`)

## Lizenz

Firmware und Web-Oberfläche stehen unter der **GNU GPL v3.0** (siehe `LICENSE`): frei nutzbar und veränderbar, Weitergaben ebenfalls unter der GPL. Wer das Projekt kommerziell einsetzen möchte, meldet sich bitte vorher kurz über GitHub.

Enthaltene Fremdinhalte: Material Design Icons (Apache 2.0), Source Sans 3 (SIL Open Font License 1.1), LVGL (MIT), GFX Library for Arduino (BSD), ArduinoJson (MIT), WebSockets (LGPL 2.1), ESP Web Tools (Apache 2.0), stb_image (Public Domain / MIT).
