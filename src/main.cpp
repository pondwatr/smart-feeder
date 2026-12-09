// =====================================================================
// Smart Feeder - Kelompok 5 (Tubes IRIS)
// Board  : ESP32-S3 N16R8 (PlatformIO, lihat platformio.ini)
// Library: diunduh otomatis lewat lib_deps di platformio.ini
//
// Network : WiFi + MQTT (broker publik broker.hivemq.com, TLS 8883)
// Data    : Firebase Realtime Database (REST API)
//
// Perintah Serial Monitor (pio device monitor, 115200):
//   f = beri pakan   i = mode isi ulang on/off   t = tare timbangan (0 g)
//   c = kalibrasi beban 213 g   r = reset skala   k = cek nilai mentah
// =====================================================================
#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <ESP32Servo.h>
#include <HX711.h>
#include <time.h>
#include <math.h>

// ---------------- GANTI SESUAI AKUN KALIAN ----------------
const char* WIFI_SSID     = "Sadisal";
const char* WIFI_PASS     = "00000000";
const char* MQTT_HOST     = "broker.hivemq.com"; // broker publik gratis
const int   MQTT_PORT     = 8883;
const char* MQTT_USER     = "";   // broker publik: tanpa login
const char* MQTT_PASS     = "";
const char* FIREBASE_URL  = "https://irisk5-default-rtdb.asia-southeast1.firebasedatabase.app";
const char* FIREBASE_AUTH = "";   // isi database secret kalau rules tidak dibuka

// ---------------- PIN (ESP32-S3) ----------------
const int PIN_TRIG = 4, PIN_ECHO = 5;
const int PIN_HX_DT = 6, PIN_HX_SCK = 7;
const int PIN_IR = 15;
const int PIN_SERVO = 16, PIN_BUZZER = 17;

// ---------------- KALIBRASI ALAT ----------------
const float SKALA_LOADCELL_DEFAULT  = 482.43; // hasil kalibrasi HP Samsung A55 5G (213 g)
const float BERAT_KALIBRASI_DEFAULT = 213.0;  // bobot acuan default (Samsung A55 5G tanpa casing)
float       skalaLoadcell           = SKALA_LOADCELL_DEFAULT;
const float JARAK_PENUH_CM    = 4.0;    // sensor -> permukaan pakan saat wadah penuh
const float JARAK_KOSONG_CM   = 16.5;   // jarak kosong aktual (terbaca ~16.7 cm)
const float HISTERESIS_STOK   = 5.0;    // alarm baru padam jika stok >= batas + 5%
const float BATAS_KOSONG_GRAM = 5.0;    // di bawah ini mangkuk dianggap kosong
const float DEADBAND_GRAM     = 2.5;    // di bawah 2.5 g dianggap 0 g (beban >= 5 g tetap terbaca)
const float MAX_MANGKUK_GRAM  = 5000.0; // batas maksimal berat mangkuk (5 kg)
const int   SERVO_TUTUP = 90, SERVO_BUKA = 0;
const bool  IR_AKTIF_LOW = true;        // FC-51: LOW = ada objek

// ---------------- ATURAN WAKTU ----------------
const unsigned long IR_TAHAN_MS       = 3000;    // objek >= 3 dtk baru dianggap hewan
const unsigned long IR_JEDA_MS        = 1500;    // IR diabaikan setelah katup menutup
const unsigned long IR_PERGI_MS       = 60000;   // hewan dianggap pergi setelah 60 dtk
const unsigned long ISI_ULANG_MS      = 60000;   // lama mode isi ulang
const unsigned long BATAS_KATUP_MS    = 5000;    // katup maksimal terbuka
const unsigned long ALARM_ULANG_MS    = 30000;   // jeda bunyi alarm stok habis
const unsigned long LOG_STOK_MS       = 600000;  // log stok ke Firebase tiap 10 menit
const unsigned long MUAT_ULANG_MS     = 600000;  // ambil ulang pengaturan tiap 10 menit
const float         LONJAKAN_ISI_ULANG = 15.0;   // stok naik > 15% = isi ulang

