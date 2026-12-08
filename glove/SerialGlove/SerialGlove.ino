// reads serial from the glove
// writes voltage data to serial
// logs voltage data to CSV on ESP32

// Thumb touches a fingertip -> the ESP32 sends "ON <note>" over USB.
// Let go -> it sends "OFF <note>". The Glove Piano web page plays the notes.
// Works with the "esp32 by Espressif Systems" board package, version 2.x or 3.x.
//
// PLOT mode: prints the voltage on each key pin for Arduino IDE > Tools > Serial Plotter.
// SAVE mode: records every sample to a CSV file in the ESP32's flash memory (LittleFS).
//            Each power-up or reset starts a new file: /rec001.csv, /rec002.csv, ...
//
// Serial commands (type in the Serial Monitor, or send from the Python helper):
//   stop        stop recording and close the file
//   start       start a new recording
//   list        list saved files and free space
//   dump N      print file N (for example "dump 1") between BEGIN and END lines
//   erase       delete all recordings
//
// Turn PLOT and SAVE off (false) when you use the Glove Piano web page, because the
// web page expects only the "ON"/"OFF" lines.

#include <LittleFS.h>

// ---------- Settings you can change ----------
const int MODE_CIRCUIT = 0;   // thumb pad wired to GND, touch thumb to a finger
const int MODE_TOUCH   = 1;   // capacitive: touch a pad with bare skin
const int MODE = MODE_CIRCUIT;

const int NUM_KEYS = 5;
const int KEY_PINS[NUM_KEYS]  = {4, 26, 25, 33, 32};      // GPIO numbers
const int KEY_NOTES[NUM_KEYS] = {60, 62, 64, 67, 69};     // MIDI notes: C4 D4 E4 G4 A4
const char* KEY_NAMES[NUM_KEYS] = {"palm/thumb", "index", "middle", "ring", "pinky"};

const bool PLOT = true;                  // true = print pin voltages for Serial Plotter
const bool SAVE = true;                  // true = record samples to a CSV file in flash
const unsigned long SAMPLE_MS = 10;      // time between samples (10 ms = 100 per second)
const int PLOT_EVERY = 2;                // plot every 2nd sample (50 lines per second)
const unsigned long FLUSH_MS = 1000;     // write buffered data to flash every second
const uint32_t MIN_FREE_BYTES = 20000;   // stop recording when free space drops below this

const bool DEBUG = false;            // true = print raw readings 5 times a second
const float TOUCH_RATIO = 0.70;      // touch mode: touched when reading < 70% of baseline
const unsigned long DEBOUNCE_MS = 30;

const bool USE_BUZZER = false;       // optional passive piezo buzzer
const int BUZZER_PIN = 25;           // buzzer + to GPIO 25, buzzer - to GND

// ---------- Program ----------
uint32_t baseline[NUM_KEYS];
bool pressed[NUM_KEYS];
bool lastRaw[NUM_KEYS];
unsigned long changedAt[NUM_KEYS];
unsigned long lastDebug = 0;
unsigned long lastSample = 0;
unsigned long lastFlush = 0;
unsigned long recStart = 0;
int sampleCount = 0;
int writesSinceCheck = 0;
float vals[NUM_KEYS];

bool fsReady = false;
bool recording = false;
int recId = 0;
File recFile;

uint32_t readRaw(int i) {
  if (MODE == MODE_CIRCUIT) return digitalRead(KEY_PINS[i]);   // 1 = open, 0 = closed
  return touchRead(KEY_PINS[i]);                                // smaller = touched
}

bool isTouched(int i) {
  if (MODE == MODE_CIRCUIT) return digitalRead(KEY_PINS[i]) == LOW;
  return touchRead(KEY_PINS[i]) < baseline[i] * TOUCH_RATIO;
}

