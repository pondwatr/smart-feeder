// Smart Feeder Kelompok 5 - uji logika komponen (ESP32-S3 N16R8)
// Belum ada WiFi/MQTT/Firebase. Perintah lewat Serial Monitor:
//   f = beri pakan manual   i = mode isi ulang on/off   1/2/3 = ukuran hewan kecil/sedang/besar
#include <ESP32Servo.h>
#include <HX711.h>

const int PIN_TRIG = 4, PIN_ECHO = 5;
const int PIN_HX_DT = 6, PIN_HX_SCK = 7;
const int PIN_IR = 15;          // FC-51: LOW = ada objek (di Wokwi: slide switch)
const int PIN_SERVO = 16, PIN_BUZZER = 17;

// --- Pengaturan (nanti diambil dari Firebase) ---
const float JARAK_PENUH_CM = 3.0;    // jarak sensor ke pakan saat wadah penuh
const float JARAK_KOSONG_CM = 20.0;  // jarak sensor ke dasar wadah
const float BATAS_STOK_PERSEN = 20.0;
const float BATAS_KOSONG_GRAM = 5.0;
const unsigned long IR_TAHAN_MS = 3000;   // objek harus diam >= 3 detik = kucing
const unsigned long IR_JEDA_SETELAH_TUTUP_MS = 1500;
const unsigned long ISI_ULANG_MS = 60000;
float porsiGram[] = {30, 50, 80};         // kecil, sedang, besar
int ukuranHewan = 1;                      // 0 kecil, 1 sedang, 2 besar

Servo servo;
HX711 timbangan;
bool katupTerbuka = false;
unsigned long waktuTutup = 0, irMulai = 0, isiUlangSampai = 0, alarmTerakhir = 0;
bool kucingTercatat = false;
float stokSebelumnya = -1;

float bacaJarakCm() {
  digitalWrite(PIN_TRIG, LOW);  delayMicroseconds(2);
  digitalWrite(PIN_TRIG, HIGH); delayMicroseconds(10);
  digitalWrite(PIN_TRIG, LOW);
  long durasi = pulseIn(PIN_ECHO, HIGH, 30000);
  return durasi * 0.0343 / 2.0;
}

float stokPersen(float jarak) {
  float p = (JARAK_KOSONG_CM - jarak) / (JARAK_KOSONG_CM - JARAK_PENUH_CM) * 100.0;
  return constrain(p, 0, 100);
}

void bunyi(int ms) { digitalWrite(PIN_BUZZER, HIGH); delay(ms); digitalWrite(PIN_BUZZER, LOW); }

void beriPakan(const char* sumber) {
  float awal = timbangan.get_units(5);
  float target = porsiGram[ukuranHewan];
  if (awal >= target) { Serial.printf("[%s] Mangkuk masih %.0f g, pakan dilewati\n", sumber, awal); return; }

  servo.attach(PIN_SERVO);
  servo.write(90); katupTerbuka = true;           // IR diabaikan selama katup terbuka
  unsigned long mulai = millis();
  while (timbangan.get_units(3) < target && millis() - mulai < 5000) delay(50);
  servo.write(0); delay(400); servo.detach();
  katupTerbuka = false; waktuTutup = millis();

  float akhir = timbangan.get_units(5);
  Serial.printf("[%s] Pakan keluar: %.0f -> %.0f g (target %.0f g)\n", sumber, awal, akhir, target);
  bunyi(150); delay(100); bunyi(150);             // tanda panggilan
  kucingTercatat = false;
}

void cekKucing() {
  // IR hanya aktif saat katup tertutup, tidak sedang isi ulang, dan sudah lewat jeda
  if (katupTerbuka || millis() < isiUlangSampai || millis() - waktuTutup < IR_JEDA_SETELAH_TUTUP_MS) {
    irMulai = 0; return;
  }
  if (digitalRead(PIN_IR) == LOW) {
    if (irMulai == 0) irMulai = millis();
    if (!kucingTercatat && millis() - irMulai >= IR_TAHAN_MS) {
      kucingTercatat = true;
      Serial.println("Kucing terdeteksi di mangkuk");
    }
  } else {
    irMulai = 0;   // objek cuma lewat (< 3 detik) tidak dihitung
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_TRIG, OUTPUT); pinMode(PIN_ECHO, INPUT);
  pinMode(PIN_IR, INPUT_PULLUP); pinMode(PIN_BUZZER, OUTPUT);
  timbangan.begin(PIN_HX_DT, PIN_HX_SCK);
  timbangan.set_scale(420.0);   // ganti dengan hasil kalibrasi load cell asli
  timbangan.tare();
  Serial.println("Smart Feeder siap. Perintah: f, i, 1, 2, 3");
}

void loop() {
  if (Serial.available()) {
    char c = Serial.read();
    if (c == 'f') beriPakan("manual");
    if (c == 'i') { isiUlangSampai = (millis() < isiUlangSampai) ? 0 : millis() + ISI_ULANG_MS;
                    Serial.println(millis() < isiUlangSampai ? "Mode isi ulang ON" : "Mode isi ulang OFF"); }
    if (c >= '1' && c <= '3') { ukuranHewan = c - '1'; Serial.printf("Porsi: %.0f g\n", porsiGram[ukuranHewan]); }
  }

  float stok = stokPersen(bacaJarakCm());
  float gram = timbangan.get_units(3);

  // Stok naik drastis = pemilik sedang isi ulang -> IR diabaikan sementara
  if (stokSebelumnya >= 0 && stok - stokSebelumnya > 15) {
    isiUlangSampai = millis() + ISI_ULANG_MS;
    Serial.println("Isi ulang terdeteksi, IR dinonaktifkan 60 detik");
  }
  stokSebelumnya = stok;

  if (stok < BATAS_STOK_PERSEN && millis() - alarmTerakhir > 10000) {
    alarmTerakhir = millis();
    Serial.println("PERINGATAN: stok pakan hampir habis");
    bunyi(800);
  }

  cekKucing();

  static unsigned long cetak = 0;
  if (millis() - cetak > 2000) {
    cetak = millis();
    Serial.printf("Stok %.0f%% | Mangkuk %.0f g (%s) | Kucing %s\n", stok, gram,
                  gram < BATAS_KOSONG_GRAM ? "kosong" : "ada", kucingTercatat ? "sudah datang" : "-");
  }
  delay(100);
}
