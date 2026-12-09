#pragma once
#include <Arduino.h>
#include <map>
#include <functional>

// Zwischenspeicher für Datenpunkt-Werte (ioBroker-IDs oder "relay:N")
namespace Values {
  using Listener = std::function<void(const String &id, const String &val)>;

  void set(const String &id, const String &val, bool notify = true);
  bool has(const String &id);
  String get(const String &id, const String &def = "");
  void clear();
  size_t count();
  void onChange(Listener l);
  const std::map<String, String> &all();

  // Hilfen zur Auswertung
  bool isTrue(const String &v);              // true/1/on/an/ja
  bool toNumber(const String &v, double &out);
}
