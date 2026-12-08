// simple test for EPS32 connectivity & communication

void setup() {
  Serial.begin(115200);
  delay(1000);
}

void loop() {
  if (Serial.available() > 0) {
    int incomingByte = Serial.read();
    Serial.write(incomingByte);
  }
}
