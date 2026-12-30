#include "ui.h"

#include <TFT_eSPI.h>

#include "config.h"

static TFT_eSPI tft;
static TFT_eSprite header(&tft);
static TFT_eSprite row(&tft);

#ifndef ROW_HEIGHT
#define ROW_HEIGHT 26
#endif

constexpr int SCREEN_W = 320;
constexpr int HEADER_H = 30;
constexpr int ROW_H = ROW_HEIGHT;
static int screenH = 240;  // set from the panel in uiBegin()
static int maxRows = (240 - HEADER_H) / ROW_H;

// Column layout
constexpr int BADGE_X = 4, BADGE_W = 54;
constexpr int DIR_X = BADGE_X + BADGE_W + 6;
constexpr int DIR_RIGHT = 232;
constexpr int PLATFORM_CX = 250;
constexpr int MIN_RIGHT = SCREEN_W - 4;

constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) {
  return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
}

constexpr uint16_t COL_BG = rgb(10, 12, 20);
constexpr uint16_t COL_ROW_ALT = rgb(22, 26, 38);
constexpr uint16_t COL_HEADER = rgb(0, 50, 110);
constexpr uint16_t COL_TEXT = TFT_WHITE;
constexpr uint16_t COL_DIM = rgb(140, 145, 160);
constexpr uint16_t COL_ONTIME = rgb(80, 220, 110);
constexpr uint16_t COL_LATE = rgb(255, 160, 0);
constexpr uint16_t COL_CANCEL = rgb(255, 70, 70);

#if ESP_ARDUINO_VERSION_MAJOR >= 3
static void blSetup() { ledcAttach(TFT_BL, 5000, 8); }
static void blWrite(uint8_t v) { ledcWrite(TFT_BL, v); }
#else
static void blSetup() {
  ledcSetup(0, 5000, 8);
  ledcAttachPin(TFT_BL, 0);
}
static void blWrite(uint8_t v) { ledcWrite(0, v); }
#endif

