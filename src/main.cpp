// TrainDisplay – a desk departure board for German public transport.
// Hardware: LilyGO T-Display S3 or ESP32-2432S028R. Data: Transitous (transitous.org).

#include <Arduino.h>
#include <ESPmDNS.h>
#include <WiFi.h>
#include <WiFiManager.h>

#include "api.h"
#include "app.h"
#include "config.h"
#include "ota.h"
#include "ui.h"
#include "web.h"

static const char* AP_NAME = "TrainDisplay-Setup";
static const char* HOSTNAME = "traindisplay";
static const char* TIMEZONE = "CET-1CEST,M3.5.0,M10.5.0/3";  // Europe/Berlin
static const uint32_t FETCH_INTERVAL_MS = 60000;  // countdown is recomputed locally in between
static const uint32_t REDRAW_INTERVAL_MS = 15000;
static const uint32_t NIGHT_WAKE_MS = 60000;      // button press at night shows the board this long
static const uint32_t LONG_PRESS_MS = 800;
static const uint32_t BOTH_BUTTONS_MS = 2000;   // hold both: check for firmware updates

static std::vector<Departure> departures;
static String lastError;
static String departuresFor;
static bool refreshRequested = true;
static uint32_t lastFetchMs = 0;
static uint32_t lastDrawMs = 0;
static int lastDrawnMinute = -1;
static bool screenOn = true;
static bool manualOff = false;       // toggled by long press
static uint32_t wakeUntilMs = 0;     // temporary wake during night mode
static bool showingNoStation = false;

void requestRefresh() { refreshRequested = true; }
const std::vector<Departure>& currentDepartures() { return departures; }
const String& currentError() { return lastError; }
const String& departuresStationId() { return departuresFor; }

// ---------------------------------------------------------------- buttons

enum class Press { None, Short, Long };

struct Button {
  int pin;
  bool down = false;
  bool longFired = false;
  uint32_t downAt = 0;
  uint32_t lastChange = 0;

  explicit Button(int p) : pin(p) {}

  Press poll() {
    if (pin < 0) return Press::None;
    const bool pressed = digitalRead(pin) == LOW;
    const uint32_t now = millis();
    if (pressed != down && now - lastChange > 30) {  // debounce
      down = pressed;
      lastChange = now;
      if (pressed) {
        downAt = now;
        longFired = false;
      } else if (!longFired) {
        return Press::Short;
      }
    }
    if (down && !longFired && now - downAt >= LONG_PRESS_MS) {
      longFired = true;
      return Press::Long;
    }
    return Press::None;
  }
};

#ifndef BUTTON_PREV
#define BUTTON_PREV -1
#endif
#ifndef BUTTON_NEXT
#define BUTTON_NEXT -1
#endif
static Button buttonPrev(BUTTON_PREV);
static Button buttonNext(BUTTON_NEXT);

static bool isNightTime() {
  if (!config.nightEnabled || config.nightStart == config.nightEnd) return false;
  struct tm t;
  if (!getLocalTime(&t, 0)) return false;
  int h = t.tm_hour;
  if (config.nightStart > config.nightEnd) return h >= config.nightStart || h < config.nightEnd;
  return h >= config.nightStart && h < config.nightEnd;
}

static bool nightWakeActive() { return (int32_t)(wakeUntilMs - millis()) > 0; }

static void switchStation(int delta) {
  const int n = config.stations.size();
  if (n < 2) return;
  config.current = (config.current + delta + n) % n;
  saveCurrentStation();
  departures.clear();
  departuresFor = "";
  lastError = "";
  uiShowLoading();
  refreshRequested = true;
}

static bool comboActive = false;  // both buttons held: swallow their single-button actions
static bool comboFired = false;

