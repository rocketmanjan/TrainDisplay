#pragma once
#include <Arduino.h>

#include <vector>

constexpr size_t MAX_STATIONS = 8;
constexpr size_t MAX_LINE_FILTERS = 24;

// Show only departures of this line; empty direction = all directions.
struct LineFilter {
  String line;
  String direction;
  int8_t product;  // transport type of the line if known (narrows the API request), else -1

  LineFilter(const String& l = "", const String& d = "", int8_t p = -1)
      : line(l), direction(d), product(p) {}
};

struct Station {
  String id;
  String name;
  std::vector<LineFilter> lines;     // empty = show all lines
  std::vector<LineFilter> excludes;  // hide these; empty line or direction = any
  uint16_t products = 0x3FF;      // bit i = PRODUCT_KEYS[i] shown
  uint8_t walkMinutes = 0;        // hide departures you can't reach in time
  String platforms;               // comma-separated, e.g. "1,2"; empty = all
};

// Transport product categories, in bitmask order.
constexpr int NUM_PRODUCTS = 10;  // Station::products default 0x3FF = all
extern const char* const PRODUCT_KEYS[NUM_PRODUCTS];
extern const char* const PRODUCT_LABELS[NUM_PRODUCTS];

struct Config {
  std::vector<Station> stations;
  uint8_t current = 0;                           // index into stations
  String apiBase = "https://api.transitous.org";
  String contact;                                // e-mail/URL sent in the User-Agent (API policy)
  bool nightEnabled = false;
  uint8_t nightStart = 23;                       // hour, local time
  uint8_t nightEnd = 6;
  uint8_t brightness = 200;                      // 0..255
  String updateUrl;                              // folder with <board>.txt/.bin; empty = no updates
  String updateUser;                             // HTTP basic auth
  String updatePass;
};

extern Config config;

void loadConfig();
void saveConfig();
void saveCurrentStation();     // persist only config.current (cheap, used by the buttons)
Station* currentStation();     // nullptr if no station is configured
int productIndex(const char* key);  // -1 if unknown
