#include "Ota.h"
#include "config.h"
#include "Gui.h"
#include "Net.h"
#include "Sd.h"
#include "Store.h"
#include <SD.h>
#include <vector>
#include <WiFi.h>
#include <NetworkClientSecure.h>
#include <HTTPClient.h>
#include <Update.h>
#include <mbedtls/sha256.h>
#include <esp_heap_caps.h>

// Zertifikatsbündel aus dem ESP-IDF (dieselben Stammzertifikate wie im Browser)
extern const uint8_t ca_bundle_start[] asm("_binary_x509_crt_bundle_start");
extern const uint8_t ca_bundle_end[] asm("_binary_x509_crt_bundle_end");

// Gerätekennung im Firmware-Abbild. Der Abschnitt liegt immer direkt hinter der App-Beschreibung,
// also ab Byte 32 + 256 der .bin-Datei (siehe ESP-IDF, "custom app description").
struct BoardMark { char magic[8]; char board[24]; };
extern "C" const __attribute__((section(".rodata_custom_desc"), used)) BoardMark wp_board_mark = {"WPBOARD", BOARD_ID};
static const size_t MARK_POS = 32 + 256;

namespace Ota {

String imageMismatch(const uint8_t *data, size_t len) {
  if (len < MARK_POS + sizeof(BoardMark)) return "Datei zu kurz";
  if (data[0] != 0xE9) return "keine gültige Firmware-Datei";
  BoardMark m;
  memcpy(&m, data + MARK_POS, sizeof(m));
  if (memcmp(m.magic, wp_board_mark.magic, sizeof(m.magic)) != 0) {
    // Abbilder bis 0.17.0 haben keine Kennung, die gab es nur für das 4848S040
    return strcmp(BOARD_ID, "4848s040") == 0 ? String("") : String("Firmware ohne Gerätekennung, nicht für " BOARD_NAME);
  }
  m.board[sizeof(m.board) - 1] = 0;
  if (strcmp(m.board, BOARD_ID) != 0) return String("Firmware ist für ein anderes Gerät (") + m.board + "), nicht für " BOARD_NAME;
  return "";
}

static const char *API_LATEST = "https://api.github.com/repos/" GITHUB_REPO "/releases/latest";
static const uint32_t CHECK_INTERVAL = 24UL * 3600UL * 1000UL;

enum State : uint8_t { IDLE, CHECKING, INSTALLING, FAILED };
static State state = IDLE;
static bool wantCheck = false, wantInstall = false;
static uint32_t lastCheck = 0;
static bool checkedOnce = false;
static String latest, notes, binUrl, binSha, published, error;
static size_t binSize = 0;
static int pct = -1;
static bool viaStore = false;       // Update liegt im ioBroker-Adapter bereit
static uint32_t storeWait = 0;      // auf Antwort oder Abbild vom Adapter warten seit

static void secureClient(NetworkClientSecure &c) {
  c.setCACertBundle(ca_bundle_start, ca_bundle_end - ca_bundle_start);
  c.setHandshakeTimeout(30);
}

// Fehlertext inkl. TLS-Grund, z. B. "HTTP -1 (TLS: X509 - Certificate verification failed)"
static String httpError(const char *what, int code, NetworkClientSecure &c) {
  String e = String(what) + ": " + HTTPClient::errorToString(code);
  if (code < 0) {
    char buf[100] = "";
    if (c.lastError(buf, sizeof(buf)) && buf[0]) e += String(" (TLS: ") + buf + ")";
  }
  e += " – intern frei " + String(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) >> 10) + " kB";
  return e;
}

// Download-Adresse auflösen: github.com antwortet mit 302 auf den Speicher-Server.
// Bewusst von Hand statt über HTTPClient-Weiterleitung, damit jede Verbindung frisch aufgebaut wird.
static bool resolveRedirect(const String &url, String &out) {
  NetworkClientSecure client;
  secureClient(client);
  HTTPClient http;
  http.setUserAgent(FW_NAME "/" FW_VERSION);
  http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
  const char *hdrs[] = {"Location"};
  http.collectHeaders(hdrs, 1);
  if (!http.begin(client, url)) { error = "Verbindung fehlgeschlagen"; return false; }
  int code = http.GET();
  if (code == 301 || code == 302 || code == 303 || code == 307 || code == 308) {
    out = http.header("Location");
    http.end();
    if (!out.length()) { error = "Weiterleitung ohne Ziel"; return false; }
    return true;
  }
  if (code == 200) { out = url; http.end(); return true; }   // keine Weiterleitung
  error = httpError("GitHub", code, client);
  http.end();
  return false;
}

