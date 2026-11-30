// ================================================================
// Mercedes W123 250 (6-Cylinder) ESP32-C3 Super Mini Tachometer
// Hardware: 4N35 Optocoupler on GPIO 3, external 4.7K pull-up to 3.3V
// Arduino IDE: set "USB CDC On Boot: Enabled" so Serial works over USB.
// Display: 4-digit 7-segment HT16K33 on I2C, SDA = GPIO 6, SCL = GPIO 7.
// Library: "HT16K33" by Rob Tillaart (Arduino Library Manager).
// ================================================================

#include <Wire.h>
#include <HT16K33.h>

// ======================== SETTINGS ===============================
const int      sdaPin          = 6;
const int      sclPin          = 7;
const int      tachPin         = 3;       // 4N35 Pin 5 (Collector)
const float    pulsesPerRev    = 3.0f;    // 6-cyl, 4-stroke = 3 sparks/rev
const int      windowPulses    = 6;       // 1 full firing cycle (2 crank revs)

const uint32_t gateFloorUs     = 3000;    // 333 Hz = 6,666 RPM ceiling
const uint32_t maxFill         = 4;       // max consecutive missed pulses to interpolate
const uint8_t  relockRejects   = 8;       // consecutive rejections before relocking
const uint32_t timeoutUs       = 800000;  // 0.8 s (~25 RPM) = engine stopped

const uint32_t sampleMs        = 100;     // 10 Hz calculation + CSV log
const uint32_t displayMs       = 250;     // 4 Hz display refresh
const int      displayStep     = 5;       // display rounding step
const float    displayEmaAlpha = 0.35f;   // 0.0-1.0 (lower = calmer needle, higher = faster response)
// =================================================================

HT16K33 display(0x70);

const int ringSize = 16;                // power of 2
const int ringMask = ringSize - 1;

// Guarded exclusively by `mux` critical sections
uint32_t ts[ringSize]   = {0};
int      head           = 0;
int      tsCount        = 0;
uint32_t lastPulse      = 0;
uint32_t expectedUs     = 0;            // 0 = unlocked
uint32_t candidateUs    = 0;            // 0 = no candidate interval yet
uint8_t  rejectStreak   = 0;
uint32_t rejectedCount  = 0;
uint32_t filledCount    = 0;

portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;

static inline void IRAM_ATTR pushTs(uint32_t t) {
  head = (head + 1) & ringMask;
  ts[head] = t;
  if (tsCount < ringSize) tsCount++;
}

static inline void IRAM_ATTR resetTracker(uint32_t t) {
  tsCount = 0;
  expectedUs = 0;
  candidateUs = 0;
  rejectStreak = 0;
  pushTs(t);
  lastPulse = t;
}

void IRAM_ATTR onTachPulse() {
  uint32_t now = (uint32_t)micros();

  portENTER_CRITICAL_ISR(&mux);
  if (tsCount == 0) {
    resetTracker(now);
  } else {
    uint32_t interval = now - lastPulse;
    uint32_t gate = max(gateFloorUs, (expectedUs * 78) / 100);

    if (interval < gate) {
      rejectedCount++;
      if (++rejectStreak >= relockRejects) {
        tsCount = 0;
        expectedUs = 0;
        candidateUs = 0;
        rejectStreak = 0;
      }
    } else if (interval > timeoutUs) {
      resetTracker(now);
    } else if (expectedUs == 0) {
      // Startup lock-on: require 2 consecutive intervals within +/-25%
      rejectStreak = 0;
      if (candidateUs == 0) {
        candidateUs = interval;
        pushTs(now);
      } else {
        uint32_t diff = (interval > candidateUs) ? (interval - candidateUs) : (candidateUs - interval);
        if (diff * 4 <= candidateUs) {
          pushTs(now);
          expectedUs = (candidateUs + interval) / 2;
        } else {
          // Discard prior bounce; make this interval the new candidate
          tsCount = 0;
          pushTs(lastPulse);
          pushTs(now);
          candidateUs = interval;
        }
      }
      lastPulse = now;
    } else {
      rejectStreak = 0;
      uint32_t n = max((uint32_t)1, (interval * 10 + expectedUs * 4) / (expectedUs * 10));

      if (n > maxFill) {
        resetTracker(now);
      } else {
        for (uint32_t k = 1; k < n; k++) {
          pushTs(lastPulse + (uint32_t)(((uint64_t)interval * k) / n));
          filledCount++;
        }
        pushTs(now);

        int span = min(tsCount - 1, windowPulses);
        if (span >= 1) {
          expectedUs = (ts[head] - ts[(head - span) & ringMask]) / (uint32_t)span;
        }
        lastPulse = now;
      }
    }
  }
  portEXIT_CRITICAL_ISR(&mux);
}

static bool  gStopped = true;
static bool  gHasRpm  = false;
static float gRpm     = 0.0f;

uint32_t nextSampleMs  = 0;
uint32_t nextDisplayMs = 0;

