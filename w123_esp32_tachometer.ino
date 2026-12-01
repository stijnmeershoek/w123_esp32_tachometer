// ================================================================
// Mercedes W123 250 (6-Cylinder) ESP32-C3 Super Mini Tachometer
// Hardware: 4N35 Optocoupler on GPIO 3, external 4.7K pull-up to 3.3V
//           (R1 = 2.2K in series on pin 1, D1 = 1N4007 across pins 1-2,
//            no R2 divider resistor, no filter capacitors)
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

const uint32_t minPulseUs      = 2500;    // 400 Hz = 8,000 RPM debounce floor
const uint32_t timeoutUs       = 800000;  // 0.8 s (~25 RPM) = engine stopped
const int      winIntervals    = 12;      // intervals analyzed per 100 ms sample

const uint32_t sampleMs        = 100;     // 10 Hz calculation + CSV log
const uint32_t displayMs       = 250;     // 4 Hz display refresh
const int      displayStep     = 5;       // display rounding step
const float    displayEmaAlpha = 0.35f;   // 0.0-1.0 (lower = calmer needle)
// =================================================================

HT16K33 display(0x70);

const int ringSize = 16;                // power of 2 (>= winIntervals)
const int ringMask = ringSize - 1;

// ISR ring buffer of raw spark intervals (microseconds)
uint32_t ivBuf[ringSize] = {0};
int      ivHead          = 0;
int      ivCount         = 0;
uint32_t lastPulseUs     = 0;
uint32_t rejectedCount   = 0;

portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;

void IRAM_ATTR onTachPulse() {
  uint32_t now = (uint32_t)micros();

  portENTER_CRITICAL_ISR(&mux);
  if (lastPulseUs == 0) {
    lastPulseUs = now;
  } else {
    uint32_t dt = now - lastPulseUs;
    if (dt < minPulseUs) {
      rejectedCount++;
    } else if (dt > timeoutUs) {
      ivHead  = 0;
      ivCount = 0;
      lastPulseUs = now;
    } else {
      ivHead = (ivHead + 1) & ringMask;
      ivBuf[ivHead] = dt;
      if (ivCount < ringSize) ivCount++;
      lastPulseUs = now;
    }
  }
  portEXIT_CRITICAL_ISR(&mux);
}

static bool  gStopped = true;
static bool  gHasRpm  = false;
static float gRpm     = 0.0f;

uint32_t nextSampleMs  = 0;
uint32_t nextDisplayMs = 0;

static void sortU32(uint32_t *a, int n) {
  for (int i = 1; i < n; i++) {
    uint32_t key = a[i];
    int j = i - 1;
    while (j >= 0 && a[j] > key) {
      a[j + 1] = a[j];
      j--;
    }
    a[j + 1] = key;
  }
}

static uint32_t absDiffU32(uint32_t a, uint32_t b) {
  return (a > b) ? (a - b) : (b - a);
}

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
  Serial.println("ms,rpm,raw_rpm,rejected,min_us,max_us");

  nextSampleMs  = millis() + sampleMs;
  nextDisplayMs = millis() + displayMs;
}

void sampleAndLog() {
  uint32_t snap[ringSize];
  int h = 0, cnt = 0;
  uint32_t rej = 0;
  bool stopped = false;

  portENTER_CRITICAL(&mux);
  stopped = (lastPulseUs == 0) || (((uint32_t)micros() - lastPulseUs) > timeoutUs);
  rej = rejectedCount;
  rejectedCount = 0;
  if (stopped) {
    ivHead      = 0;
    ivCount     = 0;
    lastPulseUs = 0;
  } else {
    h   = ivHead;
    cnt = ivCount;
    for (int i = 0; i < ringSize; i++) snap[i] = ivBuf[i];
  }
  portEXIT_CRITICAL(&mux);

  uint32_t ms = millis();
  gStopped = stopped;
  gHasRpm  = false;

  if (stopped) {
    gRpm = 0.0f;
    Serial.printf("%lu,0.0,0.0,%lu,,\n", (unsigned long)ms, (unsigned long)rej);
    return;
  }

  float rawRpm = 0.0f;
  bool haveRaw = (cnt >= 1 && snap[h] > 0);
  if (haveRaw) {
    rawRpm = 60000000.0f / ((float)snap[h] * pulsesPerRev);
  }

  bool haveCalc = (cnt >= winIntervals);
  float calcRpm = 0.0f;
  uint32_t minI = 0, maxI = 0;

  if (haveCalc) {
    uint32_t iv[winIntervals];
    uint32_t sorted[winIntervals];
    for (int k = 0; k < winIntervals; k++) {
      uint32_t d = snap[(h - (winIntervals - 1 - k)) & ringMask];
      iv[k]     = d;
      sorted[k] = d;
    }
    sortU32(sorted, winIntervals);
    minI = sorted[0];
    maxI = sorted[winIntervals - 1];

    // 75th percentile is immune to split intervals (short) and up to 3 missed sparks (long)
    uint32_t refUs = sorted[(winIntervals * 3) / 4];

    // Coalesce split sub-intervals back into whole spark periods
    uint32_t merged[winIntervals];
    int mCount = 0;
    uint32_t acc = iv[0];
    for (int k = 1; k < winIntervals; k++) {
      if (absDiffU32(acc + iv[k], refUs) < absDiffU32(acc, refUs)) {
        acc += iv[k];
      } else {
        merged[mCount++] = acc;
        acc = iv[k];
      }
    }
    merged[mCount++] = acc;

    // Trim lowest and highest reconstructed cycle, then average the rest
    sortU32(merged, mCount);
    int trim = (mCount >= 4) ? 1 : 0;
    uint64_t sum = 0;
    int kept = 0;
    for (int k = trim; k < mCount - trim; k++) {
      sum += merged[k];
      kept++;
    }

    if (kept > 0 && sum > 0) {
      float meanUs = (float)sum / (float)kept;
      calcRpm = 60000000.0f / (meanUs * pulsesPerRev);
      gHasRpm = true;
      gRpm    = calcRpm;
    } else {
      haveCalc = false;
    }
  }

  Serial.printf("%lu,", (unsigned long)ms);
  if (haveCalc) Serial.printf("%.1f,", calcRpm); else Serial.print(",");
  if (haveRaw)  Serial.printf("%.1f,", rawRpm);  else Serial.print(",");
  Serial.printf("%lu,", (unsigned long)rej);
  if (haveCalc) Serial.printf("%lu,%lu\n", (unsigned long)minI, (unsigned long)maxI);
  else Serial.println(",");
}

void updateDisplay() {
  static bool blinkOn = false;
  static bool lastColon = false;
  static float dispRpm = -1.0f;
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
      dispRpm = gRpm;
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