int compareVersions(const String &a, const String &b) {
  int pa[3] = {0}, pb[3] = {0};
  sscanf(a.c_str() + (a.startsWith("v") ? 1 : 0), "%d.%d.%d", &pa[0], &pa[1], &pa[2]);
  sscanf(b.c_str() + (b.startsWith("v") ? 1 : 0), "%d.%d.%d", &pb[0], &pb[1], &pb[2]);
  for (int i = 0; i < 3; i++)
    if (pa[i] != pb[i]) return pa[i] - pb[i];
  return 0;
}

static bool checkOnce() {
  state = CHECKING;
  error = "";
  NetworkClientSecure client;
  secureClient(client);
  HTTPClient http;
  http.setUserAgent(FW_NAME "/" FW_VERSION);
  http.useHTTP10(true);   // ohne Chunked-Encoding, Antwort kommt am Stück
  if (!http.begin(client, API_LATEST)) { error = "Verbindung fehlgeschlagen"; return false; }
  http.addHeader("Accept", "application/vnd.github+json");
  int code = http.GET();
  if (code != 200) {
    error = code == 404 ? String("noch kein Release vorhanden") : httpError("GitHub", code, client);
    http.end();
    return false;
  }
  // nur die benötigten Felder einlesen
  JsonDocument filter;
  filter["tag_name"] = true;
  filter["body"] = true;
  filter["published_at"] = true;
  filter["assets"][0]["name"] = true;
  filter["assets"][0]["browser_download_url"] = true;
  filter["assets"][0]["size"] = true;
  filter["assets"][0]["digest"] = true;
  // Antwort erst komplett einlesen: direkt aus dem TLS-Stream zu parsen bricht ab,
  // sobald GitHub mal länger als die Stream-Wartezeit (1 s) nichts schickt
  int len = http.getSize();
  size_t cap = len > 0 ? (size_t)len : 64 * 1024;
  if (cap > 256 * 1024) { http.end(); error = "Antwort zu groß"; return false; }
  char *buf = (char *)heap_caps_malloc(cap + 1, MALLOC_CAP_SPIRAM);
  if (!buf) { http.end(); error = "kein Speicher für die Antwort"; return false; }
  NetworkClient *s = http.getStreamPtr();
  size_t got = 0;
  uint32_t last = millis();
  while (got < cap && millis() - last < 15000) {
    int n = s->available();
    if (n > 0) {
      n = s->read((uint8_t *)buf + got, min((size_t)n, cap - got));
      if (n > 0) { got += n; last = millis(); }
    } else if (!s->connected()) {
      break;
    } else {
      delay(5);
    }
  }
  http.end();
  buf[got] = 0;
  if (len > 0 && got < (size_t)len) {
    heap_caps_free(buf);
    error = "Antwort unvollständig (" + String(got) + " von " + String(len) + " Bytes)";
    return false;
  }
  JsonDocument d;
  DeserializationError e = deserializeJson(d, buf, got, DeserializationOption::Filter(filter));
  heap_caps_free(buf);
  if (e) { error = String("Antwort unlesbar: ") + e.c_str(); return false; }

  viaStore = false;
  String tag = d["tag_name"] | "";
  latest = tag.startsWith("v") ? tag.substring(1) : tag;
  notes = d["body"] | "";
  if (notes.length() > 600) notes = notes.substring(0, 600) + " …";
  published = d["published_at"] | "";
  binUrl = binSha = "";
  binSize = 0;
  String want = FW_FILE "-" + latest + ".bin";
  for (JsonObject a : d["assets"].as<JsonArray>()) {
    if (want == (const char *)(a["name"] | "")) {
      binUrl = a["browser_download_url"] | "";
      binSize = a["size"] | 0;
      String dg = a["digest"] | "";
      if (dg.startsWith("sha256:")) binSha = dg.substring(7);
    }
  }
  if (!binUrl.length()) error = "Release " + tag + " enthält keine " + want;
  checkedOnce = true;
  Serial.printf("[ota] neueste Version %s (installiert %s)\n", latest.c_str(), FW_VERSION);
  return true;
}

// bis zu drei Versuche, Fehler bei GitHub oder im WLAN sind oft nur kurz
static bool doCheck() {
  for (int i = 0; i < 3; i++) {
    if (i) {
      Serial.printf("[ota] Prüfung fehlgeschlagen (%s), neuer Versuch\n", error.c_str());
      delay(1000);
    }
    if (checkOnce()) return true;
  }
  return false;
}