void setup() {
  Serial.begin(115200);
  Serial.setTxTimeoutMs(0);

  Wire.begin(sdaPin, sclPin);
  if (!display.begin()) Serial.println("Display not found");
  display.setBrightness(15);
  display.displayColon(false);

  pinMode(tachPin, INPUT);
  attachInterrupt(digitalPinToInterrupt(tachPin), onTachPulse, FALLING);

  Serial.println("# Mercedes W123 250 Tachometer Ready...");
  Serial.println("ms,rpm,raw_rpm,rejected,filled,min_us,max_us");

  nextSampleMs  = millis() + sampleMs;
  nextDisplayMs = millis() + displayMs;
}

void sampleAndLog() {
  uint32_t t[ringSize];
  int h = 0, cnt = 0;
  uint32_t rej, fil;
  bool stopped, locked;

  portENTER_CRITICAL(&mux);
  stopped = (tsCount == 0) || (((uint32_t)micros() - lastPulse) > timeoutUs);
  rej = rejectedCount;  rejectedCount = 0;
  fil = filledCount;    filledCount = 0;
  if (stopped) {
    tsCount = 0;
    head = 0;
    lastPulse = 0;
    expectedUs = 0;
    candidateUs = 0;
    rejectStreak = 0;
  } else {
    h = head;
    cnt = tsCount;
    locked = (expectedUs > 0);
    for (int i = 0; i < ringSize; i++) t[i] = ts[i];
  }
  portEXIT_CRITICAL(&mux);

  uint32_t ms = millis();
  gStopped = stopped;
  gHasRpm  = false;

  if (stopped) {
    gRpm = 0.0f;
    Serial.printf("%lu,0.0,0.0,%lu,%lu,,\n", (unsigned long)ms, (unsigned long)rej, (unsigned long)fil);
    return;
  }

  float rawRpm = 0.0f;
  bool haveRaw = (cnt >= 2);
  if (haveRaw) {
    uint32_t last = t[h] - t[(h - 1) & ringMask];
    if (last > 0) rawRpm = 60000000.0f / ((float)last * pulsesPerRev);
    else haveRaw = false;
  }

  bool haveSpan = (cnt >= windowPulses + 1);
  float spanRpm = 0.0f;
  uint32_t minI = 0xFFFFFFFFu, maxI = 0;
  if (haveSpan) {
    uint32_t span = t[h] - t[(h - windowPulses) & ringMask];
    if (span > 0) {
      spanRpm = ((float)windowPulses * 60000000.0f) / ((float)span * pulsesPerRev);
      for (int k = 0; k < windowPulses; k++) {
        uint32_t iv = t[(h - k) & ringMask] - t[(h - k - 1) & ringMask];
        if (iv < minI) minI = iv;
        if (iv > maxI) maxI = iv;
      }
    } else {
      haveSpan = false;
    }
  }

  // Only show RPM on the gauge once locked onto a valid interval
  if (locked && cnt >= 2) {
    int avail = min(cnt - 1, windowPulses);
    uint32_t s = t[h] - t[(h - avail) & ringMask];
    if (s > 0) {
      gHasRpm = true;
      gRpm = ((float)avail * 60000000.0f) / ((float)s * pulsesPerRev);
    }
  }

  Serial.printf("%lu,", (unsigned long)ms);
  if (haveSpan) Serial.printf("%.1f,", spanRpm); else Serial.print(",");
  if (haveRaw)  Serial.printf("%.1f,", rawRpm);  else Serial.print(",");
  Serial.printf("%lu,%lu,", (unsigned long)rej, (unsigned long)fil);
  if (haveSpan) Serial.printf("%lu,%lu\n", (unsigned long)minI, (unsigned long)maxI);
  else Serial.println(",");
}

void updateDisplay() {
  static bool blinkOn = false;
  static bool lastColon = false;
  static float dispRpm = -1.0f; // < 0 means uninitialized (snap on first reading)
  static uint8_t dashes[4] = {HT16K33_MINUS, HT16K33_MINUS, HT16K33_MINUS, HT16K33_MINUS};

  blinkOn = !blinkOn;
  bool wantColon = gStopped && blinkOn;
  if (wantColon != lastColon) {
    display.displayColon(wantColon);
    lastColon = wantColon;
  }

  if (gStopped) {
    dispRpm = -1.0f;
    display.displayInt(0);
  } else if (!gHasRpm) {
    dispRpm = -1.0f;
    display.display(dashes);
  } else {
    if (dispRpm < 0.0f) {
      dispRpm = gRpm; // snap immediately on startup instead of ramping from 0
    } else {
      dispRpm += displayEmaAlpha * (gRpm - dispRpm);
    }
    display.displayInt((int)roundf(dispRpm / displayStep) * displayStep);
  }
}

void loop() {
  uint32_t nowMs = millis();

  if ((int32_t)(nowMs - nextSampleMs) >= 0) {
    nextSampleMs += sampleMs;
    if ((int32_t)(nowMs - nextSampleMs) >= 0) nextSampleMs = nowMs + sampleMs;
    sampleAndLog();
  }

  if ((int32_t)(nowMs - nextDisplayMs) >= 0) {
    nextDisplayMs += displayMs;
    if ((int32_t)(nowMs - nextDisplayMs) >= 0) nextDisplayMs = nowMs + displayMs;
    updateDisplay();
  }

  delay(1);
}