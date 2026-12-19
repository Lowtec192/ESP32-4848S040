#include "Settings.h"
#include <Preferences.h>
#include <WiFi.h>

Settings settings;
static Preferences prefs;

String chipSuffix() {
  uint64_t mac = ESP.getEfuseMac();
  char buf[8];
  snprintf(buf, sizeof(buf), "%02x%02x%02x", (uint8_t)(mac >> 24), (uint8_t)(mac >> 32), (uint8_t)(mac >> 40));
  return String(buf);
}

String Settings::effectiveHostname() const {
  if (hostname.length()) return hostname;
  return "wandpanel-" + chipSuffix();
}

// Was das Gerät nicht hat, bleibt aus – auch wenn eine Einstellung (z. B. aus einer fremden Sicherung) es anfordert
void Settings::applyBoardLimits() {
  if (bounceLines > BOUNCE_MAX) bounceLines = BOUNCE_DEF;
  if (SCREEN_W != SCREEN_H) rotation &= 2;   // quer/hochkant wechseln ist nicht vorgesehen
  if (!HAS_RELAYS) relays = false;
  if (!HAS_BUZZER) { buzzerPin = -1; clickSound = false; }
  if (!HAS_SD) autoBackup = false;
  if (blFreq > BL_FREQ_MAX) blFreq = BL_FREQ_MAX;
}

void Settings::load() {
  prefs.begin("wp", true);
  name = prefs.getString("name", name);
  hostname = prefs.getString("host", hostname);
  ssid = prefs.getString("ssid", ssid);
  wifiPass = prefs.getString("wpass", wifiPass);
  ntp = prefs.getString("ntp", ntp);
  tz = prefs.getString("tz", tz);
  webUser = prefs.getString("wuser", webUser);
  webPass = prefs.getString("wweb", webPass);
  apiKey = prefs.getString("apikey", apiKey);
  menuPin = prefs.getString("mpin", menuPin);
  alarmPin = prefs.getString("apin", alarmPin);
  alarmPins = prefs.getString("apins", alarmPins);
  pinDots = prefs.getBool("pindots", pinDots);
  brightness = prefs.getUChar("bri", brightness);
  dimBrightness = prefs.getUChar("dimbri", dimBrightness);
  dimAfter = prefs.getUShort("dimaft", dimAfter);
  offAfter = prefs.getUShort("offaft", offAfter);
  homeAfter = prefs.getUShort("homeaft", homeAfter);
  rotation = prefs.getUChar("rot", rotation) & 3;
  decimalComma = prefs.getBool("dcomma", decimalComma);
  pclkMHz = constrain(prefs.getUChar("pclk", pclkMHz), PCLK_MIN, PCLK_MAX);
  bounceLines = prefs.getUChar("bounceL", bounceLines);
  if (bounceLines && SCREEN_H % bounceLines) bounceLines = BOUNCE_DEF;
  relays = prefs.getBool("relays", relays);
  relayInvert = prefs.getBool("relinv", relayInvert);
  buzzerPin = prefs.getChar("bzpin", buzzerPin);
  buzzerPassive = prefs.getBool("bzpas", buzzerPassive);
  clickSound = prefs.getBool("click", clickSound);
  autoBackup = prefs.getBool("autobak", autoBackup);
  wifiFile = prefs.getBool("wififile", wifiFile);
  blFreq = prefs.getUShort("blfreq", blFreq);
  blMin = prefs.getUChar("blmin", blMin);
  blMax = prefs.getUChar("blmax", blMax);
  blFade = prefs.getBool("blfade", blFade);
  palmAction = prefs.getString("palm", palmAction);
  palmPage = prefs.getUChar("palmpg", palmPage);
  palmActions = prefs.getString("palmact", palmActions);
  palmPoints = prefs.getUChar("palmpts", palmPoints);
  palmSize = prefs.getUShort("palmsz", palmSize);
  mxEnabled = prefs.getBool("mxon", mxEnabled);
  mxBroadcast = prefs.getBool("mxbc", mxBroadcast);
  mxNet = prefs.getString("mxnet", mxNet);
  mxGroup = prefs.getString("mxgrp", mxGroup);
  mxDur = prefs.getUShort("mxdur", mxDur);
  mxSpeed = prefs.getUShort("mxspd", mxSpeed);
  mxDensity = prefs.getUChar("mxdens", mxDensity);
  mxColor = prefs.getString("mxcol", mxColor);
  mxText = prefs.getString("mxtxt", mxText);
  mxSize = prefs.getUChar("mxsize", mxSize);
  uiBg = prefs.getBool("uibg", uiBg);
  uiChange = prefs.getUShort("uichg", uiChange);
  uiBlur = prefs.getUChar("uiblur", uiBlur);
  uiGray = prefs.getBool("uigray", uiGray);
  uiTrans = prefs.getUChar("uitr", uiTrans);
  uiPin = prefs.getString("uipin", uiPin);
  pxOn = prefs.getBool("pxon", pxOn);
  pxChange = prefs.getUShort("pxchg", pxChange);
  pxBlur = prefs.getUChar("pxblur", pxBlur);
  pxGray = prefs.getBool("pxgray", pxGray);
  pxDark = prefs.getUChar("pxdark", pxDark);
  prefs.end();
  applyBoardLimits();
}