// Circuit mode: voltage on the pin in volts (about 3.3 = open, near 0 = touching).
// Touch mode: the raw touch reading (not a voltage; smaller = touched).
float readPlotValue(int i) {
  if (MODE == MODE_CIRCUIT) {
    float volts = analogReadMilliVolts(KEY_PINS[i]) / 1000.0;
    pinMode(KEY_PINS[i], INPUT_PULLUP);   // analog reads can change the pin mode, so restore it
    return volts;
  }
  return touchRead(KEY_PINS[i]);
}

// Prints one line like:  min:0,max:3.3,GPIO4:3.280,GPIO13:3.281,...
void printPlot() {
  if (MODE == MODE_CIRCUIT) {
    Serial.print("min:0,max:3.3,");         // keeps the vertical axis fixed at 0 to 3.3 V
  }
  for (int i = 0; i < NUM_KEYS; i++) {
    if (i > 0) Serial.print(",");
    Serial.print("GPIO");
    Serial.print(KEY_PINS[i]);
    Serial.print(":");
    Serial.print(vals[i], 3);
  }
  Serial.println();
}

// ---------- Saving ----------
void stopRecording() {
  if (!recording) return;
  recFile.close();
  recording = false;
  Serial.print("Saved recording ");
  Serial.println(recId);
}

bool startRecording() {
  if (!fsReady || recording) return false;
  char path[20];
  int n = 1;
  for (; n < 1000; n++) {
    snprintf(path, sizeof(path), "/rec%03d.csv", n);
    if (!LittleFS.exists(path)) break;
  }
  if (n >= 1000) { Serial.println("Too many files, send: erase"); return false; }

  recFile = LittleFS.open(path, FILE_WRITE);
  if (!recFile) { Serial.println("Could not create file"); return false; }

  const char* prefix = (MODE == MODE_CIRCUIT) ? "volts_GPIO" : "touch_GPIO";
  recFile.print("t_ms");
  for (int i = 0; i < NUM_KEYS; i++) {
    recFile.print(",");
    recFile.print(prefix);
    recFile.print(KEY_PINS[i]);
  }
  recFile.print(",pressed_mask\n");           // bit i = 1 when key i is pressed

  recId = n;
  recording = true;
  recStart = millis();
  lastFlush = recStart;
  writesSinceCheck = 0;
  Serial.print("Recording to ");
  Serial.println(path);
  return true;
}

void writeSample(unsigned long now) {
  uint8_t mask = 0;
  for (int i = 0; i < NUM_KEYS; i++) if (pressed[i]) mask |= (1 << i);

  char line[96];
  int len = snprintf(line, sizeof(line), "%lu", now - recStart);
  for (int i = 0; i < NUM_KEYS; i++) {
    len += snprintf(line + len, sizeof(line) - len, ",%.3f", vals[i]);
  }
  len += snprintf(line + len, sizeof(line) - len, ",%u\n", mask);
  recFile.write((const uint8_t*)line, len);

  if (now - lastFlush >= FLUSH_MS) {
    recFile.flush();
    lastFlush = now;
  }

  if (++writesSinceCheck >= 100) {            // check free space about once per second
    writesSinceCheck = 0;
    if (LittleFS.totalBytes() - LittleFS.usedBytes() < MIN_FREE_BYTES) {
      Serial.println("Storage full, recording stopped");
      stopRecording();
    }
  }
}

void listFiles() {
  File root = LittleFS.open("/");
  File f = root.openNextFile();
  while (f) {
    Serial.print(f.name());
    Serial.print("  ");
    Serial.print(f.size());
    Serial.println(" bytes");
    f = root.openNextFile();
  }
  Serial.print("Free bytes: ");
  Serial.println(LittleFS.totalBytes() - LittleFS.usedBytes());
}

void dumpFile(int n) {
  char path[20];
  snprintf(path, sizeof(path), "/rec%03d.csv", n);
  if (!LittleFS.exists(path)) { Serial.println("No such file"); return; }
  File f = LittleFS.open(path, FILE_READ);
  Serial.print("BEGIN ");
  Serial.println(path);
  uint8_t buf[256];
  while (f.available()) {
    size_t len = f.read(buf, sizeof(buf));
    Serial.write(buf, len);
  }
  f.close();
  Serial.println("END");
}

