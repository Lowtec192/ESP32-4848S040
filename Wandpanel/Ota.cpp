#include "Ota.h"
#include "config.h"
#include "Gui.h"
#include "Net.h"
#include <WiFi.h>
#include <NetworkClientSecure.h>
#include <HTTPClient.h>
#include <Update.h>
#include <mbedtls/sha256.h>
#include <esp_heap_caps.h>

// Zertifikatsbündel aus dem ESP-IDF (dieselben Stammzertifikate wie im Browser)
extern const uint8_t ca_bundle_start[] asm("_binary_x509_crt_bundle_start");
extern const uint8_t ca_bundle_end[] asm("_binary_x509_crt_bundle_end");

namespace Ota {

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

  String tag = d["tag_name"] | "";
  latest = tag.startsWith("v") ? tag.substring(1) : tag;
  notes = d["body"] | "";
  if (notes.length() > 600) notes = notes.substring(0, 600) + " …";
  published = d["published_at"] | "";
  binUrl = binSha = "";
  binSize = 0;
  String want = "Wandpanel-" + latest + ".bin";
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
    if (!avail) {
      if (!http.connected() || millis() - lastData > 20000) break;
      delay(5);
      continue;
    }
    size_t n = s->readBytes(buf, min(avail, (size_t)4096));
    if (!n) continue;
    lastData = millis();
    mbedtls_sha256_update(&sha, buf, n);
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
  Gui::progress("Update fertig – Neustart", 100);
  Serial.println("[ota] fertig, Neustart");
  delay(800);
  ESP.restart();
  return true;
}

void begin() {}

void requestCheck() { wantCheck = true; }
void requestInstall() { wantInstall = true; }
bool available() { return latest.length() && compareVersions(latest, FW_VERSION) > 0 && binUrl.length(); }
String latestVersion() { return latest; }
String releaseNotes() { return notes; }
String lastError() { return error; }
bool busy() { return state == CHECKING || state == INSTALLING; }

void loop() {
  if (!Net::connected() || Net::apActive()) return;
  // erste Prüfung 30 s nach dem Start, danach täglich
  if (!checkedOnce && !lastCheck && millis() > 30000) wantCheck = true;
  if (lastCheck && millis() - lastCheck > CHECK_INTERVAL) wantCheck = true;
  if (wantCheck) {
    wantCheck = false;
    lastCheck = millis() | 1;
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
    o["available"] = compareVersions(latest, FW_VERSION) > 0 && binUrl.length();
    o["notes"] = notes;
    o["published"] = published;
    o["size"] = binSize;
    o["verified"] = binSha.length() > 0;
  }
  if (pct >= 0) o["pct"] = pct;
  if (error.length()) o["error"] = error;
}

}  // namespace Ota