void Settings::save() {
  prefs.begin("wp", false);
  prefs.putString("name", name);
  prefs.putString("host", hostname);
  prefs.putString("ssid", ssid);
  prefs.putString("wpass", wifiPass);
  prefs.putString("ntp", ntp);
  prefs.putString("tz", tz);
  prefs.putString("wuser", webUser);
  prefs.putString("wweb", webPass);
  prefs.putString("apikey", apiKey);
  prefs.putString("mpin", menuPin);
  prefs.putString("apin", alarmPin);
  prefs.putString("apins", alarmPins);
  prefs.putBool("pindots", pinDots);
  prefs.putUChar("bri", brightness);
  prefs.putUChar("dimbri", dimBrightness);
  prefs.putUShort("dimaft", dimAfter);
  prefs.putUShort("offaft", offAfter);
  prefs.putUShort("homeaft", homeAfter);
  prefs.putUChar("rot", rotation);
  prefs.putBool("dcomma", decimalComma);
  prefs.putUChar("pclk", pclkMHz);
  prefs.putUChar("bounceL", bounceLines);
  prefs.putBool("relays", relays);
  prefs.putBool("relinv", relayInvert);
  prefs.putChar("bzpin", buzzerPin);
  prefs.putBool("bzpas", buzzerPassive);
  prefs.putBool("click", clickSound);
  prefs.putBool("autobak", autoBackup);
  prefs.putBool("wififile", wifiFile);
  prefs.putUShort("blfreq", blFreq);
  prefs.putUChar("blmin", blMin);
  prefs.putUChar("blmax", blMax);
  prefs.putBool("blfade", blFade);
  prefs.putString("palm", palmAction);
  prefs.putUChar("palmpg", palmPage);
  prefs.putString("palmact", palmActions);
  prefs.putUChar("palmpts", palmPoints);
  prefs.putUShort("palmsz", palmSize);
  prefs.putBool("mxon", mxEnabled);
  prefs.putBool("mxbc", mxBroadcast);
  prefs.putString("mxnet", mxNet);
  prefs.putString("mxgrp", mxGroup);
  prefs.putUShort("mxdur", mxDur);
  prefs.putUShort("mxspd", mxSpeed);
  prefs.putUChar("mxdens", mxDensity);
  prefs.putString("mxcol", mxColor);
  prefs.putString("mxtxt", mxText);
  prefs.putUChar("mxsize", mxSize);
  prefs.putBool("uibg", uiBg);
  prefs.putUShort("uichg", uiChange);
  prefs.putUChar("uiblur", uiBlur);
  prefs.putBool("uigray", uiGray);
  prefs.putUChar("uitr", uiTrans);
  prefs.putString("uipin", uiPin);
  prefs.putBool("pxon", pxOn);
  prefs.putUShort("pxchg", pxChange);
  prefs.putUChar("pxblur", pxBlur);
  prefs.putBool("pxgray", pxGray);
  prefs.putUChar("pxdark", pxDark);
  prefs.end();
}