void eraseAll() {
  char path[20];
  for (int n = 1; n < 1000; n++) {
    snprintf(path, sizeof(path), "/rec%03d.csv", n);
    if (LittleFS.exists(path)) LittleFS.remove(path);
  }
  Serial.println("Erased all recordings");
}

void handleCommands() {
  if (!Serial.available()) return;
  String cmd = Serial.readStringUntil('\n');
  cmd.trim();
  if (!fsReady) { Serial.println("Storage not available"); return; }

  if (cmd == "stop") {
    stopRecording();
  } else if (cmd == "start") {
    startRecording();
  } else if (cmd == "list") {
    listFiles();
  } else if (cmd == "erase") {
    stopRecording();
    eraseAll();
  } else if (cmd.startsWith("dump")) {
    int n = cmd.substring(4).toInt();
    if (n <= 0) n = recId;                    // "dump" alone = the latest recording
    stopRecording();
    dumpFile(n);
  }
}

// ---------- Buzzer ----------
float noteToHz(int note) {
  return 440.0 * pow(2.0, (note - 69) / 12.0);
}

void updateBuzzer() {
  if (!USE_BUZZER) return;
  for (int i = NUM_KEYS - 1; i >= 0; i--) {       // highest pressed key wins
    if (pressed[i]) { tone(BUZZER_PIN, (unsigned int)noteToHz(KEY_NOTES[i])); return; }
  }
  noTone(BUZZER_PIN);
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
    vals[i] = 0;
  }

  fsReady = LittleFS.begin(true);             // true = format the storage the first time
  if (!fsReady) Serial.println("LittleFS mount failed (check the partition scheme)");

  if (MODE == MODE_TOUCH) {
    if (!PLOT) Serial.println("Calibrating, don't touch the pads...");
    for (int i = 0; i < NUM_KEYS; i++) {
      uint32_t sum = 0;
      for (int s = 0; s < 16; s++) { sum += touchRead(KEY_PINS[i]); delay(10); }
      baseline[i] = sum / 16;
      if (!PLOT) {
        Serial.print("Baseline ");
        Serial.print(KEY_NAMES[i]);
        Serial.print(" (GPIO ");
        Serial.print(KEY_PINS[i]);
        Serial.print("): ");
        Serial.println(baseline[i]);
      }
    }
  }

  if (SAVE) startRecording();

  if (!PLOT) Serial.println(MODE == MODE_CIRCUIT ? "READY circuit mode" : "READY touch mode");
}

void loop() {
  unsigned long now = millis();

  handleCommands();

  for (int i = 0; i < NUM_KEYS; i++) {
    bool raw = isTouched(i);
    if (raw != lastRaw[i]) {            // reading changed: restart the debounce timer
      lastRaw[i] = raw;
      changedAt[i] = now;
    }
    if (raw != pressed[i] && now - changedAt[i] >= DEBOUNCE_MS) {
      pressed[i] = raw;
      if (!PLOT) {                      // ON/OFF text would clutter the plotter
        Serial.print(raw ? "ON " : "OFF ");
        Serial.println(KEY_NOTES[i]);
      }
      updateBuzzer();
    }
  }

  if ((PLOT || recording) && now - lastSample >= SAMPLE_MS) {
    lastSample = now;
    for (int i = 0; i < NUM_KEYS; i++) vals[i] = readPlotValue(i);
    sampleCount++;
    if (recording) writeSample(now);
    if (PLOT && sampleCount % PLOT_EVERY == 0) printPlot();
  }

  if (DEBUG && !PLOT && now - lastDebug >= 200) {
    lastDebug = now;
    Serial.print("RAW");
    for (int i = 0; i < NUM_KEYS; i++) {
      Serial.print(" ");
      Serial.print(KEY_NAMES[i]);
      Serial.print("=");
      Serial.print(readRaw(i));
    }
    Serial.println();
  }

  delay(2);
}