static bool doInstall() {
  if (!binUrl.length()) { error = "keine Update-Datei bekannt – erst prüfen"; return false; }
  state = INSTALLING;
  error = "";
  pct = 0;
  Gui::progress("Update auf " + latest, 0);
  Serial.printf("[ota] lade %s\n", binUrl.c_str());
  String dl;
  if (!resolveRedirect(binUrl, dl)) return false;
  Serial.printf("[ota] Download-Server: %s\n", dl.substring(0, dl.indexOf('/', 8)).c_str());

  NetworkClientSecure client;
  secureClient(client);
  HTTPClient http;
  http.setUserAgent(FW_NAME "/" FW_VERSION);
  http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
  if (!http.begin(client, dl)) { error = "Verbindung fehlgeschlagen"; return false; }
  int code = http.GET();
  if (code != 200) { error = httpError("Download", code, client); http.end(); return false; }
  int len = http.getSize();
  if (len <= 0) len = binSize;
  if (len <= 0 || !Update.begin(len)) {
    error = "Update.begin: " + String(Update.errorString());
    http.end();
    return false;
  }

  mbedtls_sha256_context sha;
  mbedtls_sha256_init(&sha);
  mbedtls_sha256_starts(&sha, 0);
  WiFiClient *s = http.getStreamPtr();
  uint8_t *buf = (uint8_t *)malloc(4096);
  size_t done = 0;
  uint32_t lastData = millis();
  int lastShown = -1;
  while (done < (size_t)len && buf) {
    size_t avail = s->available();
    if (!avail || (!done && avail < IMAGE_HEAD && (size_t)len >= IMAGE_HEAD)) {   // erster Block muss die Gerätekennung enthalten
      if (!http.connected() || millis() - lastData > 20000) break;
      delay(5);
      continue;
    }
    size_t n = s->readBytes(buf, min(avail, (size_t)4096));
    if (!n) continue;
    lastData = millis();
    mbedtls_sha256_update(&sha, buf, n);
    if (!done) {
      error = imageMismatch(buf, n);
      if (error.length()) break;
    }
    if (Update.write(buf, n) != n) { error = "Schreiben: " + String(Update.errorString()); break; }
    done += n;
    pct = done * 100 / len;
    if (pct / 2 != lastShown) { lastShown = pct / 2; Gui::progress("Update auf " + latest, pct); }
  }
  free(buf);
  http.end();
  uint8_t hash[32];
  mbedtls_sha256_finish(&sha, hash);
  mbedtls_sha256_free(&sha);

  if (!error.length() && done != (size_t)len) error = "Download abgebrochen (" + String(done) + " von " + String(len) + " Bytes)";
  if (!error.length() && binSha.length()) {
    char hex[65];
    for (int i = 0; i < 32; i++) sprintf(hex + i * 2, "%02x", hash[i]);
    if (binSha != hex) error = "Prüfsumme stimmt nicht – Update verworfen";
  }
  if (error.length()) {
    Update.abort();
    return false;
  }
  if (!Update.end(true)) { error = "Update.end: " + String(Update.errorString()); return false; }
  Events::add("Firmware %s aus GitHub installiert", latest.c_str());
  Gui::progress("Update fertig – Neustart", 100);
  Serial.println("[ota] fertig, Neustart");
  delay(800);
  ESP.restart();
  return true;
}

// ---------------- Update von der SD-Karte ----------------
struct SdBin { String path, version; size_t size; };
static std::vector<SdBin> sdBins;
static bool wantSd = false;
static String sdInstallPath;
static uint32_t lastSdScan = 0;
static bool lastMounted = false;

static String versionFromName(const String &n) {
  for (int i = 0; i < (int)n.length(); i++) {
    if (!isdigit((unsigned char)n[i])) continue;
    int a, b, c, len = 0;
    if (sscanf(n.c_str() + i, "%d.%d.%d%n", &a, &b, &c, &len) == 3 && len > 0) return n.substring(i, i + len);
  }
  return "";
}

static void scanDir(const char *dir) {
  File d = SD.open(dir);
  if (!d || !d.isDirectory()) return;
  for (File f = d.openNextFile(); f; f = d.openNextFile()) {
    if (f.isDirectory()) continue;
    String n = f.name();
    n = n.substring(n.lastIndexOf('/') + 1);
    String l = n;
    l.toLowerCase();
    // nur App-Abbilder: das factory-Abbild enthält Bootloader und Partitionstabelle
    String mine = FW_FILE;
    mine.toLowerCase();
    if (!l.endsWith(".bin") || l.indexOf("factory") >= 0 || l.indexOf(mine) < 0) continue;
    String v = versionFromName(n);
    if (!v.length()) continue;
    String path = String(dir) + (strcmp(dir, "/") ? "/" : "") + n;
    sdBins.push_back({path, v, f.size()});
  }
}

