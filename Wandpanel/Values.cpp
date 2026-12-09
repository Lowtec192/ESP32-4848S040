#include "Values.h"
#include <vector>

namespace Values {

static std::map<String, String> store;
static std::vector<Listener> listeners;

void set(const String &id, const String &val, bool notify) {
  auto it = store.find(id);
  if (it != store.end() && it->second == val) return;
  store[id] = val;
  if (notify)
    for (auto &l : listeners) l(id, val);
}

bool has(const String &id) { return store.count(id) > 0; }

String get(const String &id, const String &def) {
  auto it = store.find(id);
  return it == store.end() ? def : it->second;
}

void clear() { store.clear(); }
size_t count() { return store.size(); }
void onChange(Listener l) { listeners.push_back(l); }
const std::map<String, String> &all() { return store; }

bool isTrue(const String &v) {
  String s = v;
  s.trim();
  s.toLowerCase();
  if (s == "true" || s == "on" || s == "an" || s == "ja" || s == "yes") return true;
  double d;
  if (toNumber(s, d)) return d != 0;
  return false;
}

bool toNumber(const String &v, double &out) {
  String s = v;
  s.trim();
  s.replace(',', '.');
  if (!s.length()) return false;
  char *end = nullptr;
  out = strtod(s.c_str(), &end);
  return end && *end == '\0';
}

}  // namespace Values