// ---------------- TOPIK MQTT ----------------
const char* T_STOK      = "irisk5_feeder/stok";
const char* T_MANGKUK   = "irisk5_feeder/mangkuk";
const char* T_HEWAN     = "irisk5_feeder/hewan";
const char* T_STATUS    = "irisk5_feeder/status";
const char* T_MODE      = "irisk5_feeder/mode";
const char* T_ONLINE    = "irisk5_feeder/online";
const char* T_PONG      = "irisk5_feeder/pong";
const char* T_FEED      = "irisk5_feeder/feed";
const char* T_ISIULANG  = "irisk5_feeder/isiulang";
const char* T_RELOAD    = "irisk5_feeder/reload";
const char* T_PING      = "irisk5_feeder/ping";
const char* T_CFG_SYNC       = "irisk5_feeder/cfg_sync";
const char* T_LOG_EVENT      = "irisk5_feeder/log_event";
const char* T_TARE           = "irisk5_feeder/tare";
const char* T_KALIBRASI      = "irisk5_feeder/kalibrasi";
const char* T_KALIBRASI_INFO = "irisk5_feeder/kalibrasi_info";

// ---------------- PENGATURAN (dari Firebase) ----------------
const int MAKS_JADWAL = 6;
struct Pengaturan {
  String jadwal[MAKS_JADWAL];
  int    jumlahJadwal;
  float  porsiGram;
  float  batasStok;
  int    timeoutHewanMenit;
} cfg;

WiFiClientSecure netMqtt;
PubSubClient mqtt(netMqtt);
Preferences pref;
Servo servo;
HX711 timbangan;

// ---------------- STATUS ----------------
float stokTerakhir = -1, gramTerakhir = 0, jarakTerakhir = -1;
bool  katupTerbuka = false, hewanTercatat = false, menungguHewan = false;
bool  alarmAktif = false, modeIsiUlangSebelumnya = false;
bool  perintahPakan = false, perluMuatUlang = false;
float porsiPerintah = 0;
bool  perintahTare = false, perintahKalibrasi = false, perintahResetKalibrasi = false;
float beratKalibrasiPerintah = BERAT_KALIBRASI_DEFAULT;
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
  if (!getLocalTime(&t, 10)) return "";
  char b[6];
  strftime(b, sizeof(b), "%H:%M", &t);
  return String(b);
}

bool modeIsiUlang() { return millis() < isiUlangSampai; }

void bunyi(int ms) {
  digitalWrite(PIN_BUZZER, HIGH); delay(ms); digitalWrite(PIN_BUZZER, LOW);
}
void bunyiPanggilan() { bunyi(220); }
void bunyiStokHabis() {
  for (int i = 0; i < 3; i++) {
    bunyi(180);
    if (i < 2) delay(140);
  }
}

void gerakServoHalus(int dari, int ke, int jedaMs = 12) {
  int langkah = (ke > dari) ? 1 : -1;
  for (int sudut = dari; sudut != ke; sudut += langkah) {
    servo.write(sudut);
    mqtt.loop();
    delay(jedaMs);
  }
  servo.write(ke);
}

void publish(const char* topik, const String& isi, bool retain = false) {
  if (mqtt.connected()) mqtt.publish(topik, isi.c_str(), retain);
}

void kirimStatus(const String& pesan) {
  Serial.println("[STATUS] " + pesan);
  publish(T_STATUS, pesan);
}

// =====================================================================
// Sensor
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

