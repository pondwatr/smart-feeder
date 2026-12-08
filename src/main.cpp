// =====================================================================
// Smart Feeder - Kelompok 5 (Tubes IRIS)
// Board  : ESP32-S3 N16R8 (PlatformIO, lihat platformio.ini)
// Library: diunduh otomatis lewat lib_deps di platformio.ini
//
// Network : WiFi + MQTT (broker publik broker.hivemq.com, TLS 8883)
// Data    : Firebase Realtime Database (REST API)
//
// Perintah Serial Monitor (pio device monitor, 115200):
//   f = beri pakan   i = mode isi ulang on/off   t = tare timbangan
//   k = tampilkan nilai mentah load cell (untuk kalibrasi)
// =====================================================================
#include <Arduino.h>
#include <ArduinoJson.h>
#include <ESP32Servo.h>
#include <HTTPClient.h>
#include <HX711.h>
#include <Preferences.h>
#include <PubSubClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <time.h>

#include "config.h" // WiFi, broker, Firebase, pin, kalibrasi, topik

// ---------------- PENGATURAN (dari Firebase) ----------------
const int MAKS_JADWAL = 6;
struct Pengaturan {
  String jadwal[MAKS_JADWAL];
  int jumlahJadwal;
  float porsiGram;
  float batasStok;
  int timeoutHewanMenit;
} cfg;

WiFiClientSecure netMqtt;
PubSubClient mqtt(netMqtt);
Preferences pref;
Servo servo;
HX711 timbangan;

// ---------------- STATUS ----------------
float stokTerakhir = -1, gramTerakhir = 0;
bool katupTerbuka = false, hewanTercatat = false, menungguHewan = false;
bool alarmAktif = false, modeIsiUlangSebelumnya = false;
bool perintahPakan = false, perluMuatUlang = false;
float porsiPerintah = 0;
unsigned long waktuTutup = 0, irMulai = 0, irTerakhirAda = 0, waktuPakan = 0;
unsigned long isiUlangSampai = 0, alarmTerakhir = 0, logStokTerakhir = 0;
unsigned long kirimTerakhir = 0, muatTerakhir = 0, bacaStokTerakhir = 0;
String menitTerakhirDicek = "";

// =====================================================================
// Utilitas
// =====================================================================
bool waktuValid() { return time(nullptr) > 1700000000; }
uint32_t epochDetik() { return (uint32_t)time(nullptr); }

String jamMenit() {
  struct tm t;
  if (!getLocalTime(&t, 10))
    return "";
  char b[6];
  strftime(b, sizeof(b), "%H:%M", &t);
  return String(b);
}

bool modeIsiUlang() { return millis() < isiUlangSampai; }

void bunyi(int ms) {
  digitalWrite(PIN_BUZZER, HIGH);
  delay(ms);
  digitalWrite(PIN_BUZZER, LOW);
}
void bunyiPanggilan() {
  bunyi(150);
  delay(120);
  bunyi(150);
}

void publish(const char *topik, const String &isi, bool retain = false) {
  if (mqtt.connected())
    mqtt.publish(topik, isi.c_str(), retain);
}

void kirimStatus(const String &pesan) {
  Serial.println("[STATUS] " + pesan);
  publish(T_STATUS, pesan);
}

// =====================================================================
// Sensor
// =====================================================================
float bacaJarakCm() {
  digitalWrite(PIN_TRIG, LOW);
  delayMicroseconds(2);
  digitalWrite(PIN_TRIG, HIGH);
  delayMicroseconds(10);
  digitalWrite(PIN_TRIG, LOW);
  long durasi = pulseIn(PIN_ECHO, HIGH, 30000);
  if (durasi == 0)
    return -1;
  return durasi * 0.0343 / 2.0;
}

float hitungStok(float jarak) {
  if (jarak < 0)
    return stokTerakhir; // pembacaan gagal, pakai nilai lama
  float h = (JARAK_KOSONG_CM - jarak) / (JARAK_KOSONG_CM - JARAK_PENUH_CM);
  h = constrain(h, 0.0, 1.0);
  return 100.0 * h * h; // wadah segitiga terbalik: volume ~ h^2
}

float bacaGram(int sampel = 3) {
  if (!timbangan.wait_ready_timeout(200))
    return gramTerakhir;
  float g = timbangan.get_units(sampel);
  return g < 0 ? 0 : g;
}

bool irAdaObjek() { return digitalRead(PIN_IR) == (IR_AKTIF_LOW ? LOW : HIGH); }

// =====================================================================
// Firebase (REST API)
// =====================================================================
String urlFirebase(const String &path) {
  String u = String(FIREBASE_URL) + path + ".json";
  if (strlen(FIREBASE_AUTH) > 0)
    u += "?auth=" + String(FIREBASE_AUTH);
  return u;
}

