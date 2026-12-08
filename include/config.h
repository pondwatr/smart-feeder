// =====================================================================
// config.h - semua pengaturan Smart Feeder ada di sini
// Ubah file ini saja; main.cpp tidak perlu disentuh.
// =====================================================================
#pragma once

// ---------------- GANTI SESUAI AKUN KALIAN ----------------
const char *WIFI_SSID = "Rumah Kami 2.4G";
const char *WIFI_PASS = "10222024";
const char *MQTT_HOST = "broker.hivemq.com"; // broker publik gratis
const int MQTT_PORT = 8883;
const char *MQTT_USER = ""; // broker publik: tanpa login
const char *MQTT_PASS = "";
const char *FIREBASE_URL =
    "https://irisk5-default-rtdb.asia-southeast1.firebasedatabase.app";
const char *FIREBASE_AUTH = ""; // isi database secret kalau rules tidak dibuka

// ---------------- PIN (ESP32-S3) ----------------
const int PIN_TRIG = 4, PIN_ECHO = 5;
const int PIN_HX_DT = 6, PIN_HX_SCK = 7;
const int PIN_IR = 15;
const int PIN_SERVO = 16, PIN_BUZZER = 17;

// ---------------- KALIBRASI ALAT ----------------
const float SKALA_LOADCELL = 518.1; // 110363 raw / 213 g
const float JARAK_PENUH_CM = 14.0; // sensor -> permukaan pakan saat wadah penuh
const float JARAK_KOSONG_CM = 19.0;  // sensor -> dasar wadah
const float BATAS_KOSONG_GRAM = 5.0; // di bawah ini mangkuk dianggap kosong
const int SERVO_TUTUP = 0, SERVO_BUKA = 90;
const bool IR_AKTIF_LOW = true; // FC-51: LOW = ada objek

// ---------------- ATURAN WAKTU ----------------
const unsigned long IR_TAHAN_MS = 3000;   // objek >= 3 dtk baru dianggap hewan
const unsigned long IR_JEDA_MS = 1500;    // IR diabaikan setelah katup menutup
const unsigned long IR_PERGI_MS = 60000;  // hewan dianggap pergi setelah 60 dtk
const unsigned long ISI_ULANG_MS = 60000; // lama mode isi ulang
const unsigned long BATAS_KATUP_MS = 5000;  // katup maksimal terbuka
const unsigned long ALARM_ULANG_MS = 30000; // jeda bunyi alarm stok habis
const unsigned long LOG_STOK_MS = 600000; // log stok ke Firebase tiap 10 menit
const unsigned long MUAT_ULANG_MS =
    600000;                            // ambil ulang pengaturan tiap 10 menit
const float LONJAKAN_ISI_ULANG = 15.0; // stok naik > 15% = isi ulang

// ---------------- TOPIK MQTT ----------------
const char *T_STOK = "iriskel5-d79050/smartfeeder/stok";
const char *T_MANGKUK = "iriskel5-d79050/smartfeeder/mangkuk";
const char *T_HEWAN = "iriskel5-d79050/smartfeeder/hewan";
const char *T_STATUS = "iriskel5-d79050/smartfeeder/status";
const char *T_MODE = "iriskel5-d79050/smartfeeder/mode";
const char *T_ONLINE = "iriskel5-d79050/smartfeeder/online";
const char *T_PONG = "iriskel5-d79050/smartfeeder/pong";
const char *T_FEED = "iriskel5-d79050/smartfeeder/feed";
const char *T_ISIULANG = "iriskel5-d79050/smartfeeder/isiulang";
const char *T_RELOAD = "iriskel5-d79050/smartfeeder/reload";
const char *T_PING = "iriskel5-d79050/smartfeeder/ping";
