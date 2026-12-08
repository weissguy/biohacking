// simple demo, prints "ON <note>" or "OFF <note>" to trigger MIDI events

// Touch a key -> prints "ON <note>" over USB serial (for example "ON 62").
// Let go      -> prints "OFF <note>" (for example "OFF 62").
// Nothing else is printed. No plotting, no saving.
// Works with the "esp32 by Espressif Systems" board package, version 2.x or 3.x.

// ---------- Settings you can change ----------
const int MODE_CIRCUIT = 0;   // thumb pad wired to GND, touch thumb to a finger
const int MODE_TOUCH   = 1;   // capacitive: touch a pad with bare skin
const int MODE = MODE_CIRCUIT;

const int NUM_KEYS = 5;
const int KEY_PINS[NUM_KEYS]  = {27, 26, 25, 33, 32};      // GPIO numbers
const int KEY_NOTES[NUM_KEYS] = {60, 62, 64, 67, 69};     // MIDI notes: C4 D4 E4 G4 A4

const float TOUCH_RATIO = 0.70;      // touch mode: touched when reading < 70% of baseline
const unsigned long DEBOUNCE_MS = 30;

// ---------- Program ----------
uint32_t baseline[NUM_KEYS];
bool pressed[NUM_KEYS];
bool lastRaw[NUM_KEYS];
unsigned long changedAt[NUM_KEYS];

bool isTouched(int i) {
  if (MODE == MODE_CIRCUIT) return digitalRead(KEY_PINS[i]) == LOW;
  return touchRead(KEY_PINS[i]) < baseline[i] * TOUCH_RATIO;
}

float noteToHz(int note) {
  return 440.0 * pow(2.0, (note - 69) / 12.0);
}

void setup() {
  Serial.begin(115200);
  delay(1000);

  for (int i = 0; i < NUM_KEYS; i++) {
    if (MODE == MODE_CIRCUIT) pinMode(KEY_PINS[i], INPUT_PULLUP);
    pressed[i] = false;
    lastRaw[i] = false;
    changedAt[i] = 0;
    baseline[i] = 0;
  }

  if (MODE == MODE_TOUCH) {                       // calibrate silently: don't touch the pads
    for (int i = 0; i < NUM_KEYS; i++) {
      uint32_t sum = 0;
      for (int s = 0; s < 16; s++) { sum += touchRead(KEY_PINS[i]); delay(10); }
      baseline[i] = sum / 16;
    }
  }
}

void loop() {
  unsigned long now = millis();

  for (int i = 0; i < NUM_KEYS; i++) {
    bool raw = isTouched(i);
    if (raw != lastRaw[i]) {            // reading changed: restart the debounce timer
      lastRaw[i] = raw;
      changedAt[i] = now;
    }
    if (raw != pressed[i] && now - changedAt[i] >= DEBOUNCE_MS) {
      pressed[i] = raw;
      Serial.print(raw ? "ON " : "OFF ");
      Serial.println(KEY_NOTES[i]);     // for example "ON 62" or "OFF 62"
    }
  }

  delay(2);
}