bool firebase(const char *metode, const String &path, const String &isi = "",
              String *respon = nullptr) {
  if (WiFi.status() != WL_CONNECTED)
    return false;
  WiFiClientSecure klien;
  klien.setInsecure();
  HTTPClient http;
  http.setTimeout(5000);
  if (!http.begin(klien, urlFirebase(path)))
    return false;
  http.addHeader("Content-Type", "application/json");
  int kode;
  if (strcmp(metode, "GET") == 0)
    kode = http.GET();
  else if (strcmp(metode, "POST") == 0)
    kode = http.POST(isi);
  else
    kode = http.PUT(isi);
  if (respon && kode == 200)
    *respon = http.getString();
  http.end();
  if (kode != 200)
    Serial.printf("[FIREBASE] %s %s gagal (%d)\n", metode, path.c_str(), kode);
  return kode == 200;
}

void catatLog(const char *path, JsonDocument &doc) {
  doc["waktu"] = epochDetik();
  String isi;
  serializeJson(doc, isi);
  firebase("POST", path, isi);
}

void terapkanPengaturan(const String &json) {
  JsonDocument d;
  if (deserializeJson(d, json) || d.isNull())
    return;
  JsonArray daftar = d["jadwal"].as<JsonArray>();
  if (!daftar.isNull()) {
    cfg.jumlahJadwal = 0;
    for (JsonVariant v : daftar) {
      if (cfg.jumlahJadwal < MAKS_JADWAL)
        cfg.jadwal[cfg.jumlahJadwal++] = v.as<String>();
    }
  }
  cfg.porsiGram = d["porsi_gram"] | cfg.porsiGram;
  cfg.batasStok = d["batas_stok_persen"] | cfg.batasStok;
  cfg.timeoutHewanMenit = d["timeout_hewan_menit"] | cfg.timeoutHewanMenit;
}

void muatPengaturan() {
  String json;
  if (firebase("GET", "/smartfeeder/pengaturan", "", &json) && json != "null") {
    pref.putString("cfg", json); // simpan salinan untuk saat offline
    Serial.println("[CFG] Pengaturan diambil dari Firebase");
  } else {
    json = pref.getString("cfg", "");
    Serial.println("[CFG] Memakai pengaturan tersimpan");
  }
  if (json.length() > 0)
    terapkanPengaturan(json);

  Serial.printf("[CFG] Porsi %.0f g, batas stok %.0f%%, jadwal:", cfg.porsiGram,
                cfg.batasStok);
  for (int i = 0; i < cfg.jumlahJadwal; i++)
    Serial.print(" " + cfg.jadwal[i]);
  Serial.println();
  muatTerakhir = millis();
}

// =====================================================================
// MQTT
// =====================================================================
void onMqtt(char *topik, byte *payload, unsigned int panjang) {
  String t = topik, isi;
  for (unsigned int i = 0; i < panjang; i++)
    isi += (char)payload[i];

  if (t == T_PING) { // uji latensi: langsung dipantulkan
    publish(T_PONG, isi);
  } else if (t == T_FEED) { // dikerjakan di loop() agar callback tidak memblok
    perintahPakan = true;
    porsiPerintah = isi.toFloat();
  } else if (t == T_ISIULANG) {
    isiUlangSampai = (isi == "on") ? millis() + ISI_ULANG_MS : 0;
  } else if (t == T_RELOAD) {
    perluMuatUlang = true;
  }
}

void sambungMqtt() {
  if (mqtt.connected() || WiFi.status() != WL_CONNECTED)
    return;
  static unsigned long cobaTerakhir = 0;
  if (millis() - cobaTerakhir < 5000)
    return;
  cobaTerakhir = millis();

  String id = "feeder-" + String((uint32_t)ESP.getEfuseMac(), HEX);
  Serial.print("[MQTT] Menyambung... ");
  const char *user = strlen(MQTT_USER) ? MQTT_USER : nullptr;
  const char *pass = strlen(MQTT_PASS) ? MQTT_PASS : nullptr;
  if (mqtt.connect(id.c_str(), user, pass, T_ONLINE, 1, true, "offline")) {
    Serial.println("tersambung");
    publish(T_ONLINE, "online", true);
    mqtt.subscribe(T_FEED);
    mqtt.subscribe(T_ISIULANG);
    mqtt.subscribe(T_RELOAD);
    mqtt.subscribe(T_PING);
    publish(T_MODE, modeIsiUlang() ? "isi_ulang" : "normal", true);
  } else {
    Serial.printf("gagal (state %d)\n", mqtt.state());
  }
}

