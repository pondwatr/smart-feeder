// =====================================================================
// Smart Feeder - Kelompok 5 (Tubes IRIS)
// FIRMWARE DIAGNOSTIK / UJI TIAP KOMPONEN (Serial Monitor 115200)
//
// Cara pakai:
//   Upload env [uji_komponen] -> buka Serial Monitor (115200) -> kirim huruf/angka menu.
//   Setelah selesai cek, upload kembali env default [esp32-s3-n16r8] (main.cpp).
// =====================================================================
#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <PubSubClient.h>
#include <ESP32Servo.h>
#include <HX711.h>
#include <time.h>
#include <math.h>
#include <ctype.h>

// ---------------- KONFIGURASI JARINGAN ----------------
const char* WIFI_SSID    = "Sadisal";
const char* WIFI_PASS    = "00000000";
const char* MQTT_HOST    = "broker.hivemq.com";
const int   MQTT_PORT    = 8883;
const char* FIREBASE_URL = "https://irisk5-default-rtdb.asia-southeast1.firebasedatabase.app";

// ---------------- PIN (ESP32-S3) ----------------
const int  PIN_TRIG    = 4, PIN_ECHO = 5;
const int  PIN_HX_DT   = 6, PIN_HX_SCK = 7;
const int  PIN_IR      = 15;
const int  PIN_SERVO   = 16, PIN_BUZZER = 17;
const int  SERVO_TUTUP = 90, SERVO_BUKA = 0;
const bool IR_AKTIF_LOW = true;

// ---------------- KALIBRASI AWAL ----------------
float       skalaAktif    = 482.43;
const float BERAT_HP_GRAM = 213.0;  // Samsung A55 5G tanpa casing

Servo servo;
HX711 timbangan;

char          modeLive       = '0';
unsigned long cetakTerakhir  = 0;
unsigned long irMulaiTerlihat = 0;

// =====================================================================
// Utilitas Sensor & Aktuator
// =====================================================================
float bacaJarakSekaliCm() {
  digitalWrite(PIN_TRIG, LOW);  delayMicroseconds(2);
  digitalWrite(PIN_TRIG, HIGH); delayMicroseconds(10);
  digitalWrite(PIN_TRIG, LOW);
  long durasi = pulseIn(PIN_ECHO, HIGH, 30000);
  if (durasi == 0) return -1;
  float jarak = durasi * 0.0343 / 2.0;
  if (jarak < 1.0f || jarak > 400.0f) return -1;
  return jarak;
}

float bacaJarakMedianCm() {
  float buf[5];
  int n = 0;
  for (int i = 0; i < 5; i++) {
    float j = bacaJarakSekaliCm();
    if (j > 0) buf[n++] = j;
    if (i < 4) delay(15);
  }
  if (n == 0) return -1;
  for (int i = 1; i < n; i++) {
    float key = buf[i];
    int k = i - 1;
    while (k >= 0 && buf[k] > key) {
      buf[k + 1] = buf[k];
      k--;
    }
    buf[k + 1] = key;
  }
  return buf[n / 2];
}

float hitungPersen(float jarak, float penuhCm, float kosongCm) {
  if (jarak < 0) return -1;
  float p = (kosongCm - jarak) / (kosongCm - penuhCm) * 100.0f;
  return constrain(p, 0.0f, 100.0f);
}

bool irAdaObjek() {
  return digitalRead(PIN_IR) == (IR_AKTIF_LOW ? LOW : HIGH);
}

void gerakServo(int sudut, int tungguMs = 450) {
  servo.attach(PIN_SERVO, 500, 2400);
  servo.write(sudut);
  delay(tungguMs);
  servo.detach();
}

void bunyi(int ms) {
  digitalWrite(PIN_BUZZER, HIGH);
  delay(ms);
  digitalWrite(PIN_BUZZER, LOW);
}