float bacaJarakCm() {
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

float hitungStok(float jarak) {
  if (jarak < 0) return stokTerakhir;  // pembacaan gagal, pakai nilai lama
  float p = (JARAK_KOSONG_CM - jarak) / (JARAK_KOSONG_CM - JARAK_PENUH_CM) * 100.0;
  return constrain(p, 0, 100);
}

float bacaGram(int sampel = 5) {
  if (!timbangan.wait_ready_timeout(200)) return gramTerakhir;
  float g = timbangan.get_units(sampel);
  if (g < DEADBAND_GRAM) g = 0.0f;
  return constrain(g, 0.0f, MAX_MANGKUK_GRAM);
}

bool irAdaObjek() {
  return digitalRead(PIN_IR) == (IR_AKTIF_LOW ? LOW : HIGH);
}

// =====================================================================
// Kalibrasi & Tare Load Cell (disimpan ke NVS & dilaporkan ke MQTT)
// =====================================================================
void kirimInfoKalibrasi(const char* status, const String& pesan, float beratAcuan = 0, double delta = 0, float gramCek = -1) {
  JsonDocument doc;
  doc["skala"]         = round(skalaLoadcell * 100.0) / 100.0;
  doc["offset"]        = timbangan.get_offset();
  doc["berat_default"] = BERAT_KALIBRASI_DEFAULT;
  doc["status"]        = status;
  doc["pesan"]         = pesan;
  if (beratAcuan > 0) {
    doc["berat_acuan"] = beratAcuan;
    doc["delta"]       = round(delta);
  }
  if (gramCek >= 0) {
    doc["gram_terbaca"] = round(gramCek * 10.0) / 10.0;
  }
  String out;
  serializeJson(doc, out);
  publish(T_KALIBRASI_INFO, out, true);
}

void jalankanTare() {
  if (!timbangan.wait_ready_timeout(500)) {
    kirimInfoKalibrasi("gagal", "Sensor HX711 tidak merespons saat tare");
    kirimStatus("Tare gagal: HX711 tidak siap");
    return;
  }
  timbangan.tare(10);
  gramTerakhir = 0;
  publish(T_MANGKUK, "0", true);
  kirimInfoKalibrasi("tare_ok", "Timbangan di-nolkan (0 g), siap taruh beban kalibrasi");
  kirimStatus("Timbangan berhasil di-tare (0 g)");
}

void jalankanKalibrasi(float beratAcuan) {
  if (beratAcuan < 5.0f || beratAcuan > MAX_MANGKUK_GRAM) beratAcuan = BERAT_KALIBRASI_DEFAULT;
  if (!timbangan.wait_ready_timeout(500)) {
    kirimInfoKalibrasi("gagal", "Sensor HX711 tidak merespons saat kalibrasi");
    kirimStatus("Kalibrasi gagal: HX711 tidak siap");
    return;
  }
  double delta = timbangan.get_value(10);
  if (fabs(delta) < 2000.0) {
    kirimInfoKalibrasi("gagal", "Beban terlalu kecil/kosong. Tare saat kosong, taruh beban (mis. HP 213 g), lalu Kalibrasi", beratAcuan, delta);
    kirimStatus("Kalibrasi gagal: beban belum terdeteksi");
    return;
  }
  float skalaBaru = (float)(delta / beratAcuan);
  if (isnan(skalaBaru) || fabs(skalaBaru) < 10.0f) {
    kirimInfoKalibrasi("gagal", "Nilai skala tidak valid, ulangi Tare & Kalibrasi", beratAcuan, delta);
    return;
  }
  skalaLoadcell = skalaBaru;
  timbangan.set_scale(skalaLoadcell);
  pref.putFloat("skala", skalaLoadcell);
  float cekGram = bacaGram(5);
  gramTerakhir = cekGram;
  publish(T_MANGKUK, String((long)round(cekGram)), true);
  String msg = "Kalibrasi berhasil (" + String((long)round(beratAcuan)) + " g), skala=" + String(skalaLoadcell, 2);
  kirimInfoKalibrasi("kalibrasi_ok", msg, beratAcuan, delta, cekGram);
  kirimStatus(msg);
}

void resetKalibrasi() {
  skalaLoadcell = SKALA_LOADCELL_DEFAULT;
  timbangan.set_scale(skalaLoadcell);
  pref.putFloat("skala", skalaLoadcell);
  kirimInfoKalibrasi("reset_ok", "Skala dikembalikan ke default " + String(skalaLoadcell, 2));
  kirimStatus("Skala load cell di-reset ke default (" + String(skalaLoadcell, 2) + ")");
}

// =====================================================================
// Firebase (REST API)
// =====================================================================
String urlFirebase(const String& path) {
  String u = String(FIREBASE_URL) + path + ".json";
  if (strlen(FIREBASE_AUTH) > 0) u += "?auth=" + String(FIREBASE_AUTH);
  return u;
}

bool firebase(const char* metode, const String& path, const String& isi = "", String* respon = nullptr) {
  if (WiFi.status() != WL_CONNECTED) return false;
  WiFiClientSecure klien;
  klien.setInsecure();
  HTTPClient http;
  http.setTimeout(5000);
  if (!http.begin(klien, urlFirebase(path))) return false;
  http.addHeader("Content-Type", "application/json");
  int kode;
  if (strcmp(metode, "GET") == 0)       kode = http.GET();
  else if (strcmp(metode, "POST") == 0) kode = http.POST(isi);
  else                                  kode = http.PUT(isi);
  if (respon && kode == 200) *respon = http.getString();
  http.end();
  if (kode != 200) Serial.printf("[FIREBASE] %s %s gagal (%d)\n", metode, path.c_str(), kode);
  return kode == 200;
}

void catatLog(const char* path, JsonDocument& doc) {
  doc["waktu"] = epochDetik();
  String isi;
  serializeJson(doc, isi);
  if (!firebase("POST", path, isi)) {
    const char* slash = strrchr(path, '/');
    doc["tipe_log"] = slash ? (slash + 1) : path;
    String bridgePayload;
    serializeJson(doc, bridgePayload);
    publish(T_LOG_EVENT, bridgePayload);
  }
}

void terapkanPengaturan(const String& json) {
  JsonDocument d;
  if (deserializeJson(d, json) || d.isNull()) return;
  JsonArray daftar = d["jadwal"].as<JsonArray>();
  if (!daftar.isNull()) {
    cfg.jumlahJadwal = 0;
    for (JsonVariant v : daftar) {
      if (cfg.jumlahJadwal < MAKS_JADWAL) cfg.jadwal[cfg.jumlahJadwal++] = v.as<String>();
    }
  }
  cfg.porsiGram         = d["porsi_gram"] | cfg.porsiGram;
  cfg.batasStok         = d["batas_stok_persen"] | cfg.batasStok;
  cfg.timeoutHewanMenit = d["timeout_hewan_menit"] | cfg.timeoutHewanMenit;
}

void muatPengaturan() {
  String json;
  if (firebase("GET", "/smartfeeder/pengaturan", "", &json) && json != "null") {
    pref.putString("cfg", json);   // simpan salinan untuk saat offline
    Serial.println("[CFG] Pengaturan diambil dari Firebase");
  } else {
    json = pref.getString("cfg", "");
    Serial.println("[CFG] Memakai pengaturan tersimpan");
  }
  if (json.length() > 0) terapkanPengaturan(json);

  Serial.printf("[CFG] Porsi %.0f g, batas stok %.0f%%, jadwal:", cfg.porsiGram, cfg.batasStok);
  for (int i = 0; i < cfg.jumlahJadwal; i++) Serial.print(" " + cfg.jadwal[i]);
  Serial.println();
  muatTerakhir = millis();
}

// =====================================================================
// MQTT
// =====================================================================
void onMqtt(char* topik, byte* payload, unsigned int panjang) {
  String t = topik, isi;
  for (unsigned int i = 0; i < panjang; i++) isi += (char)payload[i];

  if (t == T_PING) {               // uji latensi: langsung dipantulkan
    publish(T_PONG, isi);
  } else if (t == T_FEED) {        // dikerjakan di loop() agar callback tidak memblok
    perintahPakan = true;
    porsiPerintah = isi.toFloat();
  } else if (t == T_ISIULANG) {
    isiUlangSampai = (isi == "on") ? millis() + ISI_ULANG_MS : 0;
  } else if (t == T_RELOAD) {
    perluMuatUlang = true;
  } else if (t == T_CFG_SYNC) {
    terapkanPengaturan(isi);
    pref.putString("cfg", isi);
    Serial.println("[CFG] Sinkron dari MQTT cfg_sync");
  } else if (t == T_TARE) {
    perintahTare = true;
  } else if (t == T_KALIBRASI) {
    String clean = isi;
    clean.trim();
    clean.toLowerCase();
    if (clean == "reset") {
      perintahResetKalibrasi = true;
    } else {
      float w = clean.toFloat();
      beratKalibrasiPerintah = (w >= 5.0f && w <= MAX_MANGKUK_GRAM) ? w : BERAT_KALIBRASI_DEFAULT;
      perintahKalibrasi = true;
    }
  }
}

void sambungMqtt() {
  if (mqtt.connected() || WiFi.status() != WL_CONNECTED) return;
  static unsigned long cobaTerakhir = 0;
  if (millis() - cobaTerakhir < 5000) return;
  cobaTerakhir = millis();

  String id = "feeder-" + String((uint32_t)ESP.getEfuseMac(), HEX);
  Serial.print("[MQTT] Menyambung... ");
  const char* user = strlen(MQTT_USER) ? MQTT_USER : nullptr;
  const char* pass = strlen(MQTT_PASS) ? MQTT_PASS : nullptr;
  if (mqtt.connect(id.c_str(), user, pass, T_ONLINE, 1, true, "offline")) {
    Serial.println("tersambung");
    publish(T_ONLINE, "online", true);
    mqtt.subscribe(T_FEED);
    mqtt.subscribe(T_ISIULANG);
    mqtt.subscribe(T_RELOAD);
    mqtt.subscribe(T_PING);
    mqtt.subscribe(T_CFG_SYNC);
    mqtt.subscribe(T_TARE);
    mqtt.subscribe(T_KALIBRASI);
    publish(T_MODE, modeIsiUlang() ? "isi_ulang" : "normal", true);
    kirimInfoKalibrasi("siap", "Skala aktif " + String(skalaLoadcell, 2));
  } else {
    Serial.printf("gagal (state %d)\n", mqtt.state());
  }
}

// =====================================================================
// Pemberian pakan
// =====================================================================
void beriPakan(const char* sumber, float target) {
  target = constrain(target, 5.0f, MAX_MANGKUK_GRAM);
  float awal = bacaGram(5);
  JsonDocument data;
  data["sumber"] = sumber;
  data["target_gram"] = target;
  data["gram_awal"] = round(awal);

  bool mangkukMasihAda = (strcmp(sumber, "jadwal") == 0)
                           ? (awal >= BATAS_KOSONG_GRAM)
                           : (awal >= target);
  if (mangkukMasihAda) {
    data["status"] = "dilewati";
    kirimStatus("Mangkuk masih berisi " + String((long)round(awal)) + " g, pakan tidak dikeluarkan");
    catatLog("/smartfeeder/log_pakan", data);
    return;
  }

  servo.attach(PIN_SERVO, 500, 2400);
  servo.write(SERVO_TUTUP);
  delay(50);
  katupTerbuka = true;                        // IR diabaikan selama katup terbuka
  gerakServoHalus(SERVO_TUTUP, SERVO_BUKA, 12);
  unsigned long mulai = millis();
  float g = awal;
  while (g < target && millis() - mulai < BATAS_KATUP_MS) {
    g = bacaGram(2);
    mqtt.loop();
  }
  gerakServoHalus(SERVO_BUKA, SERVO_TUTUP, 12);
  delay(250);
  servo.detach();                             // servo tidak menarik arus saat diam
  katupTerbuka = false;
  waktuTutup = millis();

  float akhir = bacaGram(5);
  gramTerakhir = akhir;
  bool tercapai = akhir >= target * 0.9;
  bunyiPanggilan();

  data["gram_akhir"] = round(akhir);
  data["status"] = tercapai ? "keluar" : "kurang";
  catatLog("/smartfeeder/log_pakan", data);

  if (tercapai) kirimStatus("Pakan keluar " + String(akhir - awal, 0) + " g (" + sumber + ")");
  else          kirimStatus("Pakan hanya " + String(akhir, 0) + " g dari target " + String(target, 0) + " g, cek stok/katup");

  publish(T_MANGKUK, String((long)round(akhir)), true);
  publish(T_HEWAN, "menunggu", true);
  menungguHewan = true;
  hewanTercatat = false;
  waktuPakan = millis();
}

void cekJadwal() {
  if (!waktuValid()) return;
  String sekarang = jamMenit();
  if (sekarang == "" || sekarang == menitTerakhirDicek) return;
  menitTerakhirDicek = sekarang;
  for (int i = 0; i < cfg.jumlahJadwal; i++) {
    if (cfg.jadwal[i] == sekarang) { beriPakan("jadwal", cfg.porsiGram); return; }
  }
}

// =====================================================================
// Sensor IR (deteksi hewan) dengan aturan anti salah deteksi
// =====================================================================
void cekHewan() {
  bool irBolehAktif = !katupTerbuka && !modeIsiUlang() && (millis() - waktuTutup >= IR_JEDA_MS);
  if (!irBolehAktif) { irMulai = 0; return; }

  if (irAdaObjek()) {
    irTerakhirAda = millis();
    if (irMulai == 0) irMulai = millis();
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
    irMulai = 0;                                // objek cuma lewat: tidak dihitung
    if (hewanTercatat && millis() - irTerakhirAda > IR_PERGI_MS) {
      hewanTercatat = false;                    // siap mencatat kunjungan berikutnya
      publish(T_HEWAN, "pergi", true);
    }
  }

  if (menungguHewan && millis() - waktuPakan > (unsigned long)cfg.timeoutHewanMenit * 60000UL) {
    menungguHewan = false;
    publish(T_HEWAN, "tidak_datang", true);
    kirimStatus("Hewan belum datang " + String(cfg.timeoutHewanMenit) + " menit setelah pakan keluar");
    JsonDocument data;
    data["kejadian"] = "tidak_datang";
    catatLog("/smartfeeder/log_hewan", data);
  }
}

// =====================================================================
// Stok pakan (HC-SR04) + buzzer
// =====================================================================
void cekStok() {
  if (millis() - bacaStokTerakhir < 1000) return;
  bacaStokTerakhir = millis();

  float jarak = bacaJarakCm();
  if (jarak >= 0) jarakTerakhir = jarak;
  float stok = hitungStok(jarak);
  if (stok < 0) return;

  // Stok naik drastis = pemilik sedang mengisi ulang
  if (stokTerakhir >= 0 && stok - stokTerakhir > LONJAKAN_ISI_ULANG && !modeIsiUlang()) {
    isiUlangSampai = millis() + ISI_ULANG_MS;
    kirimStatus("Isi ulang terdeteksi, IR dan alarm dinonaktifkan sementara");
  }
  stokTerakhir = stok;

  if (!alarmAktif && stok < cfg.batasStok) {
    alarmAktif = true;
    kirimStatus("Stok pakan hampir habis (" + String((long)round(stok)) + "%)");
    JsonDocument data; data["stok_persen"] = round(stok); data["kejadian"] = "hampir_habis";
    catatLog("/smartfeeder/log_stok", data);
  } else if (alarmAktif && stok >= (cfg.batasStok + HISTERESIS_STOK)) {
    alarmAktif = false;
    alarmTerakhir = 0;
    kirimStatus("Stok pakan kembali aman (" + String((long)round(stok)) + "%)");
  }

  if (alarmAktif && !modeIsiUlang() && (alarmTerakhir == 0 || millis() - alarmTerakhir > ALARM_ULANG_MS)) {
    alarmTerakhir = millis();
    bunyiStokHabis();
  }

  if (millis() - logStokTerakhir > LOG_STOK_MS) {
    logStokTerakhir = millis();
    JsonDocument data; data["stok_persen"] = round(stok); data["kejadian"] = "berkala";
    catatLog("/smartfeeder/log_stok", data);
  }
}

// =====================================================================
// Serial (uji & kalibrasi)
// =====================================================================
void cekSerial() {
  if (!Serial.available()) return;
  char c = Serial.read();
  if (c == 'f') beriPakan("manual", cfg.porsiGram);
  if (c == 'i') isiUlangSampai = modeIsiUlang() ? 0 : millis() + ISI_ULANG_MS;
  if (c == 't') jalankanTare();
  if (c == 'c') jalankanKalibrasi(BERAT_KALIBRASI_DEFAULT);
  if (c == 'r') resetKalibrasi();
  if (c == 'k') Serial.printf("Kalibrasi -> Raw HX711: %.1f | Gram: %.1f g | Skala: %.2f | Jarak HC-SR04: %.1f cm\n", timbangan.get_value(10), timbangan.get_units(5), skalaLoadcell, bacaJarakCm());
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

  pref.begin("feeder", false);
  skalaLoadcell = pref.getFloat("skala", SKALA_LOADCELL_DEFAULT);
  if (isnan(skalaLoadcell) || fabs(skalaLoadcell) < 10.0f) skalaLoadcell = SKALA_LOADCELL_DEFAULT;

  timbangan.begin(PIN_HX_DT, PIN_HX_SCK);
  timbangan.set_scale(skalaLoadcell);

  // pengaturan bawaan sebelum Firebase terbaca
  cfg.jadwal[0] = "07:00"; cfg.jadwal[1] = "18:00"; cfg.jumlahJadwal = 2;
  cfg.porsiGram = 50; cfg.batasStok = 20; cfg.timeoutHewanMenit = 30;

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  Serial.print("[WIFI] Menyambung");
  unsigned long mulai = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - mulai < 15000) { delay(500); Serial.print("."); }
  Serial.println(WiFi.status() == WL_CONNECTED ? " OK " + WiFi.localIP().toString() : " gagal, lanjut offline");

  configTime(7 * 3600, 0, "pool.ntp.org", "time.google.com");   // WIB

  netMqtt.setInsecure();   // prototipe: tanpa verifikasi sertifikat
  mqtt.setServer(MQTT_HOST, MQTT_PORT);
  mqtt.setCallback(onMqtt);
  mqtt.setBufferSize(1024);

  muatPengaturan();
  sambungMqtt();
  if (timbangan.wait_ready_timeout(1000)) {
    timbangan.tare(10);                   // tare setelah warm-up singkat (mangkuk kosong)
    kirimInfoKalibrasi("siap", "Skala aktif " + String(skalaLoadcell, 2));
    Serial.println("[HX711] Timbangan di-tare siap");
  }
  Serial.printf("Smart Feeder siap (skala %.2f). Perintah: f, i, t, c, r, k\n", skalaLoadcell);
}

void loop() {
  sambungMqtt();
  mqtt.loop();
  cekSerial();

  if (perintahPakan) {
    perintahPakan = false;
    beriPakan("manual", porsiPerintah > 0 ? porsiPerintah : cfg.porsiGram);
  }
  if (perintahTare) {
    perintahTare = false;
    jalankanTare();
  }
  if (perintahKalibrasi) {
    perintahKalibrasi = false;
    jalankanKalibrasi(beratKalibrasiPerintah);
  }
  if (perintahResetKalibrasi) {
    perintahResetKalibrasi = false;
    resetKalibrasi();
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
    gramTerakhir = bacaGram(5);
    if (stokTerakhir >= 0) publish(T_STOK, String((long)round(stokTerakhir)), true);
    publish(T_MANGKUK, String((long)round(gramTerakhir)), true);
    Serial.printf("Stok %.0f%% (%.1f cm) | Mangkuk %.0f g | IR %s | %s\n", stokTerakhir, jarakTerakhir, gramTerakhir,
                  irAdaObjek() ? "ada objek" : "-", isiUlang ? "isi ulang" : "normal");
  }
  delay(20);
}