// =====================================================================
// Pemberian pakan
// =====================================================================
void beriPakan(const char *sumber, float target) {
  float awal = bacaGram(5);
  JsonDocument data;
  data["sumber"] = sumber;
  data["target_gram"] = target;
  data["gram_awal"] = round(awal);

  if (awal >= target) {
    data["status"] = "dilewati";
    kirimStatus("Mangkuk masih berisi " + String(awal, 0) +
                " g, pakan tidak dikeluarkan");
    catatLog("/smartfeeder/log_pakan", data);
    return;
  }

  servo.attach(PIN_SERVO, 500, 2400);
  servo.write(SERVO_BUKA);
  katupTerbuka = true; // IR diabaikan selama katup terbuka
  unsigned long mulai = millis();
  float g = awal;
  while (g < target && millis() - mulai < BATAS_KATUP_MS) {
    g = bacaGram(2);
    mqtt.loop();
  }
  servo.write(SERVO_TUTUP);
  delay(400);
  servo.detach(); // servo tidak menarik arus saat diam
  katupTerbuka = false;
  waktuTutup = millis();

  float akhir = bacaGram(5);
  gramTerakhir = akhir;
  bool tercapai = akhir >= target * 0.9;
  bunyiPanggilan();

  data["gram_akhir"] = round(akhir);
  data["status"] = tercapai ? "keluar" : "kurang";
  catatLog("/smartfeeder/log_pakan", data);

  if (tercapai)
    kirimStatus("Pakan keluar " + String(akhir - awal, 0) + " g (" + sumber +
                ")");
  else
    kirimStatus("Pakan hanya " + String(akhir, 0) + " g dari target " +
                String(target, 0) + " g, cek stok/katup");

  publish(T_MANGKUK, String(akhir, 0), true);
  publish(T_HEWAN, "menunggu", true);
  menungguHewan = true;
  hewanTercatat = false;
  waktuPakan = millis();
}

void cekJadwal() {
  if (!waktuValid())
    return;
  String sekarang = jamMenit();
  if (sekarang == "" || sekarang == menitTerakhirDicek)
    return;
  menitTerakhirDicek = sekarang;
  for (int i = 0; i < cfg.jumlahJadwal; i++) {
    if (cfg.jadwal[i] == sekarang) {
      beriPakan("jadwal", cfg.porsiGram);
      return;
    }
  }
}

// =====================================================================
// Sensor IR (deteksi hewan) dengan aturan anti salah deteksi
// =====================================================================
void cekHewan() {
  bool irBolehAktif =
      !katupTerbuka && !modeIsiUlang() && (millis() - waktuTutup >= IR_JEDA_MS);
  if (!irBolehAktif) {
    irMulai = 0;
    return;
  }

  if (irAdaObjek()) {
    irTerakhirAda = millis();
    if (irMulai == 0)
      irMulai = millis();
    if (!hewanTercatat && millis() - irMulai >= IR_TAHAN_MS) {
      hewanTercatat = true;
      menungguHewan = false;
      publish(T_HEWAN, "datang", true);
      kirimStatus("Hewan datang ke mangkuk");
      JsonDocument data;
      data["kejadian"] = "datang";
      data["gram_mangkuk"] = round(gramTerakhir);
      catatLog("/smartfeeder/log_hewan", data);
    }
  } else {
    irMulai = 0; // objek cuma lewat: tidak dihitung
    if (hewanTercatat && millis() - irTerakhirAda > IR_PERGI_MS) {
      hewanTercatat = false; // siap mencatat kunjungan berikutnya
      publish(T_HEWAN, "pergi", true);
    }
  }

  if (menungguHewan &&
      millis() - waktuPakan > (unsigned long)cfg.timeoutHewanMenit * 60000UL) {
    menungguHewan = false;
    publish(T_HEWAN, "tidak_datang", true);
    kirimStatus("Hewan belum datang " + String(cfg.timeoutHewanMenit) +
                " menit setelah pakan keluar");
    JsonDocument data;
    data["kejadian"] = "tidak_datang";
    catatLog("/smartfeeder/log_hewan", data);
  }
}

// =====================================================================
// Stok pakan (HC-SR04) + buzzer
// =====================================================================
void cekStok() {
  if (millis() - bacaStokTerakhir < 1000)
    return;
  bacaStokTerakhir = millis();

  float stok = hitungStok(bacaJarakCm());
  if (stok < 0)
    return;

  // Stok naik drastis = pemilik sedang mengisi ulang
  if (stokTerakhir >= 0 && stok - stokTerakhir > LONJAKAN_ISI_ULANG &&
      !modeIsiUlang()) {
    isiUlangSampai = millis() + ISI_ULANG_MS;
    kirimStatus("Isi ulang terdeteksi, IR dan alarm dinonaktifkan sementara");
  }
  stokTerakhir = stok;

  bool habis = stok < cfg.batasStok;
  if (habis && !alarmAktif) {
    alarmAktif = true;
    kirimStatus("Stok pakan hampir habis (" + String(stok, 0) + "%)");
    JsonDocument data;
    data["stok_persen"] = round(stok);
    data["kejadian"] = "hampir_habis";
    catatLog("/smartfeeder/log_stok", data);
  } else if (!habis && alarmAktif) {
    alarmAktif = false;
    kirimStatus("Stok pakan kembali aman (" + String(stok, 0) + "%)");
  }

  if (alarmAktif && !modeIsiUlang() &&
      millis() - alarmTerakhir > ALARM_ULANG_MS) {
    alarmTerakhir = millis();
    bunyi(800);
  }

  if (millis() - logStokTerakhir > LOG_STOK_MS) {
    logStokTerakhir = millis();
    JsonDocument data;
    data["stok_persen"] = round(stok);
    data["kejadian"] = "berkala";
    catatLog("/smartfeeder/log_stok", data);
  }
}

