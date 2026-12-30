#pragma once
#include <Arduino.h>

#include <vector>

struct Departure {
  String line;       // e.g. "S 1", "Bus 100", "ICE 597"
  String direction;
  String platform;
  int8_t product = -1;   // index into PRODUCT_KEYS, -1 if unknown
  time_t when = 0;       // real-time departure if known, otherwise planned (UTC epoch)
  int delayMin = 0;
  bool hasRealtime = false;
  bool cancelled = false;
  bool hasColor = false;   // official line colors from the API
  uint16_t bgColor = 0;    // RGB565
  uint16_t fgColor = 0;
};

// Whether a departure passes the product and line/direction filters.
bool isVisible(const Departure& d);

// Fetch all departures for the current station (unfiltered). Result is sorted by time.
bool fetchDepartures(std::vector<Departure>& out, String& error);

// Search stations by name; writes a JSON array of {id, name, area, modes} into jsonOut.
bool searchStations(const String& query, String& jsonOut, String& error);

// Parse ISO-8601 with offset ("2026-12-08T07:45:00+01:00") to a UTC epoch; 0 on failure.
time_t parseIsoTime(const char* s);