void sdScan() {
  sdBins.clear();
  lastSdScan = millis();
  if (!Sd::mounted()) return;
  scanDir("/");
  scanDir(SD_DIR);
}

void sdList(JsonArray a) {
  for (auto &b : sdBins) {
    JsonObject o = a.add<JsonObject>();
    o["path"] = b.path;
    o["version"] = b.version;
    o["size"] = b.size;
    o["newer"] = compareVersions(b.version, FW_VERSION) > 0;
    o["verified"] = SD.exists(b.path + ".sha256");
  }
}

static const SdBin *sdBest() {
  const SdBin *best = nullptr;
  for (auto &b : sdBins)
    if (!best || compareVersions(b.version, best->version) > 0) best = &b;
  return best;
}

bool sdAvailable() {
  const SdBin *b = sdBest();
  return b && compareVersions(b->version, FW_VERSION) > 0;
}
String sdVersion() { const SdBin *b = sdBest(); return b ? b->version : String(""); }
String sdPath() { const SdBin *b = sdBest(); return b ? b->path : String(""); }
void requestSdInstall(const String &path) { sdInstallPath = path; wantSd = true; }

static bool doSdInstall(const String &path) {
  state = INSTALLING;
  error = "";
  pct = 0;
  if (!Sd::mounted()) { error = "keine SD-Karte"; return false; }
  File f = SD.open(path, FILE_READ);
  if (!f || f.isDirectory()) { error = "Datei nicht gefunden"; return false; }
  size_t len = f.size();
  if (f.peek() != 0xE9) { f.close(); error = "keine gültige Firmware-Datei"; return false; }
  // optionale Prüfsumme: <datei>.sha256 mit 64 Hex-Zeichen
  String want;
  File hf = SD.open(path + ".sha256");
  if (hf) {
    want = hf.readStringUntil(' ');
    want.trim();
    want = want.substring(0, 64);
    want.toLowerCase();
    hf.close();
  }
  String ver = versionFromName(path.substring(path.lastIndexOf('/') + 1));
  String title = "Update von SD-Karte" + (ver.length() ? " auf " + ver : String(""));
  Gui::progress(title, 0);
  if (!Update.begin(len)) { f.close(); error = "Update.begin: " + String(Update.errorString()); return false; }
  mbedtls_sha256_context sha;
  mbedtls_sha256_init(&sha);
  mbedtls_sha256_starts(&sha, 0);
  uint8_t *buf = (uint8_t *)malloc(4096);
  size_t done = 0;
  int lastShown = -1;
  while (buf && done < len) {
    int n = f.read(buf, 4096);
    if (n <= 0) { error = "Lesefehler auf der SD-Karte"; break; }
    if (!done) {
      error = imageMismatch(buf, n);
      if (error.length()) break;
    }
    mbedtls_sha256_update(&sha, buf, n);
    if (Update.write(buf, n) != (size_t)n) { error = "Schreiben: " + String(Update.errorString()); break; }
    done += n;
    pct = done * 100 / len;
    if (pct / 2 != lastShown) { lastShown = pct / 2; Gui::progress(title, pct); }
  }
  free(buf);
  f.close();
  uint8_t hash[32];
  mbedtls_sha256_finish(&sha, hash);
  mbedtls_sha256_free(&sha);
  if (!buf) error = "kein Speicher";
  if (!error.length() && want.length() == 64) {
    char hex[65];
    for (int i = 0; i < 32; i++) sprintf(hex + i * 2, "%02x", hash[i]);
    if (want != hex) error = "Prüfsumme stimmt nicht – Update verworfen";
  }
  if (error.length()) { Update.abort(); return false; }
  // Update.end prüft zusätzlich die im Abbild enthaltene Prüfsumme
  if (!Update.end(true)) { error = "Update.end: " + String(Update.errorString()); return false; }
  Events::add("Firmware %s von SD-Karte installiert", ver.c_str());
  Gui::progress("Update fertig – Neustart", 100);
  delay(800);
  ESP.restart();
  return true;
}

void begin() {}

void offer(const String &version, size_t size, const String &txt) {
  if (state == INSTALLING) return;
  if (state == CHECKING || state == FAILED) state = IDLE;
  storeWait = 0;
  checkedOnce = true;
  lastCheck = stampNow();
  error = "";
  if (!version.length()) {          // auf dem neuesten Stand
    if (viaStore || !latest.length()) { latest = FW_VERSION; notes = ""; }
    viaStore = false;
    return;
  }
  viaStore = true;
  latest = version;
  notes = txt;
  binSize = size;
  published = binUrl = binSha = "";
}