// =====================================================================
// Serial (uji & kalibrasi)
// =====================================================================
void cekSerial() {
  if (!Serial.available())
    return;
  char c = Serial.read();
  if (c == 'f')
    beriPakan("manual", cfg.porsiGram);
  if (c == 'i')
    isiUlangSampai = modeIsiUlang() ? 0 : millis() + ISI_ULANG_MS;
  if (c == 't') {
    timbangan.tare();
    Serial.println("Timbangan di-tare");
  }
  if (c == 'k')
    Serial.printf("Nilai mentah (setelah tare): %.1f\n",
                  timbangan.get_value(10));
}

// =====================================================================
void setup() {
  Serial.begin(115200);
  delay(500);
  pinMode(PIN_TRIG, OUTPUT);
  pinMode(PIN_ECHO, INPUT);
  pinMode(PIN_IR, INPUT_PULLUP);
  pinMode(PIN_BUZZER, OUTPUT);
  digitalWrite(PIN_BUZZER, LOW);

  servo.attach(PIN_SERVO, 500, 2400);
  servo.write(SERVO_TUTUP);
  delay(400);
  servo.detach();

  timbangan.begin(PIN_HX_DT, PIN_HX_SCK);
  timbangan.set_scale(SKALA_LOADCELL);
  timbangan.tare(); // nyalakan saat mangkuk kosong

  // pengaturan bawaan sebelum Firebase terbaca
  cfg.jadwal[0] = "07:00";
  cfg.jadwal[1] = "18:00";
  cfg.jumlahJadwal = 2;
  cfg.porsiGram = 50;
  cfg.batasStok = 20;
  cfg.timeoutHewanMenit = 30;
  pref.begin("feeder", false);

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  Serial.print("[WIFI] Menyambung");
  unsigned long mulai = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - mulai < 15000) {
    delay(500);
    Serial.print(".");
  }
  Serial.println(WiFi.status() == WL_CONNECTED
                     ? " OK " + WiFi.localIP().toString()
                     : " gagal, lanjut offline");

  configTime(7 * 3600, 0, "pool.ntp.org", "time.google.com"); // WIB

  netMqtt.setInsecure(); // prototipe: tanpa verifikasi sertifikat
  mqtt.setServer(MQTT_HOST, MQTT_PORT);
  mqtt.setCallback(onMqtt);
  mqtt.setBufferSize(512);

  muatPengaturan();
  sambungMqtt();
  Serial.println("Smart Feeder siap. Perintah: f, i, t, k");
}

void loop() {
  sambungMqtt();
  mqtt.loop();
  cekSerial();

  if (perintahPakan) {
    perintahPakan = false;
    beriPakan("manual", porsiPerintah > 0 ? porsiPerintah : cfg.porsiGram);
  }
  if (perluMuatUlang || millis() - muatTerakhir > MUAT_ULANG_MS) {
    perluMuatUlang = false;
    muatPengaturan();
  }

  cekJadwal();
  cekStok();
  cekHewan();

  bool isiUlang = modeIsiUlang();
  if (isiUlang != modeIsiUlangSebelumnya) {
    modeIsiUlangSebelumnya = isiUlang;
    publish(T_MODE, isiUlang ? "isi_ulang" : "normal", true);
    kirimStatus(isiUlang ? "Mode isi ulang aktif" : "Mode isi ulang selesai");
  }

  if (millis() - kirimTerakhir > 2000) {
    kirimTerakhir = millis();
    gramTerakhir = bacaGram(3);
    publish(T_STOK, String(stokTerakhir, 0), true);
    publish(T_MANGKUK, String(gramTerakhir, 0), true);
    Serial.printf("Stok %.0f%% | Mangkuk %.0f g | IR %s | %s\n", stokTerakhir,
                  gramTerakhir, irAdaObjek() ? "ada objek" : "-",
                  isiUlang ? "isi ulang" : "normal");
  }
  delay(20);
}