void Settings::toJson(JsonObject o, bool withSecrets) const {
  o["name"] = name;
  o["hostname"] = hostname;
  o["hostnameDefault"] = "wandpanel-" + chipSuffix();
  o["ssid"] = ssid;
  o["ntp"] = ntp;
  o["tz"] = tz;
  o["webUser"] = webUser;
  o["brightness"] = brightness;
  o["dimBrightness"] = dimBrightness;
  o["dimAfter"] = dimAfter;
  o["offAfter"] = offAfter;
  o["homeAfter"] = homeAfter;
  o["rotation"] = rotation;
  o["decimalComma"] = decimalComma;
  o["pclkMHz"] = pclkMHz;
  o["bounceLines"] = bounceLines;
  o["relays"] = relays;
  o["relayInvert"] = relayInvert;
  o["buzzerPin"] = buzzerPin;
  o["buzzerPassive"] = buzzerPassive;
  o["clickSound"] = clickSound;
  o["autoBackup"] = autoBackup;
  o["wifiFile"] = wifiFile;
  o["blFreq"] = blFreq;
  o["blMin"] = blMin;
  o["blMax"] = blMax;
  o["blFade"] = blFade;
  o["palmAction"] = palmAction;
  o["palmPage"] = palmPage;
  o["palmActions"] = palmActions;
  o["palmPoints"] = palmPoints;
  o["palmSize"] = palmSize;
  o["mxEnabled"] = mxEnabled;
  o["mxBroadcast"] = mxBroadcast;
  o["mxNet"] = mxNet;
  o["mxGroup"] = mxGroup;
  o["mxDur"] = mxDur;
  o["mxSpeed"] = mxSpeed;
  o["mxDensity"] = mxDensity;
  o["mxColor"] = mxColor;
  o["mxText"] = mxText;
  o["mxSize"] = mxSize;
  o["uiBg"] = uiBg;
  o["uiChange"] = uiChange;
  o["uiBlur"] = uiBlur;
  o["uiGray"] = uiGray;
  o["uiTrans"] = uiTrans;
  o["uiPin"] = uiPin;
  o["pxOn"] = pxOn;
  o["pxChange"] = pxChange;
  o["pxBlur"] = pxBlur;
  o["pxGray"] = pxGray;
  o["pxDark"] = pxDark;
  // Passwörter werden nie ausgeliefert, nur ob eins gesetzt ist
  o["wifiPassSet"] = wifiPass.length() > 0;
  o["webPassSet"] = webPass.length() > 0;
  o["apiKeySet"] = apiKey.length() > 0;
  o["menuPinSet"] = menuPin.length() > 0;
  o["alarmPinSet"] = alarmPin.length() > 0;
  o["pinDots"] = pinDots;
  if (withSecrets) {   // nur für die Sicherung auf der SD-Karte
    o["apiKey"] = apiKey;
    o["wifiPass"] = wifiPass;
    o["webPass"] = webPass;
    o["menuPin"] = menuPin;
    o["alarmPin"] = alarmPin;
    JsonDocument pins;
    if (!deserializeJson(pins, alarmPins)) o["alarmPins"] = pins;
  }
}

template <typename T>
static bool takeNum(JsonObjectConst o, const char *k, T &dst, long lo, long hi) {
  if (!o[k].is<long>() && !o[k].is<double>()) return false;
  long v = o[k].as<long>();
  if (v < lo) v = lo;
  if (v > hi) v = hi;
  dst = (T)v;
  return true;
}

static bool takeStr(JsonObjectConst o, const char *k, String &dst) {
  if (!o[k].is<const char *>()) return false;
  dst = o[k].as<const char *>();
  dst.trim();
  return true;
}

