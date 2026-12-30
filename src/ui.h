#pragma once
#include <Arduino.h>

#include <vector>

#include "api.h"

void uiBegin();
void uiSetBrightness(uint8_t level);

// Full-screen informational message (setup steps, errors).
void uiMessage(const String& title, const String& line1, const String& line2 = "");

// Progress bar below a uiMessage() (firmware update), percent 0..100.
void uiProgress(int percent);

// Header for the current station plus "Loading..." (shown right after switching).
void uiShowLoading();

// Departure board. `error` non-empty shows a red indicator (data may be stale).
void uiDrawBoard(const std::vector<Departure>& deps, const String& error);
