#include "ota.h"

#include <HTTPClient.h>
#include <HTTPUpdate.h>
#include <Preferences.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>

#include <memory>

#include "ca_roots.h"
#include "config.h"
#include "ui.h"

#ifndef FW_VERSION
#define FW_VERSION "dev"
#endif
#ifndef FW_BOARD
#define FW_BOARD "unknown"
#endif

static const int CHECK_HOUR = 3;                   // daily check after 03:00 local time
static const uint32_t FIRST_CHECK_DELAY_MS = 60000;  // don't delay the first board after boot

static String status = "Not checked yet";
static bool requested = false;
static int lastCheckDay = -1;
static int checkMinute = -1;  // random, so several devices don't hit the server at once

const char* firmwareVersion() { return FW_VERSION; }
const char* firmwareBoard() { return FW_BOARD; }
const String& otaStatus() { return status; }
void otaRequest() { requested = true; }

static String timeNow() {
  char buf[6] = "";
  struct tm t;
  if (getLocalTime(&t, 0)) strftime(buf, sizeof(buf), "%H:%M", &t);
  return buf;
}

static String fileUrl(const char* ext) {
  String u = config.updateUrl;
  while (u.endsWith("/")) u.remove(u.length() - 1);
  return u + "/" FW_BOARD + ext;
}

// HTTPS is validated against the Let's Encrypt roots (and the host name), so only the real
// update server can deliver firmware or receive the password.
static WiFiClient* newClient(const String& url) {
  if (!url.startsWith("https")) return new WiFiClient();
  auto* c = new WiFiClientSecure();
  c->setCACert(LETSENCRYPT_ROOTS);
  return c;
}

// TLS failures show up as a generic "connection refused"; ask mbedTLS for the reason.
static String tlsError(WiFiClient& client, const String& url) {
  if (!url.startsWith("https")) return "";
  char buf[100];
  if (static_cast<WiFiClientSecure&>(client).lastError(buf, sizeof(buf)) == 0) return "";
  if (strstr(buf, "X509")) return "certificate not trusted (needs Let's Encrypt, matching host)";
  return String("TLS: ") + buf;
}

static bool clockSet() { return time(nullptr) > 1700000000; }  // needed to check certificates

static bool beginRequest(HTTPClient& http, WiFiClient& client, const String& url) {
  if (!http.begin(client, url)) return false;
  http.setTimeout(15000);
  if (config.updateUser.length()) {
    http.setAuthorization(config.updateUser.c_str(), config.updatePass.c_str());
  }
  return true;
}

static String describeHttp(int code) {
  if (code == 401 || code == 403) return "wrong user or password";
  if (code == 404) return "file not found on server";
  if (code < 0) return HTTPClient::errorToString(code);
  return "HTTP " + String(code);
}

static bool fetchRemoteVersion(String& version, String& error) {
  const String url = fileUrl(".txt");
  std::unique_ptr<WiFiClient> client(newClient(url));
  HTTPClient http;  // after client, so it is destroyed first
  if (!beginRequest(http, *client, url)) {
    error = "invalid update URL";
    return false;
  }
  http.setUserAgent(String("TrainDisplay/") + FW_VERSION);
  const int code = http.GET();
  if (code != HTTP_CODE_OK) {
    const String tls = code < 0 ? tlsError(*client, url) : "";
    error = tls.length() ? tls : describeHttp(code);
    http.end();
    return false;
  }
  version = http.getString();
  http.end();
  version.trim();
  if (version.isEmpty() || version.length() > 64 || version.indexOf('<') >= 0) {
    error = "unexpected version file";
    return false;
  }
  return true;
}

// Remember which version we tried to install, so a mismatch between the version file and
// the firmware's own version can't make the daily check reinstall in a loop.
static String triedVersion() {
  Preferences p;
  p.begin("td", true);
  String v = p.getString("uTried", "");
  p.end();
  return v;
}

static void setTriedVersion(const String& v) {
  Preferences p;
  p.begin("td", false);
  p.putString("uTried", v);
  p.end();
}

static int lastPercent = -1;

static bool install(const String& version, String& error) {
  uiMessage("Updating firmware", "Please don't unplug", version);
  lastPercent = -1;
  uiProgress(0);

  const String url = fileUrl(".bin");
  std::unique_ptr<WiFiClient> client(newClient(url));
  HTTPClient http;
  if (!beginRequest(http, *client, url)) {
    error = "invalid update URL";
    return false;
  }
  httpUpdate.rebootOnUpdate(false);
  httpUpdate.onProgress([](int done, int total) {
    const int pct = total > 0 ? (int)((int64_t)done * 100 / total) : 0;
    if (pct != lastPercent) {
      lastPercent = pct;
      uiProgress(pct);
    }
  });
  setTriedVersion(version);
  const t_httpUpdate_return r = httpUpdate.update(http, FW_VERSION);
  if (r == HTTP_UPDATE_OK) return true;
  const int code = httpUpdate.getLastError();
  const String tls = code < 0 ? tlsError(*client, url) : "";
  error = tls.length() ? tls : code > 0 ? describeHttp(code) : httpUpdate.getLastErrorString();
  return false;
}

// manual: started by a person (web UI or buttons) -> show feedback, skip the loop guard.
static bool check(bool manual) {
  if (manual) uiSetBrightness(config.brightness);  // also when the screen is off (night)
  if (config.updateUrl.isEmpty()) {
    status = "No update URL set";
    if (manual) {
      uiMessage("Firmware update", "No update URL set", String("Installed: ") + FW_VERSION);
      delay(3000);
    }
    return manual;
  }
  if (manual) uiMessage("Firmware update", "Checking for updates...");

  String remote, error;
  if (!clockSet()) {
    error = "clock not set yet (no time server)";
  } else {
    fetchRemoteVersion(remote, error);
  }
  if (error.length()) {
    status = "Check failed at " + timeNow() + ": " + error;
    Serial.println("Update: " + status);
    if (manual) {
      uiMessage("Update check failed", error);
      delay(4000);
    }
    return manual;
  }
  if (remote == FW_VERSION) {
    status = "Up to date (checked " + timeNow() + ")";
    if (manual) {
      uiMessage("Firmware update", "Up to date", FW_VERSION);
      delay(2500);
    }
    return manual;
  }
  if (!manual && remote == triedVersion()) {
    status = "Server offers " + remote + ", already tried; install it with \"Check now\"";
    return false;
  }

  Serial.printf("Update: installing %s (running %s)\n", remote.c_str(), FW_VERSION);
  if (install(remote, error)) {
    uiMessage("Update installed", "Restarting...", remote);
    delay(1500);
    ESP.restart();
  }
  status = "Update to " + remote + " failed at " + timeNow() + ": " + error;
  Serial.println("Update: " + status);
  uiMessage("Update failed", error, "Keeping " FW_VERSION);
  delay(4000);
  return true;
}

bool otaLoop() {
  if (WiFi.status() != WL_CONNECTED) return false;
  if (requested) {
    requested = false;
    return check(true);
  }
  if (config.updateUrl.isEmpty() || millis() < FIRST_CHECK_DELAY_MS) return false;

  struct tm t;
  if (!getLocalTime(&t, 0) || t.tm_yday == lastCheckDay) return false;
  if (checkMinute < 0) checkMinute = esp_random() % 60;
  if (t.tm_hour * 60 + t.tm_min < CHECK_HOUR * 60 + checkMinute) return false;
  lastCheckDay = t.tm_yday;
  return check(false);
}