// =====================================================================
// Tampilan Menu & Pengujian Satu Kali
// =====================================================================
void cetakMenu() {
  Serial.println();
  Serial.println("=========================================================");
  Serial.println("   SMART FEEDER K5 - MENU UJI KOMPONEN (115200 baud)");
  Serial.println("=========================================================");
  Serial.println(" [1] Uji HC-SR04 (Live jarak cm + % stok)");
  Serial.println(" [2] Uji Load Cell HX711 (Live Raw, Offset, Delta, Gram)");
  Serial.println(" [t] Tare Load Cell (nol-kan saat mangkuk kosong)");
  Serial.println(" [k] Kalibrasi otomatis beban 213 g (Samsung A55 5G)");
  Serial.println(" [3] Uji Sensor IR FC-51 (Live status & durasi tahan)");
  Serial.println(" [4] Uji Servo Katup (Buka 0 deg 2 dtk -> Tutup 90 deg)");
  Serial.println(" [a] Servo ke BUKA (0 deg)   | [b] Servo ke TUTUP (90 deg)");
  Serial.println(" [s] Servo Sweep (90 -> 45 -> 0 -> 45 -> 90 deg)");
  Serial.println(" [5] Uji Buzzer (2x panggilan + 1x alarm panjang)");
  Serial.println(" [6] Uji Koneksi (WiFi + NTP + Firebase + MQTT EMQX)");
  Serial.println(" [7] Monitor SEMUA sensor sekaligus (Live)");
  Serial.println(" [0] Stop mode live          | [m/h] Tampilkan menu ini");
  Serial.println("=========================================================");
  Serial.printf(" Skala aktif HX711: %.2f | Ketik perintah lalu tekan Enter\n\n", skalaAktif);
}

void ujiTare() {
  if (!timbangan.wait_ready_timeout(500)) {
    Serial.println("[HX711] TIDAK SIAP! Cek kabel DT=GPIO6, SCK=GPIO7, VCC, GND.");
    return;
  }
  timbangan.tare(10);
  Serial.printf("[TARE] Selesai. Offset baru: %ld\n", timbangan.get_offset());
}

void ujiKalibrasiHp() {
  if (!timbangan.wait_ready_timeout(500)) {
    Serial.println("[HX711] TIDAK SIAP! Cek kabel DT=GPIO6, SCK=GPIO7, VCC, GND.");
    return;
  }
  double delta = timbangan.get_value(10);
  Serial.printf("[KALIBRASI] Delta terbaca (setelah tare): %.1f\n", delta);
  if (fabs(delta) < 5000.0) {
    Serial.println("[PERINGATAN] Delta terlalu kecil (< 5000) untuk beban 213 g!");
    Serial.println("  -> Pastikan sebelumnya sudah [t] Tare saat mangkuk kosong, lalu taruh HP 213 g.");
    Serial.println("  -> Cek celah/spacer batang load cell (harus bisa melentur bebas, tidak mentok alas).");
    Serial.println("  -> Cek kabel load cell ke HX711: Merah=E+, Hitam=E-, Putih=A-, Hijau=A+.");
    return;
  }
  skalaAktif = (float)(delta / BERAT_HP_GRAM);
  timbangan.set_scale(skalaAktif);
  Serial.printf("[OK] Kalibrasi berhasil! Untuk 213 g -> SKALA_LOADCELL = %.2f\n", skalaAktif);
  Serial.printf("     Verifikasi bacaan sekarang: %.1f g\n", timbangan.get_units(5));
  Serial.printf("     Salin nilai %.2f ke const float SKALA_LOADCELL di src/main.cpp\n", skalaAktif);
}

void ujiServoSiklus() {
  Serial.println("[SERVO] Buka katup (0 deg) selama 2 detik...");
  servo.attach(PIN_SERVO, 500, 2400);
  servo.write(SERVO_BUKA);
  delay(2000);
  Serial.println("[SERVO] Tutup katup (90 deg)...");
  servo.write(SERVO_TUTUP);
  delay(1000);
  servo.detach();
  Serial.println("[SERVO] Selesai & detach.");
}

void ujiServoSweep() {
  const int langkah[] = {90, 45, 0, 45, 90};
  Serial.println("[SERVO] Memulai sweep 90 -> 45 -> 0 -> 45 -> 90...");
  servo.attach(PIN_SERVO, 500, 2400);
  for (int i = 0; i < 5; i++) {
    Serial.printf("  -> sudut %d deg\n", langkah[i]);
    servo.write(langkah[i]);
    delay(700);
  }
  servo.detach();
  Serial.println("[SERVO] Sweep selesai.");
}

void ujiBuzzer() {
  Serial.println("[BUZZER] Tes bunyi panggilan (2x 150 ms)...");
  bunyi(150);
  delay(120);
  bunyi(150);
  delay(500);
  Serial.println("[BUZZER] Tes bunyi alarm stok habis (1x 800 ms)...");
  bunyi(800);
  Serial.println("[BUZZER] Selesai.");
}

