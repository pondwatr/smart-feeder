# Smart Feeder — Kelompok 5 (Tubes IRIS)

Sistem pemberi pakan hewan otomatis berbasis **ESP32-S3 N16R8** yang terhubung realtime ke **Dashboard Web (MQTT over WSS)** dan **Firebase Realtime Database**.

## Fitur Utama

- **Penakar Porsi Presisi (HX711 + Load Cell 5 kg):** Kalibrasi aktual (`SKALA_LOADCELL = 482.43`) mendukung beban mangkuk hingga **5.000 g (5 kg)** dengan deadband `2,5 g` sehingga penambahan **~5 g** tetap terbaca akurat.
- **Monitor Stok Wadah (HC-SR04):** Pembacaan jarak menggunakan **filter median 5 sampel** (rentang penuh `4,0 cm` – kosong `16,5 cm`) dan **histeresis `5%`** untuk mencegah alarm berulang di ambang batas.
- **Katup Servo Halus (`ESP32Servo`):** Membuka dan menutup katup secara bertahap (`90° ↔ 0°`) dan otomatis `detach()` saat diam.
- **Deteksi Hewan Anti Salah Picu (IR FC-51):** Objek harus bertahan `>= 3 detik` sebelum tercatat datang, diabaikan saat katup terbuka atau Mode Isi Ulang aktif, dan di-reset ke `pergi` setelah `> 60 detik` kosong.
- **Penjadwalan Harian Otomatis (NTP WIB):** Hingga 6 jadwal harian; otomatis **dilewati** bila di mangkuk masih tersisa pakan `>= 5 g` agar makanan tidak meluap.
- **Notifikasi Buzzer:** `3x beep` berulang saat stok pakan rendah/habis, dan `1x beep` setiap selesai memberi pakan.
- **Mode Isi Ulang (60 detik):** Menonaktifkan alarm buzzer & sensor IR sementara saat pemilik mengisi wadah (aktif lewat tombol web atau otomatis saat stok melonjak `> 15%`).
- **Dashboard Web & Riwayat Kejadian:** Kontrol realtime via **HiveMQ (`wss://broker.hivemq.com:8884/mqtt`)** dengan penyimpanan pengaturan & log (`log_pakan`, `log_hewan`, `log_stok`) ke **Firebase RTDB**.

---

## Struktur Proyek

```text
smart-feeder-pio/
├── platformio.ini        # Konfigurasi ESP32-S3 N16R8 & environment uji_komponen
├── src/
│   ├── main.cpp          # Firmware utama Smart Feeder
│   └── uji_komponen.cpp  # Firmware diagnostik interaktif tiap komponen (Serial 115200)
├── web/
│   └── dashboard.html    # Dashboard web tunggal (siap embed penuh di Google Sites)
└── PANDUAN.md            # Dokumentasi setup, kalibrasi, & troubleshooting lengkap
```

---

## Pinout Hardware (ESP32-S3)

| Komponen | Pin ESP32-S3 | Keterangan |
|---|---|---|
| Ultrasonik **HC-SR04** | `GPIO 4` (TRIG), `GPIO 5` (ECHO) | Sensor tinggi pakan di wadah |
| Timbangan **HX711** | `GPIO 6` (DT), `GPIO 7` (SCK) | Load cell 5 kg di bawah mangkuk |
| Sensor **IR FC-51** | `GPIO 15` (`INPUT_PULLUP`) | Deteksi hewan (`LOW` = ada objek) |
| **Servo Katup** | `GPIO 16` | `90°` = tutup, `0°` = buka |
| **Buzzer** | `GPIO 17` | 3x beep stok rendah, 1x beep pakan keluar |

---

## Topik MQTT (`broker.hivemq.com`)

- **ESP32 (TLS):** `broker.hivemq.com:8883`
- **Web Dashboard (WSS):** `wss://broker.hivemq.com:8884/mqtt`
- **Prefix Topik:** `irisk5_feeder/`

| Topik | Arah | Fungsi |
|---|---|---|
| `irisk5_feeder/stok` | ESP32 → Web | Persentase stok wadah (`0–100%`) |
| `irisk5_feeder/mangkuk` | ESP32 → Web | Berat pakan di mangkuk (`0–5000 g`) |
| `irisk5_feeder/hewan` | ESP32 → Web | Status `menunggu` / `datang` / `tidak_datang` / `pergi` |
| `irisk5_feeder/mode` | ESP32 → Web | Mode `normal` / `isi_ulang` |
| `irisk5_feeder/online` | ESP32 → Web | Status LWT `online` / `offline` |
| `irisk5_feeder/status` | ESP32 → Web | Pesan status/notifikasi |
| `irisk5_feeder/feed` | Web → ESP32 | Perintah kasih makan manual (gram) |
| `irisk5_feeder/isiulang` | Web → ESP32 | Aktif/matikan Mode Isi Ulang (`on`/`off`) |
| `irisk5_feeder/cfg_sync` | Web → ESP32 | Sinkronisasi JSON pengaturan langsung |
| `irisk5_feeder/reload` | Web → ESP32 | Muat ulang pengaturan dari Firebase |
| `irisk5_feeder/tare` | Web → ESP32 | Nol-kan timbangan mangkuk (`0 g`) |
| `irisk5_feeder/kalibrasi` | Web → ESP32 | Kalibrasi beban (mis. `"213"`, kosong = `213 g`, atau `"reset"`) |
| `irisk5_feeder/kalibrasi_info` | ESP32 → Web | Status kalibrasi JSON (`skala`, `offset`, `status`, `pesan`) |

---

## Build & Upload (PlatformIO)

Pastikan **saklar baterai dalam posisi OFF** saat mengunggah firmware lewat USB.

```bash
# Build & upload firmware utama (src/main.cpp)
pio run -e esp32-s3-n16r8 -t upload

# Build & upload mode uji komponen interaktif (src/uji_komponen.cpp)
pio run -e uji_komponen -t upload
```

Buka **Serial Monitor (`115200` baud)** untuk memantau log atau menjalankan menu uji komponen. Panduan instalasi lengkap, aturan Firebase, dan kalibrasi tersedia di [PANDUAN.md](PANDUAN.md).
