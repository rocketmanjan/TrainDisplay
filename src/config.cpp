#include "config.h"

#include <ArduinoJson.h>
#include <Preferences.h>

const char* const PRODUCT_KEYS[NUM_PRODUCTS] = {
    "nationalExpress", "national", "regionalExpress", "regional", "suburban",
    "subway",          "tram",     "bus",             "ferry",    "taxi"};

const char* const PRODUCT_LABELS[NUM_PRODUCTS] = {
    "ICE", "IC/EC", "RE", "RB", "S-Bahn", "U-Bahn", "Tram", "Bus", "Ferry", "Other"};

Config config;
static Preferences prefs;

// Each station is stored as a small JSON string under key "st<i>".
static String stationKey(size_t i) { return "st" + String(i); }

static String stationToJson(const Station& s) {
  JsonDocument d;
  d["id"] = s.id;
  d["name"] = s.name;
  d["prod"] = s.products;
  d["walk"] = s.walkMinutes;
  d["plat"] = s.platforms;
  JsonArray lines = d["lines"].to<JsonArray>();
  for (const auto& f : s.lines) {
    JsonArray pair = lines.add<JsonArray>();
    pair.add(f.line);
    pair.add(f.direction);
    pair.add(f.product);
  }
  JsonArray excl = d["excl"].to<JsonArray>();
  for (const auto& f : s.excludes) {
    JsonArray pair = excl.add<JsonArray>();
    pair.add(f.line);
    pair.add(f.direction);
  }
  String out;
  serializeJson(d, out);
  return out;
}

// legacyProducts/legacyWalk: values from older firmware where these were global.
static bool stationFromJson(const String& json, Station& s, uint16_t legacyProducts,
                            uint8_t legacyWalk) {
  JsonDocument d;
  if (deserializeJson(d, json)) return false;
  s.id = d["id"] | "";
  s.name = d["name"] | "";
  s.products = d["prod"] | legacyProducts;
  s.walkMinutes = d["walk"] | legacyWalk;
  s.platforms = d["plat"] | "";
  s.lines.clear();
  for (JsonArray pair : d["lines"].as<JsonArray>()) {
    s.lines.push_back({pair[0] | "", pair[1] | "", (int8_t)(pair[2] | -1)});
  }
  s.excludes.clear();
  for (JsonArray pair : d["excl"].as<JsonArray>()) {
    s.excludes.push_back({pair[0] | "", pair[1] | "", -1});
  }
  return s.id.length() > 0;
}

// Older firmware stored a single station in separate keys.
static void migrateSingleStation(uint16_t legacyProducts, uint8_t legacyWalk) {
  String id = prefs.getString("stId", "");
  if (id.isEmpty() || !config.stations.empty()) return;
  Station s;
  s.id = id;
  s.products = legacyProducts;
  s.walkMinutes = legacyWalk;
  s.name = prefs.getString("stName", "");
  String lines = prefs.getString("lines", "");
  int start = 0;
  while (start < (int)lines.length()) {
    int nl = lines.indexOf('\n', start);
    if (nl < 0) nl = lines.length();
    String rec = lines.substring(start, nl);
    int tab = rec.indexOf('\t');
    if (tab > 0) s.lines.push_back({rec.substring(0, tab), rec.substring(tab + 1), -1});
    start = nl + 1;
  }
  config.stations.push_back(s);
}

void loadConfig() {
  Config defaults;
  if (!prefs.begin("td", true)) return;  // namespace doesn't exist yet: keep defaults

  const uint16_t legacyProducts = prefs.getUShort("prod", Station().products);
  const uint8_t legacyWalk = prefs.getUChar("walk", 0);
  config.stations.clear();
  uint8_t count = prefs.getUChar("stCount", 0);
  for (uint8_t i = 0; i < count && i < MAX_STATIONS; i++) {
    Station s;
    if (stationFromJson(prefs.getString(stationKey(i).c_str(), ""), s, legacyProducts, legacyWalk)) config.stations.push_back(s);
  }
  migrateSingleStation(legacyProducts, legacyWalk);
  config.current = prefs.getUChar("stCur", 0);
  if (config.current >= config.stations.size()) config.current = 0;

  config.apiBase = prefs.getString("api", defaults.apiBase);
  if (config.apiBase.indexOf("transport.rest") >= 0) config.apiBase = defaults.apiBase;  // old API, shut down
  config.contact = prefs.getString("contact", defaults.contact);
  config.nightEnabled = prefs.getBool("night", defaults.nightEnabled);
  config.nightStart = prefs.getUChar("nStart", defaults.nightStart);
  config.nightEnd = prefs.getUChar("nEnd", defaults.nightEnd);
  config.brightness = prefs.getUChar("bright", defaults.brightness);
  config.updateUrl = prefs.getString("uUrl", "");
  config.updateUser = prefs.getString("uUser", "");
  config.updatePass = prefs.getString("uPass", "");
  prefs.end();
}

void saveConfig() {
  prefs.begin("td", false);
  uint8_t oldCount = prefs.getUChar("stCount", 0);
  for (size_t i = 0; i < config.stations.size(); i++) {
    prefs.putString(stationKey(i).c_str(), stationToJson(config.stations[i]));
  }
  for (size_t i = config.stations.size(); i < oldCount; i++) prefs.remove(stationKey(i).c_str());
  prefs.putUChar("stCount", config.stations.size());
  prefs.putUChar("stCur", config.current);
  // Drop legacy single-station keys once migrated.
  prefs.remove("stId");
  prefs.remove("stName");
  prefs.remove("lines");
  prefs.remove("prod");  // now per station
  prefs.remove("walk");

  prefs.putString("api", config.apiBase);
  prefs.putString("contact", config.contact);
  prefs.putBool("night", config.nightEnabled);
  prefs.putUChar("nStart", config.nightStart);
  prefs.putUChar("nEnd", config.nightEnd);
  prefs.putUChar("bright", config.brightness);
  prefs.putString("uUrl", config.updateUrl);
  prefs.putString("uUser", config.updateUser);
  prefs.putString("uPass", config.updatePass);
  prefs.end();
}

void saveCurrentStation() {
  prefs.begin("td", false);
  prefs.putUChar("stCur", config.current);
  prefs.end();
}

Station* currentStation() {
  if (config.stations.empty()) return nullptr;
  if (config.current >= config.stations.size()) config.current = 0;
  return &config.stations[config.current];
}

int productIndex(const char* key) {
  if (!key) return -1;
  for (int i = 0; i < NUM_PRODUCTS; i++) {
    if (strcmp(key, PRODUCT_KEYS[i]) == 0) return i;
  }
  return -1;
}
