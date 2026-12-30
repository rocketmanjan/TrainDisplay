// Client for the Transitous public transport API (MOTIS 2): https://transitous.org/api/
// Usage policy: non-commercial, light use, User-Agent with app name/version/contact,
// attribution to https://transitous.org/sources/.

#include "api.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>

#include <algorithm>
#include <memory>

#include "config.h"

#ifndef FW_VERSION
#define FW_VERSION "dev"
#endif

// ---------------------------------------------------------------- helpers

static int64_t daysFromCivil(int y, int m, int d) {
  y -= m <= 2;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = (unsigned)(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + (int64_t)doe - 719468;
}

time_t parseIsoTime(const char* s) {
  if (!s) return 0;
  int Y, M, D, h, mi, se;
  if (sscanf(s, "%4d-%2d-%2dT%2d:%2d:%2d", &Y, &M, &D, &h, &mi, &se) != 6) return 0;
  const char* p = s + 19;
  if (*p == '.') {
    p++;
    while (isdigit((unsigned char)*p)) p++;
  }
  long offset = 0;  // 'Z' or no suffix -> UTC
  if (*p == '+' || *p == '-') {
    int oh = 0, om = 0;
    sscanf(p + 1, "%2d:%2d", &oh, &om);
    offset = (oh * 3600L + om * 60L) * (*p == '-' ? -1 : 1);
  }
  return (time_t)(daysFromCivil(Y, M, D) * 86400LL + h * 3600L + mi * 60L + se - offset);
}

static String urlEncode(const String& s) {
  static const char hex[] = "0123456789ABCDEF";
  String out;
  out.reserve(s.length() * 3);
  for (size_t i = 0; i < s.length(); i++) {
    uint8_t c = s[i];
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
      out += (char)c;
    } else {
      out += '%';
      out += hex[c >> 4];
      out += hex[c & 15];
    }
  }
  return out;
}

static String userAgent() {
  String ua = "TrainDisplay/" FW_VERSION " (ESP32 departure board";
  if (config.contact.length()) ua += "; " + config.contact;
  ua += ")";
  return ua;
}

// GET a URL and stream-parse the JSON body through a filter (keeps RAM use small).
static bool getJson(const String& url, JsonDocument& doc, const JsonDocument& filter,
                    String& error) {
  std::unique_ptr<WiFiClient> client;
  if (url.startsWith("https")) {
    auto* secure = new WiFiClientSecure();
    secure->setInsecure();  // public timetable data; skip certificate validation
    client.reset(secure);
  } else {
    client.reset(new WiFiClient());
  }

  HTTPClient http;  // declared after client so it is destroyed first
  http.useHTTP10(true);  // no chunked encoding -> body can be parsed straight from the socket
  http.setConnectTimeout(8000);
  http.setTimeout(15000);
  http.setUserAgent(userAgent());
  if (!http.begin(*client, url)) {
    error = "Invalid API URL";
    return false;
  }
  int code = http.GET();
  if (code != HTTP_CODE_OK) {
    error = code < 0 ? "Network: " + http.errorToString(code) : "HTTP " + String(code);
    http.end();
    return false;
  }
  DeserializationError err =
      deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter));
  http.end();
  if (err) {
    error = String("JSON: ") + err.c_str();
    return false;
  }
  return true;
}

// Map a MOTIS transport mode to our product categories (see PRODUCT_KEYS).
static int8_t productFromMode(const char* mode) {
  if (!mode) return -1;
  struct { const char* mode; int8_t product; } static const map[] = {
      {"HIGHSPEED_RAIL", 0},     {"LONG_DISTANCE", 1}, {"NIGHT_RAIL", 1},
      {"REGIONAL_FAST_RAIL", 2}, {"REGIONAL_RAIL", 3}, {"RAIL", 3},
      {"SUBURBAN", 4},           {"METRO", 4},         {"SUBWAY", 5},
      {"TRAM", 6},               {"FUNICULAR", 6},     {"AERIAL_LIFT", 6},
      {"CABLE_CAR", 6},          {"AREAL_LIFT", 6},    {"BUS", 7},
      {"COACH", 7},              {"FERRY", 8},
  };
  for (const auto& m : map) {
    if (strcmp(mode, m.mode) == 0) return m.product;
  }
  return 9;  // other (on-demand, aerial lift, ...)
}

// MOTIS modes to request for each product bit (inverse of productFromMode).
// RE and RB can't be told apart by mode (feeds tag RE as REGIONAL_RAIL); that's
// resolved by line name after the response arrives.
static const char* const PRODUCT_MODES[NUM_PRODUCTS] = {
    "HIGHSPEED_RAIL",            "LONG_DISTANCE,NIGHT_RAIL", "REGIONAL_RAIL",
    "REGIONAL_RAIL",             "SUBURBAN",                 "SUBWAY",
    "TRAM,FUNICULAR,AERIAL_LIFT", "BUS,COACH",               "FERRY",
    "AIRPLANE,ODM,RIDE_SHARING,OTHER"};