// The built-in GFX fonts are 7-bit ASCII only, so map German/Latin-1 characters.
static String translit(const String& in) {
  // U+00C0..U+00FF -> ASCII fallback
  static const char latin1[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";
  String out;
  out.reserve(in.length() + 4);
  for (size_t i = 0; i < in.length(); i++) {
    uint8_t c = in[i];
    if (c < 0x80) {
      out += (char)c;
      continue;
    }
    if (c == 0xC3 && i + 1 < in.length()) {
      uint8_t n = in[++i];
      switch (n) {
        case 0x84: out += "Ae"; break;
        case 0x96: out += "Oe"; break;
        case 0x9C: out += "Ue"; break;
        case 0x9F: out += "ss"; break;
        case 0xA4: out += "ae"; break;
        case 0xB6: out += "oe"; break;
        case 0xBC: out += "ue"; break;
        default:
          if (n >= 0x80 && n <= 0xBF) out += latin1[n - 0x80];
      }
      continue;
    }
    if (c == 0xE2 && i + 2 < in.length() && (uint8_t)in[i + 1] == 0x80) {
      out += '-';  // en/em dash and similar punctuation
      i += 2;
      continue;
    }
    // Any other multi-byte sequence: skip it.
    while (i + 1 < in.length() && ((uint8_t)in[i + 1] & 0xC0) == 0x80) i++;
  }
  return out;
}

// Shorten text with "." until it fits maxWidth in the sprite's current font.
static String fit(TFT_eSprite& s, String text, int maxWidth) {
  if (s.textWidth(text) <= maxWidth) return text;
  while (text.length() > 1 && s.textWidth(text + ".") > maxWidth) {
    text.remove(text.length() - 1);
  }
  text.trim();
  return text + ".";
}

static void productColors(int product, uint16_t& bg, uint16_t& fg) {
  fg = TFT_WHITE;
  switch (product) {
    case 0:  // ICE
    case 1:  // IC/EC
      bg = TFT_WHITE;
      fg = rgb(236, 0, 22);
      break;
    case 2:
    case 3: bg = rgb(200, 20, 30); break;     // RE / RB
    case 4: bg = rgb(0, 140, 70); break;      // S-Bahn
    case 5: bg = rgb(0, 90, 170); break;      // U-Bahn
    case 6: bg = rgb(190, 20, 120); break;    // Tram
    case 7: bg = rgb(130, 40, 150); break;    // Bus
    case 8: bg = rgb(0, 150, 200); break;     // Ferry
    case 9:
      bg = rgb(250, 210, 0);
      fg = TFT_BLACK;
      break;
    default: bg = rgb(90, 90, 100);
  }
}

void uiBegin() {
#ifdef PIN_POWER_ON
  pinMode(PIN_POWER_ON, OUTPUT);
  digitalWrite(PIN_POWER_ON, HIGH);
#endif
  tft.init();
  tft.setRotation(DISPLAY_ROTATION);
  screenH = tft.height();
  maxRows = (screenH - HEADER_H) / ROW_H;
  tft.fillScreen(COL_BG);
  blSetup();
  header.createSprite(SCREEN_W, HEADER_H);
  row.createSprite(SCREEN_W, ROW_H);
}

void uiSetBrightness(uint8_t level) { blWrite(level); }

void uiMessage(const String& title, const String& line1, const String& line2) {
  tft.fillScreen(COL_BG);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(COL_TEXT, COL_BG);
  tft.setFreeFont(&FreeSansBold12pt7b);
  tft.drawString(title, SCREEN_W / 2, screenH * 33 / 100);
  tft.setFreeFont(&FreeSans9pt7b);
  tft.setTextColor(COL_DIM, COL_BG);
  tft.drawString(line1, SCREEN_W / 2, screenH * 55 / 100);
  if (line2.length()) tft.drawString(line2, SCREEN_W / 2, screenH * 72 / 100);
}

void uiProgress(int percent) {
  const int w = SCREEN_W - 80, h = 10, x = 40, y = screenH * 85 / 100 - h / 2;
  tft.drawRect(x, y, w, h, COL_DIM);
  tft.fillRect(x + 2, y + 2, (w - 4) * constrain(percent, 0, 100) / 100, h - 4, COL_ONTIME);
}

static void drawHeader(const String& error) {
  header.fillSprite(COL_HEADER);

  char clock[6] = "--:--";
  struct tm t;
  if (getLocalTime(&t, 0)) strftime(clock, sizeof(clock), "%H:%M", &t);
  header.setFreeFont(&FreeSansBold12pt7b);
  header.setTextColor(COL_TEXT);
  header.setTextDatum(MR_DATUM);
  header.drawString(clock, MIN_RIGHT, HEADER_H / 2);
  int clockW = header.textWidth(clock);

  int nameRight = MIN_RIGHT - clockW - 10;
  if (error.length()) {
    header.fillCircle(nameRight - 5, HEADER_H / 2, 5, COL_CANCEL);
    nameRight -= 16;
  }

  // Page dots: which of the saved stations is shown
  const int n = config.stations.size();
  if (n > 1) {
    const int spacing = 9;
    int x = nameRight - (n - 1) * spacing - 3;
    for (int i = 0; i < n; i++, x += spacing) {
      if (i == config.current) header.fillCircle(x, HEADER_H / 2, 3, COL_TEXT);
      else header.drawCircle(x, HEADER_H / 2, 3, COL_DIM);
    }
    nameRight -= n * spacing + 4;
  }

  const Station* st = currentStation();
  header.setFreeFont(&FreeSansBold9pt7b);
  header.setTextDatum(ML_DATUM);
  header.drawString(fit(header, translit(st ? st->name : String("")), nameRight - 6), 6,
                    HEADER_H / 2);

  header.pushSprite(0, 0);
}

static void drawRow(const Departure& d, time_t now, int index) {
  row.fillSprite(index % 2 ? COL_ROW_ALT : COL_BG);

  // Line badge
  uint16_t bg, fg;
  if (d.hasColor) {
    bg = d.bgColor;
    fg = d.fgColor;
  } else {
    productColors(d.product, bg, fg);
  }
  row.fillRoundRect(BADGE_X, 3, BADGE_W, ROW_H - 6, 4, bg);
  row.setFreeFont(&FreeSansBold9pt7b);
  row.setTextColor(fg);
  row.setTextDatum(MC_DATUM);
  row.drawString(fit(row, translit(d.line), BADGE_W - 4), BADGE_X + BADGE_W / 2, ROW_H / 2);

  // Direction
  row.setFreeFont(&FreeSans9pt7b);
  row.setTextColor(d.cancelled ? COL_DIM : COL_TEXT);
  row.setTextDatum(ML_DATUM);
  String dir = fit(row, translit(d.direction), DIR_RIGHT - DIR_X);
  row.drawString(dir, DIR_X, ROW_H / 2);
  if (d.cancelled) {
    row.drawFastHLine(DIR_X, ROW_H / 2, row.textWidth(dir), COL_DIM);
  }

  if (d.cancelled) {
    row.setTextFont(2);
    row.setTextColor(COL_CANCEL);
    row.setTextDatum(MR_DATUM);
    row.drawString("cancelled", MIN_RIGHT, ROW_H / 2);
    row.pushSprite(0, HEADER_H + index * ROW_H);
    return;
  }

  // Platform
  if (d.platform.length()) {
    row.setTextFont(2);
    row.setTextColor(COL_DIM);
    row.setTextDatum(MC_DATUM);
    row.drawString(fit(row, translit(d.platform), 28), PLATFORM_CX, ROW_H / 2);
  }

  // Minutes until departure (clock time if more than an hour away)
  long secs = (long)(d.when - now);
  String txt;
  if (secs < 60) {
    txt = "now";
  } else if (secs < 3600) {
    txt = String(secs / 60) + "'";
  } else {
    char buf[6];
    struct tm t;
    localtime_r(&d.when, &t);
    strftime(buf, sizeof(buf), "%H:%M", &t);
    txt = buf;
  }
  uint16_t col = !d.hasRealtime ? COL_TEXT : (d.delayMin >= 3 ? COL_LATE : COL_ONTIME);
  row.setFreeFont(&FreeSansBold9pt7b);
  row.setTextColor(col);
  row.setTextDatum(MR_DATUM);
  row.drawString(txt, MIN_RIGHT, ROW_H / 2);

  // Delay badge, small, left of the minutes
  if (d.hasRealtime && d.delayMin > 0) {
    int w = row.textWidth(txt);
    row.setTextFont(1);
    row.setTextColor(COL_LATE);
    row.setTextDatum(TR_DATUM);
    row.drawString("+" + String(d.delayMin), MIN_RIGHT - w - 2, 3);
  }

  row.pushSprite(0, HEADER_H + index * ROW_H);
}

void uiShowLoading() {
  drawHeader("");
  tft.fillRect(0, HEADER_H, SCREEN_W, screenH - HEADER_H, COL_BG);
  tft.setFreeFont(&FreeSans9pt7b);
  tft.setTextColor(COL_DIM, COL_BG);
  tft.setTextDatum(MC_DATUM);
  tft.drawString("Loading...", SCREEN_W / 2, (HEADER_H + screenH) / 2);
}

void uiDrawBoard(const std::vector<Departure>& deps, const String& error) {
  drawHeader(error);

  const time_t now = time(nullptr);
  const Station* st = currentStation();
  const time_t reachable = now + (st ? st->walkMinutes : 0) * 60;
  int shown = 0;
  for (const auto& d : deps) {
    if (shown >= maxRows) break;
    if (d.when < reachable || !isVisible(d)) continue;
    drawRow(d, now, shown++);
  }

  if (shown == 0) {
    tft.fillRect(0, HEADER_H, SCREEN_W, screenH - HEADER_H, COL_BG);
    tft.setFreeFont(&FreeSans9pt7b);
    tft.setTextColor(COL_DIM, COL_BG);
    tft.setTextDatum(MC_DATUM);
    tft.drawString(error.length() ? fit(row, error, SCREEN_W - 20) : String("No departures"),
                   SCREEN_W / 2, (HEADER_H + screenH) / 2);
    return;
  }
  // Clear unused rows
  int y = HEADER_H + shown * ROW_H;
  if (y < screenH) tft.fillRect(0, y, SCREEN_W, screenH - y, COL_BG);
}
