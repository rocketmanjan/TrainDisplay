#pragma once
#include <Arduino.h>

#include <vector>

#include "api.h"

// Shared state owned by main.cpp, used by the web interface.
void requestRefresh();  // refetch + redraw on next loop (e.g. after settings change)
const std::vector<Departure>& currentDepartures();
const String& currentError();
const String& departuresStationId();  // station id the departures were fetched for
