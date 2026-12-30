#pragma once
#include <Arduino.h>

// Firmware updates from a self-hosted folder (Config::updateUrl) with optional basic auth.
// The folder holds <board>.txt (version string) and <board>.bin; tools/publish.sh makes both.
// A device installs the offered firmware whenever its version differs from its own.

const char* firmwareVersion();
const char* firmwareBoard();
const String& otaStatus();  // human-readable result of the last check

void otaRequest();  // check (and install) on the next otaLoop(), with on-screen feedback

// Call from loop(): runs requested checks and the daily check after 03:00.
// Returns true if it drew on the screen (caller should redraw the board).
bool otaLoop();