static void handleButtons() {
  const Press presses[2] = {buttonPrev.poll(), buttonNext.poll()};
  if (buttonPrev.down && buttonNext.down) {
    comboActive = true;
    const uint32_t since = max(buttonPrev.downAt, buttonNext.downAt);
    if (!comboFired && millis() - since >= BOTH_BUTTONS_MS) {
      comboFired = true;
      otaRequest();
    }
  }
  if (comboActive) {
    if (!buttonPrev.down && !buttonNext.down) comboActive = comboFired = false;
    return;
  }
  for (int i = 0; i < 2; i++) {
    if (presses[i] == Press::None) continue;
    if (presses[i] == Press::Long) {
      manualOff = !manualOff;
      wakeUntilMs = 0;
      continue;
    }
    // Short press
    if (manualOff) {
      manualOff = false;  // any press wakes the screen
    } else if (!screenOn) {
      wakeUntilMs = millis() + NIGHT_WAKE_MS;  // night mode: peek for a minute
    } else {
      switchStation(i == 0 ? -1 : +1);
    }
  }
}

// ---------------------------------------------------------------- setup / loop

static String localUrl() { return "http://" + WiFi.localIP().toString(); }

void setup() {
  Serial.begin(115200);
  if (BUTTON_PREV >= 0) pinMode(BUTTON_PREV, INPUT_PULLUP);
  if (BUTTON_NEXT >= 0) pinMode(BUTTON_NEXT, INPUT_PULLUP);
  loadConfig();
  uiBegin();
  uiSetBrightness(config.brightness);
  uiMessage("TrainDisplay", "Connecting to Wi-Fi...");

  WiFiManager wm;
  wm.setHostname(HOSTNAME);
  wm.setConfigPortalTimeout(600);
  wm.setAPCallback([](WiFiManager*) {
    uiMessage("Wi-Fi setup", String("Join Wi-Fi \"") + AP_NAME + "\"", "then open 192.168.4.1");
  });
  if (!wm.autoConnect(AP_NAME)) {
    uiMessage("Wi-Fi failed", "Restarting...");
    delay(2000);
    ESP.restart();
  }
  WiFi.setAutoReconnect(true);

  if (MDNS.begin(HOSTNAME)) MDNS.addService("http", "tcp", 80);

  uiMessage("TrainDisplay", "Syncing time...", localUrl());
  configTzTime(TIMEZONE, "pool.ntp.org", "time.google.com");
  for (int i = 0; i < 30 && time(nullptr) < 1700000000; i++) delay(500);

  webBegin();
  Serial.printf("Web UI: %s  /  http://%s.local\n", localUrl().c_str(), HOSTNAME);
}

void loop() {
  webLoop();
  handleButtons();
  if (otaLoop()) {  // a check drew on the screen: show the board again
    uiSetBrightness(screenOn ? config.brightness : 0);
    refreshRequested = true;
    showingNoStation = false;
  }

  const bool wantOn = !manualOff && (!isNightTime() || nightWakeActive());
  if (!wantOn) {
    if (screenOn) {
      screenOn = false;
      uiSetBrightness(0);
    }
    delay(10);
    return;
  }
  if (!screenOn) {
    screenOn = true;
    refreshRequested = true;  // data may be old; refetch and restore brightness
  }

  if (!currentStation()) {
    if (!showingNoStation) {
      showingNoStation = true;
      uiSetBrightness(config.brightness);
      uiMessage("Choose a station", String("Open http://") + HOSTNAME + ".local", "or " + localUrl());
    }
    refreshRequested = false;
    delay(10);
    return;
  }
  showingNoStation = false;

  const uint32_t now = millis();
  bool redraw = false;

  if (refreshRequested || now - lastFetchMs >= FETCH_INTERVAL_MS) {
    if (refreshRequested) uiSetBrightness(config.brightness);
    refreshRequested = false;
    lastFetchMs = now;
    std::vector<Departure> fresh;
    String error;
    if (fetchDepartures(fresh, error)) {
      departures = std::move(fresh);
      departuresFor = currentStation()->id;
      lastError = "";
    } else {
      lastError = error;
      Serial.println("Fetch failed: " + error);
    }
    redraw = true;
  }

  struct tm t;
  int minute = getLocalTime(&t, 0) ? t.tm_min : -1;
  if (redraw || minute != lastDrawnMinute || millis() - lastDrawMs >= REDRAW_INTERVAL_MS) {
    uiDrawBoard(departures, lastError);
    lastDrawnMinute = minute;
    lastDrawMs = millis();
  }

  delay(10);
}
