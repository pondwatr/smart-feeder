// =====================================================================
// Kalibrasi sensor Smart Feeder (interaktif lewat Serial Monitor).
//
// Upload : pio run -e kalibrasi -t upload --upload-port /dev/ttyACM0
// Monitor: pio device monitor -e kalibrasi --port /dev/ttyACM0
//
// Hasil kalibrasi dicetak; salin nilainya ke include/config.h.
// =====================================================================
#include <Arduino.h>
#include <HX711.h>
#include "config.h"

HX711 timbangan;

// Baca satu baris dari Serial Monitor (Enter = selesai, boleh kosong).
String bacaBaris() {
  while (!Serial.available()) delay(20);
  String s = Serial.readStringUntil('\n');
  s.trim();
  return s;
}

bool bacaAngka(float& nilai) {
  nilai = bacaBaris().toFloat();
  return nilai > 0;
}

float bacaJarakCm() {
  digitalWrite(PIN_TRIG, LOW);  delayMicroseconds(2);
  digitalWrite(PIN_TRIG, HIGH); delayMicroseconds(10);
  digitalWrite(PIN_TRIG, LOW);
  long d = pulseIn(PIN_ECHO, HIGH, 30000);
  return d == 0 ? -1 : d * 0.0343 / 2.0;
}

float rataJarak() {
  float jumlah = 0;
  int n = 0;
  for (int i = 0; i < 10; i++) {
    float j = bacaJarakCm();
    if (j > 0) { jumlah += j; n++; }
    delay(60);
  }
  return n ? jumlah / n : -1;
}

// ---------------- Load cell ----------------
void kalibrasiLoadcell() {
  Serial.println("\n== LOAD CELL ==");
  Serial.println("Kosongkan mangkuk (tanpa beban), lalu tekan Enter.");
  bacaBaris();

  timbangan.begin(PIN_HX_DT, PIN_HX_SCK);
  if (!timbangan.wait_ready_timeout(5000)) {
    Serial.println("HX711 tidak siap. Cek kabel DT/SCK, lalu ulangi.");
    return;
  }
  timbangan.set_scale();   // skala 1.0, kita hitung dari nilai mentah
  timbangan.tare();
  Serial.println("Tare selesai.");

  Serial.println("Letakkan beban yang sudah ditimbang, ketik beratnya (gram), lalu Enter.");
  float gram;
  if (!bacaAngka(gram)) {
    Serial.println("Berat tidak valid, dibatalkan.");
    return;
  }

  float mentah = timbangan.get_value(20);
  Serial.printf("Nilai mentah setelah tare: %.0f\n", mentah);
  if (mentah <= 0) {
    Serial.println("Nilai <= 0. Pastikan beban sudah terpasang dan kabel load cell benar.");
    return;
  }
  Serial.printf("SKALA_LOADCELL = %.1f   (ganti di include/config.h)\n", mentah / gram);
}

// ---------------- Ultrasonic ----------------
void kalibrasiUltrasonic() {
  Serial.println("\n== ULTRASONIC ==");
  pinMode(PIN_TRIG, OUTPUT);
  pinMode(PIN_ECHO, INPUT);

  Serial.println("Kosongkan wadah sampai dasarnya terlihat, lalu tekan Enter.");
  bacaBaris();
  float kosong = rataJarak();
  if (kosong < 0) {
    Serial.println("Tidak ada echo. Cek kabel TRIG/ECHO.");
    return;
  }
  Serial.printf("JARAK_KOSONG_CM = %.1f\n", kosong);

  Serial.println("Isi wadah sampai penuh, lalu tekan Enter.");
  bacaBaris();
  float penuh = rataJarak();
  if (penuh < 0) {
    Serial.println("Tidak ada echo. Cek kabel TRIG/ECHO.");
    return;
  }
  Serial.printf("JARAK_PENUH_CM = %.1f\n", penuh);

  if (penuh >= kosong)
    Serial.println("Peringatan: jarak penuh >= kosong. Cek posisi sensor/wadah.");
  else
    Serial.printf("Cek: selisih kosong-penuh = %.1f cm\n", kosong - penuh);
}

// ---------------- IR 2 kepala (reflektif, pin DO) ----------------
void cekIR() {
  Serial.println("\n== IR 2 kepala (reflektif, pin DO) ==");
  pinMode(PIN_IR, INPUT_PULLUP);

  Serial.println("Jauhkan objek dari sensor, lalu tekan Enter.");
  bacaBaris();
  int kosong = digitalRead(PIN_IR);

  Serial.println("Letakkan objek di depan sensor (sekitar 10 cm), lalu tekan Enter.");
  bacaBaris();
  int ada = digitalRead(PIN_IR);

  Serial.printf("DO kosong = %s, DO ada objek = %s\n",
                kosong ? "HIGH" : "LOW", ada ? "HIGH" : "LOW");
  if (kosong == ada) {
    Serial.println("DO tidak berubah. Putar potensiometer / cek kabel OUT.");
    return;
  }
  Serial.printf("IR_AKTIF_LOW = %s\n", ada == LOW ? "true" : "false");
  Serial.println("Setel potensiometer supaya hanya mendeteksi di jarak mangkuk.");
}

// ---------------- Menu ----------------
void setup() {
  Serial.begin(115200);
  // Tunggu Serial Monitor terbuka supaya banner/menu tidak hilang.
  while (!Serial) delay(10);
  delay(500);
  pinMode(PIN_BUZZER, OUTPUT);
  digitalWrite(PIN_BUZZER, LOW);
  pinMode(PIN_TRIG, OUTPUT);
  pinMode(PIN_ECHO, INPUT);
  pinMode(PIN_IR, INPUT_PULLUP);
  Serial.println("\nKalibrasi Smart Feeder");
}

void loop() {
  Serial.print("Pilih: 1 = load cell, 2 = ultrasonic, 3 = IR -> ");
  String p = bacaBaris();
  if (p == "1")      kalibrasiLoadcell();
  else if (p == "2") kalibrasiUltrasonic();
  else if (p == "3") cekIR();
  else               Serial.println("Pilihan tidak dikenal.");
  Serial.println();
}
