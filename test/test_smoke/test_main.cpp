// =====================================================================
// Smoke test komponen Smart Feeder (hardware-in-the-loop).
//
// Jalankan dari root proyek:
//   pio test -e esp32-s3-n16r8 -f test_smoke --upload-port /dev/ttyACM0
//
// Semua komponen harus terpasang sesuai pin di include/config.h.
// Uji WiFi/MQTT/Firebase otomatis di-skip kalau WIFI_SSID belum diisi.
// =====================================================================
#include <Arduino.h>
#include <unity.h>

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <PubSubClient.h>
#include <ESP32Servo.h>
#include <HX711.h>

#include "config.h"

// Sambungkan WiFi sekali, dipakai ulang oleh uji jaringan berikutnya.
static bool wifiSiap() {
  if (strcmp(WIFI_SSID, "NAMA_WIFI") == 0) return false;
  if (WiFi.status() == WL_CONNECTED) return true;
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  unsigned long mulai = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - mulai < 15000) delay(250);
  return WiFi.status() == WL_CONNECTED;
}

// ---------------- WiFi / jaringan ----------------
void test_wifi() {
  if (strcmp(WIFI_SSID, "NAMA_WIFI") == 0) {
    TEST_IGNORE_MESSAGE("WIFI_SSID belum diisi di include/config.h");
  }
  TEST_ASSERT_TRUE_MESSAGE(wifiSiap(), "WiFi gagal tersambung (cek SSID/password/2,4 GHz)");
  Serial.println("  IP " + WiFi.localIP().toString());
}

// ---------------- HC-SR04 ----------------
void test_ultrasonic() {
  pinMode(PIN_TRIG, OUTPUT);
  pinMode(PIN_ECHO, INPUT);
  digitalWrite(PIN_TRIG, LOW);  delayMicroseconds(2);
  digitalWrite(PIN_TRIG, HIGH); delayMicroseconds(10);
  digitalWrite(PIN_TRIG, LOW);
  long durasi = pulseIn(PIN_ECHO, HIGH, 30000);
  float jarak = durasi * 0.0343 / 2.0;
  Serial.printf("  echo %ld us (%.1f cm)\n", durasi, jarak);
  TEST_ASSERT_GREATER_THAN_MESSAGE(0, durasi, "HC-SR04 tidak membalas, cek kabel TRIG/ECHO");
}

// ---------------- HX711 + load cell ----------------
void test_loadcell() {
  HX711 timbangan;
  timbangan.begin(PIN_HX_DT, PIN_HX_SCK);
  TEST_ASSERT_TRUE_MESSAGE(timbangan.wait_ready_timeout(2000),
                           "HX711 tidak siap, cek kabel DT/SCK dan catu 3V3");
  long mentah = timbangan.read();
  Serial.printf("  raw %ld\n", mentah);
  TEST_ASSERT_TRUE_MESSAGE(mentah != 0, "HX711 mengembalikan 0, cek load cell");
}

// ---------------- Servo katup ----------------
void test_servo() {
  Servo servo;
  int kanal = servo.attach(PIN_SERVO, 500, 2400);
  TEST_ASSERT_GREATER_OR_EQUAL_MESSAGE(0, kanal, "Servo gagal attach (timer/PWM penuh)");
  servo.write(SERVO_BUKA);
  delay(500);
  servo.write(SERVO_TUTUP);
  delay(500);
  servo.detach();
}

// ---------------- IR photodiode (receiver saja, pin DO) ----------------
void test_ir() {
  // Modul photodiode + LM393: DO = digital output dari comparator.
  // Tidak ada emitter, jadi DO mengikuti cahaya IR yang diterima,
  // bukan pantulan. Nilai LOW/HIGH tergantung potensiometer modul.
  pinMode(PIN_IR, INPUT_PULLUP);
  delay(10);
  int nilai = digitalRead(PIN_IR);
  Serial.printf("  IR DO %s (putar potensiometer bila threshold meleset)\n",
                nilai == LOW ? "LOW" : "HIGH");
}

// ---------------- Buzzer ----------------
void test_buzzer() {
  pinMode(PIN_BUZZER, OUTPUT);
  digitalWrite(PIN_BUZZER, HIGH);
  TEST_ASSERT_EQUAL_MESSAGE(HIGH, digitalRead(PIN_BUZZER), "Buzzer tidak bisa diset HIGH");
  digitalWrite(PIN_BUZZER, LOW);
  TEST_ASSERT_EQUAL_MESSAGE(LOW, digitalRead(PIN_BUZZER), "Buzzer tidak bisa diset LOW");
}

// ---------------- MQTT (HiveMQ) ----------------
void test_mqtt() {
  if (strcmp(WIFI_SSID, "NAMA_WIFI") == 0) {
    TEST_IGNORE_MESSAGE("WIFI_SSID belum diisi");
  }
  if (!wifiSiap()) {
    TEST_IGNORE_MESSAGE("WiFi tidak tersambung");
  }
  WiFiClientSecure net;
  net.setInsecure();
  PubSubClient mqtt(net);
  mqtt.setServer(MQTT_HOST, MQTT_PORT);
  String id = "smoke-" + String((uint32_t)ESP.getEfuseMac(), HEX);
  bool tersambung = mqtt.connect(id.c_str());
  Serial.printf("  MQTT state %d\n", mqtt.state());
  TEST_ASSERT_TRUE_MESSAGE(tersambung, "MQTT gagal tersambung ke broker");
  String topik = "iriskel5-d79050/smartfeeder/smoke";
  TEST_ASSERT_TRUE_MESSAGE(mqtt.publish(topik.c_str(), "smoke test"), "MQTT publish gagal");
  mqtt.disconnect();
}

// ---------------- Firebase RTDB ----------------
void test_firebase() {
  if (strcmp(WIFI_SSID, "NAMA_WIFI") == 0) {
    TEST_IGNORE_MESSAGE("WIFI_SSID belum diisi");
  }
  if (!wifiSiap()) {
    TEST_IGNORE_MESSAGE("WiFi tidak tersambung");
  }
  WiFiClientSecure net;
  net.setInsecure();
  HTTPClient http;
  http.setTimeout(5000);
  TEST_ASSERT_TRUE_MESSAGE(http.begin(net, String(FIREBASE_URL) + "/smartfeeder.json"),
                           "URL Firebase tidak valid");
  int kode = http.GET();
  http.end();
  Serial.printf("  HTTP %d\n", kode);
  TEST_ASSERT_EQUAL_MESSAGE(200, kode, "Firebase menolak (cek rules/URL)");
}

// =====================================================================
void setup() {
  delay(500);   // beri waktu Serial USB siap; baud diatur runner PlatformIO
  UNITY_BEGIN();
  RUN_TEST(test_wifi);
  RUN_TEST(test_ultrasonic);
  RUN_TEST(test_loadcell);
  RUN_TEST(test_servo);
  RUN_TEST(test_ir);
  RUN_TEST(test_buzzer);
  RUN_TEST(test_mqtt);
  RUN_TEST(test_firebase);
  UNITY_END();
}

void loop() {
  delay(1000);
}