void ujiKoneksi() {
  Serial.println("\n[KONEKSI] 1/4 Menyambung WiFi...");
  WiFi.mode(WIFI_STA);
  if (WiFi.status() != WL_CONNECTED) {
    WiFi.begin(WIFI_SSID, WIFI_PASS);
    unsigned long mulai = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - mulai < 15000) {
      delay(400);
      Serial.print(".");
    }
    Serial.println();
  }
  if (WiFi.status() != WL_CONNECTED) {
    Serial.printf("[WIFI] GAGAL tersambung ke \"%s\"\n", WIFI_SSID);
    return;
  }
  Serial.printf("[WIFI] OK | IP: %s | RSSI: %d dBm\n",
                WiFi.localIP().toString().c_str(), WiFi.RSSI());

  Serial.println("[KONEKSI] 2/4 Sinkronisasi NTP (WIB)...");
  configTime(7 * 3600, 0, "pool.ntp.org", "time.google.com");
  struct tm t;
  bool ntpOk = false;
  for (int i = 0; i < 10; i++) {
    if (getLocalTime(&t, 500) && time(nullptr) > 1700000000) {
      ntpOk = true;
      break;
    }
  }
  if (ntpOk) {
    char buf[24];
    strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &t);
    Serial.printf("[NTP] OK | Waktu WIB: %s\n", buf);
  } else {
    Serial.println("[NTP] GAGAL / timeout sinkronisasi jam.");
  }

  Serial.println("[KONEKSI] 3/4 Tes HTTP GET Firebase...");
  WiFiClientSecure klienFb;
  klienFb.setInsecure();
  HTTPClient http;
  http.setTimeout(5000);
  String url = String(FIREBASE_URL) + "/smartfeeder/pengaturan.json";
  if (http.begin(klienFb, url)) {
    int kode = http.GET();
    Serial.printf("[FIREBASE] HTTP %d (%s)\n", kode, kode == 200 ? "OK" : "GAGAL");
    if (kode == 200) {
      Serial.println("  Payload: " + http.getString());
    }
    http.end();
  } else {
    Serial.println("[FIREBASE] Gagal memulai koneksi HTTP.");
  }

  Serial.println("[KONEKSI] 4/4 Tes MQTT TLS ke broker.hivemq.io:8883...");
  WiFiClientSecure netMqtt;
  netMqtt.setInsecure();
  PubSubClient mqtt(netMqtt);
  mqtt.setServer(MQTT_HOST, MQTT_PORT);
  String id = "feeder-uji-" + String((uint32_t)ESP.getEfuseMac(), HEX);
  if (mqtt.connect(id.c_str())) {
    Serial.println("[MQTT] OK tersambung ke broker.hivemq.io:8883");
    mqtt.disconnect();
  } else {
    Serial.printf("[MQTT] GAGAL (state %d)\n", mqtt.state());
  }
  Serial.println("[KONEKSI] Pengecekan jaringan selesai.\n");
}