// Comma-separated, de-duplicated mode list for a product mask.
static String modesForMask(uint16_t mask) {
  String out;
  for (int i = 0; i < NUM_PRODUCTS; i++) {
    if (!(mask & (1 << i))) continue;
    String modes = PRODUCT_MODES[i];
    int start = 0;
    while (start < (int)modes.length()) {
      int comma = modes.indexOf(',', start);
      if (comma < 0) comma = modes.length();
      String mode = modes.substring(start, comma);
      if (("," + out + ",").indexOf("," + mode + ",") < 0) {
        if (out.length()) out += ',';
        out += mode;
      }
      start = comma + 1;
    }
  }
  return out;
}

static bool parseHexColor(const char* hex, uint16_t& out) {
  if (!hex || strlen(hex) != 6) return false;
  char* end;
  uint32_t v = strtoul(hex, &end, 16);
  if (*end) return false;
  uint8_t r = v >> 16, g = (v >> 8) & 0xFF, b = v & 0xFF;
  out = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
  return true;
}

// ---------------------------------------------------------------- filtering

// Case-insensitive, spaces ignored: "re 19" == "RE19".
static bool sameLine(const String& a, const String& b) {
  String x = a, y = b;
  x.replace(" ", "");
  y.replace(" ", "");
  return x.equalsIgnoreCase(y);
}

// Case-insensitive substring: "pankow" matches "S+U Pankow (Berlin)".
static bool directionMatches(const String& headsign, const String& filter) {
  if (filter.isEmpty()) return true;
  String h = headsign, f = filter;
  h.toLowerCase();
  f.toLowerCase();
  return h.indexOf(f) >= 0;
}

// "1" matches platform "1", "1a", "1 D-F" but not "10".
static bool platformMatches(const String& platform, const String& wanted) {
  if (!platform.startsWith(wanted)) return false;
  if (platform.length() == wanted.length()) return true;
  return !(isdigit((unsigned char)wanted[wanted.length() - 1]) &&
           isdigit((unsigned char)platform[wanted.length()]));
}

static bool platformAllowed(const String& platform, const String& list) {
  if (list.isEmpty()) return true;
  if (platform.isEmpty()) return false;
  int start = 0;
  while (start <= (int)list.length()) {
    int comma = list.indexOf(',', start);
    if (comma < 0) comma = list.length();
    String entry = list.substring(start, comma);
    entry.trim();
    if (entry.length() && platformMatches(platform, entry)) return true;
    start = comma + 1;
  }
  return false;
}

bool isVisible(const Departure& d) {
  const Station* st = currentStation();
  if (!st) return true;
  if (d.product >= 0 && !(st->products & (1 << d.product))) return false;
  if (!platformAllowed(d.platform, st->platforms)) return false;
  for (const auto& f : st->excludes) {
    if ((f.line.isEmpty() || sameLine(f.line, d.line)) && directionMatches(d.direction, f.direction)) {
      return false;
    }
  }
  if (st->lines.empty()) return true;
  for (const auto& f : st->lines) {
    if (sameLine(f.line, d.line) && directionMatches(d.direction, f.direction)) return true;
  }
  return false;
}

// ---------------------------------------------------------------- API calls

