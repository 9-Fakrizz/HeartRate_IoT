#include <WiFi.h>
#include <PubSubClient.h>
#include <Wire.h>
#include "MAX30105.h"
#include "heartRate.h"
#include <Adafruit_MLX90614.h>
#include "soc/soc.h"
#include "soc/rtc_cntl_reg.h"

// ---------------- WIFI ----------------
const char* ssid = "winueng";
const char* password = "123456789";

// ---------------- THINGSBOARD ----------------
#define TB_SERVER  "demo.thingsboard.io"
#define TB_PORT    1883
#define TB_TOKEN   "SNw6X56haMgNB1GURtwR"
#define buzzer_pin 14

WiFiClient espClient;
PubSubClient client(espClient);

// ---------------- SENSORS ----------------
MAX30105 particleSensor;
Adafruit_MLX90614 mlx = Adafruit_MLX90614();

// ---------------- HEART RATE VARIABLES ----------------
const byte RATE_SIZE = 10;
byte rates[RATE_SIZE];
byte rateSpot = 0;
long lastBeat = 0;
float beatsPerMinute = 0;
float avgBPM = 0;
long timer0;
long timer1;

// --------------- TEMP VARIABLE ------------
float objectTempC  = 0;
float ambientTempC = 0;

// -------------- CONNECT WIFI ---------------
void connectWiFi() {
  Serial.print("Connecting to WiFi...");
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(300);
    Serial.print(".");
  }
  Serial.println("\nWiFi connected!");
}

// -------------- CONNECT THINGSBOARD ---------------
void connectThingsBoard() {
  while (!client.connected()) {
    Serial.print("Connecting to ThingsBoard...");
    char clientId[30];
    snprintf(clientId, sizeof(clientId), "ESP32_%lu", random(10000));
    if (client.connect(clientId, TB_TOKEN, NULL)) {
      Serial.println("connected!");
    } else {
      Serial.print(" failed, rc=");
      Serial.println(client.state());
      delay(2000);
    }
  }
}

// -------------- SETUP ---------------
void setup() {
  WRITE_PERI_REG(RTC_CNTL_BROWN_OUT_REG, 0);
  Serial.begin(115200);
  Wire.begin();

  connectWiFi();
  client.setServer(TB_SERVER, TB_PORT);

  // MAX30102
  if (!particleSensor.begin(Wire, I2C_SPEED_STANDARD)) {
    Serial.println("MAX30102 not found!");
    while (1);
  }
  particleSensor.setup();
  particleSensor.setPulseAmplitudeRed(0x0A);
  particleSensor.setPulseAmplitudeGreen(0);

  // MLX90614
  mlx.begin();
  timer0 = millis();
  timer1 = millis();
  pinMode(buzzer_pin, OUTPUT);
  digitalWrite(buzzer_pin, HIGH);
}

// -------------- LOOP ---------------
void loop() {
  if (!client.connected()) connectThingsBoard();
  client.loop();

  // ----------- READ MAX30102 --------------
  long irValue = particleSensor.getIR();

  if (checkForBeat(irValue)) {
    long delta = millis() - lastBeat;
    lastBeat = millis();
    beatsPerMinute = 60 / (delta / 1000.0);

    if (beatsPerMinute > 20 && beatsPerMinute < 255) {
      rates[rateSpot++] = (byte)beatsPerMinute;
      rateSpot %= RATE_SIZE;

      float sum = 0;
      for (byte i = 0; i < RATE_SIZE; i++) sum += rates[i];
      avgBPM = sum / RATE_SIZE;
    }
  }
  Serial.print("IR=");
  Serial.print(irValue);
  Serial.print(", BPM=");
  Serial.print(beatsPerMinute);
  Serial.print(", Avg BPM=");
  Serial.print(avgBPM);

  if (irValue < 50000)
    Serial.print(" No finger?");

  Serial.println();

  if(millis() - timer0 >= 5000){
    // ----------- READ MLX90614 --------------
      objectTempC  = mlx.readObjectTempC();
      ambientTempC = mlx.readAmbientTempC();

      // ----------- SEND MQTT (SAFE JSON) --------------
      char payload[200];
      snprintf(payload, sizeof(payload),
              "{\"bpm\":%.2f, \"avg_bpm\":%.2f, \"object_temp\":%.2f, \"ambient_temp\":%.2f, \"ir\":%ld}",
              beatsPerMinute, avgBPM, objectTempC, ambientTempC, irValue);

      client.publish("v1/devices/me/telemetry", payload);

      Serial.println(payload);
      Serial.println("---------------------");
      timer0 = millis();
  }

  if (avgBPM >= 100 && avgBPM < 120) {
    delay(500);
    digitalWrite(buzzer_pin, LOW);
    delay(500);
    digitalWrite(buzzer_pin, HIGH);
  } 
  else if (avgBPM >= 120 || objectTempC >= 38.5 ) {
    digitalWrite(buzzer_pin, LOW);
  }
  //delay(100);
}