bool Settings::fromJson(JsonObjectConst o) {
  bool netChanged = false;
  String s;
  takeStr(o, "name", name);
  if (takeStr(o, "hostname", s) && s != hostname) { hostname = s; netChanged = true; }
  if (takeStr(o, "ssid", s) && s != ssid) { ssid = s; netChanged = true; }
  // Passwortfelder: nur übernehmen wenn mitgeschickt (leerer String = löschen)
  if (o["wifiPass"].is<const char *>()) { wifiPass = o["wifiPass"].as<const char *>(); netChanged = true; }
  if (o["webPass"].is<const char *>()) webPass = o["webPass"].as<const char *>();
  if (o["apiKey"].is<const char *>()) apiKey = o["apiKey"].as<const char *>();
  auto takePin = [&](const char *k, String &dst) {
    if (!o[k].is<const char *>()) return;
    String p = o[k].as<const char *>();
    bool ok = p.length() <= 8;
    for (char ch : p) ok &= isdigit((unsigned char)ch);
    if (ok) dst = p;   // nur Ziffern, leer = aus
  };
  takePin("menuPin", menuPin);
  takePin("alarmPin", alarmPin);
  if (o["alarmPins"].is<JsonObjectConst>()) {   // nur aus einer Sicherung
    alarmPins = "";
    serializeJson(o["alarmPins"], alarmPins);
  }
  if (o["pinDots"].is<bool>()) pinDots = o["pinDots"];
  takeStr(o, "webUser", webUser);
  if (!webUser.length()) webUser = "admin";
  takeStr(o, "ntp", ntp);
  takeStr(o, "tz", tz);
  takeNum(o, "brightness", brightness, 5, 100);
  takeNum(o, "dimBrightness", dimBrightness, 0, 100);
  takeNum(o, "dimAfter", dimAfter, 0, 3600);
  takeNum(o, "offAfter", offAfter, 0, 36000);
  takeNum(o, "homeAfter", homeAfter, 0, 3600);
  takeNum(o, "rotation", rotation, 0, 3);
  if (o["decimalComma"].is<bool>()) decimalComma = o["decimalComma"];
  uint8_t oldP = pclkMHz;
  uint8_t oldB = bounceLines;
  takeNum(o, "pclkMHz", pclkMHz, PCLK_MIN, PCLK_MAX);
  takeNum(o, "bounceLines", bounceLines, 0, BOUNCE_MAX);
  if (bounceLines && SCREEN_H % bounceLines) bounceLines = BOUNCE_DEF;
  displayRestartNeeded = (oldP != pclkMHz) || (oldB != bounceLines);
  if (o["relays"].is<bool>()) relays = o["relays"];
  if (o["relayInvert"].is<bool>()) relayInvert = o["relayInvert"];
  if (o["buzzerPin"].is<int>()) {
    int p = o["buzzerPin"];
    buzzerPin = (p == 1 || p == 2 || p == 40) ? p : -1;   // nur freie Pins (Relais-Pins der Variante ohne Relais)
  }
  if (o["buzzerPassive"].is<bool>()) buzzerPassive = o["buzzerPassive"];
  if (o["clickSound"].is<bool>()) clickSound = o["clickSound"];
  if (o["autoBackup"].is<bool>()) autoBackup = o["autoBackup"];
  if (o["wifiFile"].is<bool>()) wifiFile = o["wifiFile"];
  takeNum(o, "blFreq", blFreq, 50, BL_FREQ_MAX);
  takeNum(o, "blMin", blMin, 0, 90);
  takeNum(o, "blMax", blMax, 10, 100);
  if (blMax <= blMin) blMax = min(100, blMin + 10);
  if (o["blFade"].is<bool>()) blFade = o["blFade"];
  takeStr(o, "palmAction", palmAction);
  takeNum(o, "palmPage", palmPage, 1, 20);
  if (o["palmActions"].is<const char *>()) palmActions = String(o["palmActions"].as<const char *>()).substring(0, 1000);
  takeNum(o, "palmPoints", palmPoints, 2, 5);
  takeNum(o, "palmSize", palmSize, 0, 2000);
  if (o["mxEnabled"].is<bool>()) mxEnabled = o["mxEnabled"];
  if (o["mxBroadcast"].is<bool>()) mxBroadcast = o["mxBroadcast"];
  if (takeStr(o, "mxNet", s)) mxNet = s.substring(0, 24);
  if (takeStr(o, "mxGroup", s)) mxGroup = s.substring(0, 24);
  takeNum(o, "mxDur", mxDur, 0, 36000);
  takeNum(o, "mxSpeed", mxSpeed, 25, 400);
  takeNum(o, "mxDensity", mxDensity, 1, 100);
  takeNum(o, "mxSize", mxSize, 0, 2);
  if (o["uiBg"].is<bool>()) uiBg = o["uiBg"];
  if (o["uiGray"].is<bool>()) uiGray = o["uiGray"];
  takeNum(o, "uiChange", uiChange, 0, 1440);
  takeNum(o, "uiBlur", uiBlur, 0, 10);
  takeNum(o, "uiTrans", uiTrans, 0, 100);
  if (o["pxOn"].is<bool>()) pxOn = o["pxOn"];
  if (o["pxGray"].is<bool>()) pxGray = o["pxGray"];
  takeNum(o, "pxChange", pxChange, 0, 10080);
  takeNum(o, "pxBlur", pxBlur, 0, 10);
  takeNum(o, "pxDark", pxDark, 0, 80);
  if (takeStr(o, "uiPin", s)) {   // nur a-z, 0-9, höchstens 32 Zeichen
    bool ok = s.length() <= 32;
    for (char c : s) ok = ok && isalnum((unsigned char)c);
    if (ok) uiPin = s;
  }
  if (takeStr(o, "mxColor", s) && s.length() == 7 && s[0] == '#') mxColor = s;
  if (o["mxText"].is<const char *>()) {
    s = o["mxText"].as<const char *>();
    while (s.length() > 32) s.remove(s.length() - 1);   // höchstens 32 Byte (ggf. halbes Zeichen kappen)
    while (s.length() && ((uint8_t)s[s.length() - 1] & 0xC0) == 0xC0) s.remove(s.length() - 1);
    mxText = s;
  }
  applyBoardLimits();
  return netChanged;
}