bool fetchDepartures(std::vector<Departure>& out, String& error) {
  const Station* station = currentStation();
  if (!station) {
    error = "No station selected";
    return false;
  }

  // Transport types are filtered by the server. If every selected line has a known
  // type, only request those types.
  uint16_t requestMask = station->products;
  if (!station->lines.empty()) {
    uint16_t lineMask = 0;
    bool allKnown = true;
    for (const auto& f : station->lines) {
      if (f.product < 0) allKnown = false;
      else lineMask |= 1 << f.product;
    }
    if (allKnown) requestMask &= lineMask;
  }
  if (requestMask == 0) {  // nothing can match: skip the request
    out.clear();
    return true;
  }

  // Lines, exclusions and platforms are filtered here, so fetch more in that case.
  const bool filteredHere =
      !station->lines.empty() || !station->excludes.empty() || station->platforms.length();
  String url = config.apiBase + "/api/v6/stoptimes?n=" + (filteredHere ? "80" : "30") +
               "&withAlerts=false&stopId=" + urlEncode(station->id);
  if (requestMask != Station().products) url += "&mode=" + modesForMask(requestMask);

  JsonDocument filter;
  JsonObject f = filter["stopTimes"][0].to<JsonObject>();
  f["place"]["departure"] = true;
  f["place"]["scheduledDeparture"] = true;
  f["place"]["track"] = true;
  f["place"]["scheduledTrack"] = true;
  f["place"]["cancelled"] = true;
  f["mode"] = true;
  f["realTime"] = true;
  f["headsign"] = true;
  f["displayName"] = true;
  f["routeShortName"] = true;
  f["routeColor"] = true;
  f["routeTextColor"] = true;
  f["tripCancelled"] = true;

  JsonDocument doc;
  if (!getJson(url, doc, filter, error)) return false;

  JsonArray stopTimes = doc["stopTimes"];
  if (stopTimes.isNull()) {
    error = "Unexpected API response";
    return false;
  }

  out.clear();
  const time_t now = time(nullptr);
  for (JsonObject st : stopTimes) {
    JsonObject place = st["place"];
    const char* dep = place["departure"];
    const char* sched = place["scheduledDeparture"];
    if (!dep && !sched) continue;  // arrival only (terminus)

    Departure d;
    d.product = productFromMode(st["mode"]);

    d.when = parseIsoTime(dep ? dep : sched);
    if (!d.when || d.when < now - 60) continue;
    time_t planned = parseIsoTime(sched);

    d.hasRealtime = st["realTime"] | false;
    d.delayMin = (d.hasRealtime && planned) ? (int)((d.when - planned) / 60) : 0;
    d.cancelled = (place["cancelled"] | false) || (st["tripCancelled"] | false);

    // displayName is right for all types ("ICE 1032", "S11"), but regional trains
    // carry their run number: "RE19 (20022)". routeShortName is then "RE19".
    // (It can't be used alone: for ICEs it holds the line number, e.g. "33".)
    const char* display = st["displayName"];
    const char* shortName = st["routeShortName"];
    d.line = (display && *display) ? display : (shortName && *shortName ? shortName : "?");
    if (shortName && *shortName && d.line.endsWith(")") &&
        d.line.startsWith(String(shortName) + " (")) {
      d.line = shortName;
    }
    // Safety net for feeds without a matching routeShortName: strip " (12345)".
    if (d.line.endsWith(")")) {
      int open = d.line.lastIndexOf(" (");
      bool digits = open > 0;
      for (int i = open + 2; digits && i < (int)d.line.length() - 1; i++) {
        digits = isdigit((unsigned char)d.line[i]);
      }
      if (digits) d.line.remove(open);
    }
    // Feeds often tag RE trains as plain regional rail; the line name is more reliable.
    if (d.product == 2 || d.product == 3) {
      if (d.line.startsWith("RE")) d.product = 2;
      else if (d.line.startsWith("RB")) d.product = 3;
    }
    d.direction = st["headsign"] | "";

    const char* track = place["track"];
    if (!track) track = place["scheduledTrack"];
    d.platform = track ? track : "";
    int paren = d.platform.indexOf(" (");  // "2 (U2)" -> "2"
    if (paren > 0) d.platform.remove(paren);

    d.hasColor = parseHexColor(st["routeColor"], d.bgColor) &&
                 parseHexColor(st["routeTextColor"], d.fgColor);

    out.push_back(std::move(d));
  }
  std::sort(out.begin(), out.end(),
            [](const Departure& a, const Departure& b) { return a.when < b.when; });
  return true;
}

bool searchStations(const String& query, String& jsonOut, String& error) {
  String url = config.apiBase + "/api/v1/geocode?type=STOP&language=de&text=" + urlEncode(query);

  JsonDocument filter;
  filter[0]["id"] = true;
  filter[0]["name"] = true;
  filter[0]["modes"] = true;
  filter[0]["areas"][0]["name"] = true;
  filter[0]["areas"][0]["default"] = true;

  JsonDocument doc;
  if (!getJson(url, doc, filter, error)) return false;

  JsonDocument result;
  JsonArray arr = result.to<JsonArray>();
  for (JsonObject loc : doc.as<JsonArray>()) {
    if (arr.size() >= 10) break;
    JsonObject o = arr.add<JsonObject>();
    o["id"] = loc["id"];
    o["name"] = loc["name"];
    for (JsonObject area : loc["areas"].as<JsonArray>()) {
      if (area["default"] | false) {
        o["area"] = area["name"];
        break;
      }
    }
    // Human-readable list of served product types, e.g. "S-Bahn, U-Bahn, Bus"
    uint16_t seen = 0;
    String modes;
    for (const char* m : loc["modes"].as<JsonArray>()) {
      int8_t p = productFromMode(m);
      if (p < 0 || (seen & (1 << p))) continue;
      seen |= 1 << p;
      if (modes.length()) modes += ", ";
      modes += PRODUCT_LABELS[p];
    }
    o["modes"] = modes;
  }
  jsonOut.clear();
  serializeJson(result, jsonOut);
  return true;
}