void offerFailed(const String &msg) {
  storeWait = 0;
  bool inst = state == INSTALLING;
  state = FAILED;
  error = msg;
  pct = -1;
  if (!inst) return;
  Gui::progress("", -1);
  Gui::toast("Update fehlgeschlagen: " + msg, 5000);
  Events::add("Online-Update fehlgeschlagen: %s", msg.c_str());
}

void uploadStarted() { storeWait = 0; }

void requestCheck() { wantCheck = true; }
void requestInstall() { wantInstall = true; }
bool available() { return latest.length() && compareVersions(latest, FW_VERSION) > 0 && (binUrl.length() || (viaStore && Store::firmware())); }
String latestVersion() { return latest; }
String releaseNotes() { return notes; }
String lastError() { return error; }
bool busy() { return state == CHECKING || state == INSTALLING; }

void loop() {
  // SD-Karte: bei Änderung und alle 30 s nach Firmware-Dateien schauen (geht auch ohne Netz)
  if (Sd::mounted() != lastMounted || (Sd::mounted() && millis() - lastSdScan > 30000)) {
    lastMounted = Sd::mounted();
    sdScan();
  }
  if (wantSd) {
    wantSd = false;
    if (!doSdInstall(sdInstallPath)) {
      state = FAILED;
      pct = -1;
      Gui::progress("", -1);
      Gui::toast("Update fehlgeschlagen", 4000);
      Events::add("Update von SD-Karte fehlgeschlagen: %s", error.c_str());
    }
  }
  if (!Net::connected() || Net::apActive()) return;
  if (storeWait && millis() - storeWait > (state == INSTALLING ? 120000 : 30000)) offerFailed("ioBroker antwortet nicht");
  if (Store::firmware()) {   // der Adapter sucht und lädt: spart dem Panel die speicherhungrige HTTPS-Verbindung
    if (wantCheck) {
      wantCheck = false;
      state = CHECKING;
      storeWait = stampNow();
      Store::requestCheck();
    }
    if (wantInstall && viaStore) {
      wantInstall = false;
      state = INSTALLING;
      error = "";
      pct = 0;
      storeWait = stampNow();
      Gui::progress("Update auf " + latest, 0);
      Store::requestFirmware();
    }
  } else if (checkedOnce && !binUrl.length() && viaStore) {   // Angebot hinfällig, wieder selbst suchen
    viaStore = false;
    wantCheck = true;
  }
  // erste Prüfung 45 s nach dem Start (meldet sich ein Adapter, sieht der für uns nach), danach täglich
  if (!checkedOnce && !lastCheck && millis() > (Store::active() ? 120000 : 45000)) wantCheck = true;
  if (lastCheck && millis() - lastCheck > CHECK_INTERVAL) wantCheck = true;
  if (wantCheck) {
    wantCheck = false;
    lastCheck = stampNow();
    state = doCheck() ? IDLE : FAILED;
    if (state == FAILED) Serial.printf("[ota] Prüfung fehlgeschlagen: %s\n", error.c_str());
  }
  if (wantInstall) {
    wantInstall = false;
    if (!doInstall()) {
      state = FAILED;
      pct = -1;
      Gui::progress("", -1);
      Gui::toast("Update fehlgeschlagen", 4000);
      Serial.printf("[ota] Update fehlgeschlagen: %s\n", error.c_str());
      Events::add("Online-Update fehlgeschlagen: %s", error.c_str());
    }
  }
}

void toJson(JsonObject o) {
  static const char *ST[] = {"idle", "checking", "installing", "failed"};
  o["state"] = ST[state];
  o["current"] = FW_VERSION;
  o["repo"] = GITHUB_REPO;
  o["checked"] = checkedOnce;
  if (latest.length()) {
    o["latest"] = latest;
    o["available"] = available();
    o["via"] = viaStore ? "iobroker" : "github";
    o["notes"] = notes;
    o["published"] = published;
    o["size"] = binSize;
    o["verified"] = viaStore || binSha.length() > 0;   // der Adapter prüft die Prüfsumme selbst
  }
  if (pct >= 0) o["pct"] = pct;
  if (sdAvailable()) { o["sdVersion"] = sdVersion(); o["sdPath"] = sdPath(); }
  if (error.length()) o["error"] = error;
}

}  // namespace Ota
