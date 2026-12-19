#include "Backup.h"
#include "config.h"
#include "Sd.h"
#include "Settings.h"
#include "Board.h"
#include "Store.h"
#include "Layout.h"
#include <SD.h>
#include <FFat.h>
#include <time.h>
#include <vector>
#include <algorithm>

namespace Backup {

static const char *AUTO_NAME = "automatisch";
static uint32_t autoAt = 0;

static bool validName(const String &n) {
  if (!n.length() || n.length() > 40 || n.startsWith(".")) return false;
  for (char ch : n)
    if (!isalnum((unsigned char)ch) && ch != '-' && ch != '_' && ch != ' ') return false;
  return true;
}

static String dirOf(const String &name) { return String(SD_BACKUP "/") + name; }

static String nowName() {
  time_t t = time(nullptr);
  struct tm tm;
  localtime_r(&t, &tm);
  char b[24];
  if (tm.tm_year > 120) strftime(b, sizeof(b), "%Y-%m-%d_%H-%M-%S", &tm);
  else snprintf(b, sizeof(b), "ohne-Uhrzeit-%lu", (unsigned long)(millis() / 1000));
  return b;
}

// kompletten Ordner kopieren (rekursiv)
static bool copyTree(fs::FS &src, const String &from, fs::FS &dst, const String &to, int &files) {
  File dir = src.open(from);
  if (!dir) return false;
  if (!dir.isDirectory()) {
    dir.close();
    files++;
    bool ok = Sd::copyFile(src, from, dst, to);
    Board::panelResync();   // Flash-Zugriffe können das Bild verschieben
    return ok;
  }
  Sd::mkdirs(dst, to.length() ? to : String("/"));
  std::vector<String> kids;
  for (File c = dir.openNextFile(); c; c = dir.openNextFile()) {
    String n = c.name();
    kids.push_back(n.substring(n.lastIndexOf('/') + 1));
  }
  dir.close();
  bool ok = true;
  for (auto &k : kids) {
    if (k.endsWith(".tmp")) continue;
    String f = (from == "/" ? String("") : from) + "/" + k;
    ok &= copyTree(src, f, dst, to + "/" + k, files);
  }
  return ok;
}

static bool writeJson(const String &path, JsonDocument &d) {
  File f = SD.open(path, FILE_WRITE);
  if (!f) return false;
  size_t n = serializeJsonPretty(d, f);
  f.close();
  return n > 0;
}

bool create(const String &nameIn, String &err) {
  if (!Sd::mounted()) { err = "keine SD-Karte"; return false; }
  String name = nameIn.length() ? nameIn : nowName();
  if (!validName(name)) { err = "ungültiger Name"; return false; }
  String dir = dirOf(name);
  if (SD.exists(dir)) Sd::removeTree(SD, dir);
  if (!Sd::mkdirs(SD, dir + "/daten")) { err = "Ordner kann nicht angelegt werden"; Sd::lost(); return false; }

  JsonDocument info;
  info["firmware"] = FW_VERSION;
  info["serial"] = chipSuffix();
  info["name"] = settings.name;
  info["hostname"] = settings.effectiveHostname();
  time_t t = time(nullptr);
  if (t > 1700000000) info["time"] = (long long)t;
  JsonDocument st;
  settings.toJson(st.to<JsonObject>(), true);
  st.remove("alarmPin");   // die Karte lässt sich am Panel herausziehen; beim Wiederherstellen bleiben die PINs des Panels
  st.remove("alarmPins");
  int files = 0;
  bool ok = writeJson(dir + "/info.json", info) && writeJson(dir + "/settings.json", st) &&
            copyTree(FFat, "/", SD, dir + "/daten", files);
  if (!ok) { err = "Schreiben auf die SD-Karte fehlgeschlagen"; return false; }
  Serial.printf("[sicherung] %s: %d Dateien\n", name.c_str(), files);
  if (name != AUTO_NAME) Events::add("Sicherung \"%s\" angelegt (%d Dateien)", name.c_str(), files);
  return true;
}

bool readInfo(const String &name, JsonDocument &info) {
  File f = SD.open(dirOf(name) + "/info.json");
  if (!f) return false;
  bool ok = !deserializeJson(info, f);
  f.close();
  return ok;
}

void list(JsonArray a) {
  if (!Sd::mounted()) return;
  File dir = SD.open(SD_BACKUP);
  if (!dir || !dir.isDirectory()) return;
  std::vector<String> names;
  for (File f = dir.openNextFile(); f; f = dir.openNextFile())
    if (f.isDirectory()) {
      String n = f.name();
      names.push_back(n.substring(n.lastIndexOf('/') + 1));
    }
  dir.close();
  std::vector<std::pair<long long, String>> sorted;
  for (auto &n : names) {
    JsonDocument info;
    if (!readInfo(n, info)) continue;
    sorted.push_back({info["time"] | 0LL, n});
  }
  std::sort(sorted.begin(), sorted.end(), [](auto &x, auto &y) { return x.first > y.first; });
  for (auto &e : sorted) {
    JsonDocument info;
    readInfo(e.second, info);
    JsonObject o = a.add<JsonObject>();
    o["name"] = e.second;
    o["auto"] = e.second == AUTO_NAME;
    o["firmware"] = info["firmware"];
    o["serial"] = info["serial"];
    o["device"] = info["name"];
    o["hostname"] = info["hostname"];
    o["sameDevice"] = String(info["serial"] | "") == chipSuffix();
    if (info["time"].is<long long>()) o["time"] = info["time"];
  }
}

String newest() {
  JsonDocument d;
  list(d.to<JsonArray>());
  return d[0]["name"] | "";
}

bool remove(const String &name) {
  if (!Sd::mounted() || !validName(name)) return false;
  return Sd::removeTree(SD, dirOf(name));
}

bool restore(const String &name, const Options &o, String &err) {
  if (!Sd::mounted()) { err = "keine SD-Karte"; return false; }
  if (!validName(name)) { err = "ungültiger Name"; return false; }
  String dir = dirOf(name);
  if (!SD.exists(dir + "/settings.json")) { err = "Sicherung unvollständig"; return false; }

  if (o.files && SD.exists(dir + "/daten")) {
    // interner Speicher: erst leeren, dann den gesicherten Stand zurückkopieren
    File root = FFat.open("/");
    std::vector<String> top;
    for (File c = root.openNextFile(); c; c = root.openNextFile()) {
      String n = c.name();
      top.push_back("/" + n.substring(n.lastIndexOf('/') + 1));
    }
    root.close();
    for (auto &p : top) Sd::removeTree(FFat, p);
    int files = 0;
    if (!copyTree(SD, dir + "/daten", FFat, "", files)) { err = "Kopieren in den internen Speicher fehlgeschlagen"; return false; }
    Serial.printf("[sicherung] %d Dateien zurückgeschrieben\n", files);
  }

  File f = SD.open(dir + "/settings.json");
  JsonDocument st;
  bool ok = f && !deserializeJson(st, f);
  f.close();
  if (!ok) { err = "settings.json unlesbar"; return false; }
  JsonObject so = st.as<JsonObject>();
  for (const char *k : {"hostnameDefault", "wifiPassSet", "webPassSet", "apiKeySet", "menuPinSet", "alarmPinSet"}) so.remove(k);
  if (!o.settings) {
    // nur WLAN und/oder Name übernehmen
    JsonDocument keep;
    for (const char *k : {"ssid", "wifiPass", "name", "hostname"})
      if (so[k].is<const char *>()) keep[k] = so[k];
    st = keep;
    so = st.as<JsonObject>();
  }
  if (!o.wifi) { so.remove("ssid"); so.remove("wifiPass"); }
  if (!o.identity) { so.remove("name"); so.remove("hostname"); }
  settings.fromJson(so);
  settings.save();
  Board::panelResync();
  Events::add("Sicherung \"%s\" wiederhergestellt", name.c_str());
  return true;
}

void scheduleAuto() { autoAt = millis() + 8000; }

// ---------------- Verzeichnis für den ioBroker-Adapter ----------------
static void listTree(const String &dir, JsonArray a, int depth) {
  File d = FFat.open(dir);
  if (!d || !d.isDirectory()) return;
  std::vector<String> sub;
  for (File f = d.openNextFile(); f; f = d.openNextFile()) {
    String n = f.name();
    n = n.substring(n.lastIndexOf('/') + 1);
    String p = (dir == "/" ? String("") : dir) + "/" + n;
    if (f.isDirectory()) { sub.push_back(p); continue; }
    // picsum-Bild wechselt laufend und kommt aus dem Netz, WLAN-Zugang gehört nicht in die Sicherung
    if (n.endsWith(".tmp") || p == "/picsum.jpg" || p == "/picsum.json" || isWifiFile(p)) continue;
    JsonObject o = a.add<JsonObject>();
    o["path"] = p;
    o["size"] = f.size();
    time_t t = f.getLastWrite();
    o["t"] = t > 1700000000 ? (long long)t : 0LL;
  }
  d.close();
  if (depth < 4)
    for (auto &s : sub) listTree(s, a, depth + 1);
}

void manifest(JsonObject o, bool withSecrets) {
  o["ok"] = true;
  o["board"] = BOARD_ID;
  o["serial"] = chipSuffix();
  o["name"] = settings.name;
  o["version"] = FW_VERSION;
  o["colsMax"] = GRID_COLS_MAX;
  o["secrets"] = withSecrets;
  JsonObject s = o["settings"].to<JsonObject>();
  settings.toJson(s, withSecrets);
  s.remove("wifiPass");
  listTree("/", o["files"].to<JsonArray>(), 0);
}

// ---------------- wifi.txt im internen Speicher ----------------
bool isWifiFile(const String &path) {
  String n = path.substring(path.lastIndexOf('/') + 1);
  while (n.endsWith(".") || n.endsWith(" ")) n.remove(n.length() - 1);   // ignoriert FAT beim Öffnen
  return n.equalsIgnoreCase(WIFI_FILE + 1);
}

// eingeschaltet: Datei bei jeder Änderung des WLANs nachführen, ausgeschaltet: wieder löschen
static void syncWifiFile() {
  static uint32_t lastLook = 0;
  static bool was = false;
  static String written;
  if (lastLook && millis() - lastLook < 3000) return;
  bool first = !lastLook;
  lastLook = stampNow();
  if (!settings.wifiFile) {
    if (was && !first) FFat.remove(WIFI_FILE);
    was = false;
    written = "";
    return;
  }
  was = true;
  if (!settings.ssid.length()) return;
  String txt = "# WLAN-Zugang, wird übernommen, wenn die Einstellungen gelöscht wurden\nssid=" + settings.ssid + "\npasswort=" +
               settings.wifiPass + "\nname=" + settings.name + "\n";
  if (settings.hostname.length()) txt += "hostname=" + settings.hostname + "\n";
  if (txt == written) return;
  if (first) {   // nach dem Start: nur schreiben, wenn sich etwas unterscheidet
    File f = FFat.open(WIFI_FILE);
    if (f) {
      String cur = f.readString();
      f.close();
      if (cur == txt) { written = txt; return; }
    }
  }
  File f = FFat.open(WIFI_FILE, FILE_WRITE);
  if (!f) return;
  f.print(txt);
  f.close();
  written = txt;
  Board::panelResync();
}

void loop() {
  syncWifiFile();
  if (!autoAt || (int32_t)(millis() - autoAt) < 0) return;
  autoAt = 0;
  Store::changed();
  if (!settings.autoBackup || !Sd::mounted()) return;
  String err;
  if (!create(AUTO_NAME, err)) Serial.printf("[sicherung] automatisch fehlgeschlagen: %s\n", err.c_str());
}

// /wifi.txt:  ssid=…  passwort=…  (optional: name=…, hostname=…, behalten=ja)
bool applyWifiTxt() {
  bool card = Sd::mounted() && SD.exists(WIFI_FILE);
  if (!card && (settings.ssid.length() || !FFat.exists(WIFI_FILE))) return false;
  fs::FS &fs = card ? (fs::FS &)SD : (fs::FS &)FFat;
  File f = fs.open(WIFI_FILE);
  if (!f) return false;
  JsonDocument d;
  bool keep = false;
  while (f.available()) {
    String line = f.readStringUntil('\n');
    line.trim();
    if (!line.length() || line.startsWith("#")) continue;
    int eq = line.indexOf('=');
    if (eq < 1) continue;
    String k = line.substring(0, eq), v = line.substring(eq + 1);
    k.trim();
    k.toLowerCase();
    v.trim();
    if (k == "ssid" || k == "wlan") d["ssid"] = v;
    else if (k == "passwort" || k == "password" || k == "pass" || k == "kennwort") d["wifiPass"] = v;
    else if (k == "name") d["name"] = v;
    else if (k == "hostname") d["hostname"] = v;
    else if (k == "behalten" || k == "keep") keep = v == "ja" || v == "yes" || v == "1" || v == "true";
  }
  f.close();
  if (!(d["ssid"] | "")[0]) {
    Events::add("wifi.txt ohne ssid – ignoriert");
    return false;
  }
  settings.fromJson(d.as<JsonObjectConst>());
  if (!card) {
    settings.wifiFile = keep = true;   // bleibt liegen und wird ab jetzt nachgeführt
    settings.save();
    Events::add("WLAN \"%s\" aus dem internen Speicher übernommen", settings.ssid.c_str());
    return true;
  }
  settings.save();
  if (!keep) SD.remove(WIFI_FILE);
  Events::add("WLAN \"%s\" aus wifi.txt übernommen%s", settings.ssid.c_str(), keep ? "" : ", Datei gelöscht");
  return true;
}

}  // namespace Backup