// =====================================================================
// Mode Live (Loop Periodik)
// =====================================================================
void jalanModeLive() {
  unsigned long sekarang = millis();

  if (modeLive == '1' && sekarang - cetakTerakhir >= 500) {
    cetakTerakhir = sekarang;
    float sekali = bacaJarakSekaliCm();
    float median = bacaJarakMedianCm();
    if (median < 0) {
      Serial.println("[HC-SR04] TIMEOUT / Tidak ada pantulan (cek VCC 5V, GND, TRIG=4, ECHO=5)");
    } else {
      float p16 = hitungPersen(median, 4.0f, 16.5f);
      float p19 = hitungPersen(median, 4.0f, 19.0f);
      Serial.printf("[HC-SR04] OK | 1x: %.1f cm | Median(5): %.1f cm | Stok(4-16.5): %.0f%% | Stok(4-19): %.0f%%\n",
                    sekali, median, p16, p19);
    }
  } else if (modeLive == '2' && sekarang - cetakTerakhir >= 400) {
    cetakTerakhir = sekarang;
    if (!timbangan.wait_ready_timeout(400)) {
      Serial.println("[HX711] TIMEOUT! Kabel DT(6)/SCK(7)/VCC/GND tidak merespons.");
    } else {
      long raw = timbangan.read();
      long offset = timbangan.get_offset();
      double delta = timbangan.get_value(3);
      float gram = timbangan.get_units(3);
      Serial.printf("[HX711] Raw: %ld | Offset: %ld | Delta: %.1f | Gram: %.1f g (skala %.2f)\n",
                    raw, offset, delta, gram, skalaAktif);
    }
  } else if (modeLive == '3' && sekarang - cetakTerakhir >= 250) {
    cetakTerakhir = sekarang;
    int lvl = digitalRead(PIN_IR);
    bool ada = irAdaObjek();
    if (ada) {
      if (irMulaiTerlihat == 0) irMulaiTerlihat = sekarang;
      float durasi = (sekarang - irMulaiTerlihat) / 1000.0f;
      Serial.printf("[IR] Pin=%s | ADA OBJEK | Tahan %.2f dtk %s\n",
                    lvl == LOW ? "LOW" : "HIGH", durasi,
                    durasi >= 3.0f ? "(>= 3 dtk: TERHITUNG HEWAN)" : "(belum 3 dtk)");
    } else {
      irMulaiTerlihat = 0;
      Serial.printf("[IR] Pin=%s | KOSONG\n", lvl == LOW ? "LOW" : "HIGH");
    }
  } else if (modeLive == '7' && sekarang - cetakTerakhir >= 500) {
    cetakTerakhir = sekarang;
    float j = bacaJarakMedianCm();
    bool hxOk = timbangan.wait_ready_timeout(200);
    bool ada = irAdaObjek();
    if (hxOk) {
      long raw = timbangan.read();
      double delta = timbangan.get_value(2);
      float gram = timbangan.get_units(2);
      Serial.printf("[ALL] HC-SR04: %.1f cm | HX711 Raw: %ld Delta: %.0f Gram: %.1f g | IR: %s\n",
                    j, raw, delta, gram, ada ? "ADA OBJEK" : "KOSONG");
    } else {
      Serial.printf("[ALL] HC-SR04: %.1f cm | HX711: TIDAK SIAP | IR: %s\n",
                    j, ada ? "ADA OBJEK" : "KOSONG");
    }
  }
}

void prosesPerintah(char c) {
  if (c == '\r' || c == '\n' || c == ' ') return;
  c = (char)tolower((unsigned char)c);

  if (c == '0') {
    modeLive = '0';
    irMulaiTerlihat = 0;
    Serial.println("[STOP] Mode live dihentikan. Ketik 'm' untuk lihat menu.");
  } else if (c == 'm' || c == 'h') {
    modeLive = '0';
    cetakMenu();
  } else if (c == '1' || c == '2' || c == '3' || c == '7') {
    modeLive = c;
    cetakTerakhir = 0;
    irMulaiTerlihat = 0;
    Serial.printf("[LIVE %c] Mulai memantau (kirim '0' untuk berhenti)...\n", c);
  } else if (c == 't') {
    ujiTare();
  } else if (c == 'k') {
    ujiKalibrasiHp();
  } else if (c == '4') {
    modeLive = '0';
    ujiServoSiklus();
  } else if (c == 'a') {
    modeLive = '0';
    Serial.println("[SERVO] Gerak ke BUKA (0 deg)...");
    gerakServo(SERVO_BUKA);
  } else if (c == 'b') {
    modeLive = '0';
    Serial.println("[SERVO] Gerak ke TUTUP (90 deg)...");
    gerakServo(SERVO_TUTUP);
  } else if (c == 's') {
    modeLive = '0';
    ujiServoSweep();
  } else if (c == '5') {
    modeLive = '0';
    ujiBuzzer();
  } else if (c == '6') {
    modeLive = '0';
    ujiKoneksi();
  } else {
    Serial.printf("[?] Perintah '%c' tidak dikenal. Ketik 'm' untuk menu.\n", c);
  }
}

// =====================================================================
void setup() {
  Serial.begin(115200);
  delay(600);

  pinMode(PIN_TRIG, OUTPUT);
  pinMode(PIN_ECHO, INPUT);
  pinMode(PIN_IR, INPUT_PULLUP);
  pinMode(PIN_BUZZER, OUTPUT);
  digitalWrite(PIN_BUZZER, LOW);

  gerakServo(SERVO_TUTUP, 400);

  timbangan.begin(PIN_HX_DT, PIN_HX_SCK);
  timbangan.set_scale(skalaAktif);
  if (timbangan.wait_ready_timeout(500)) {
    timbangan.tare(5);
  }

  cetakMenu();
}

void loop() {
  while (Serial.available()) {
    prosesPerintah((char)Serial.read());
  }
  jalanModeLive();
  delay(20);
}
