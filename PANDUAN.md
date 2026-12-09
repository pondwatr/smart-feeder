# Panduan Setup Smart Feeder – Kelompok 5 (Tubes IRIS)

Isi proyek PlatformIO:
- `platformio.ini` – konfigurasi board ESP32-S3 N16R8, dua environment (`esp32-s3-n16r8` dan `uji_komponen`), serta daftar library
- `src/main.cpp` – program utama ESP32-S3 (WiFi, MQTT TLS, Firebase REST API, sensor, servo halus, buzzer, & jadwal otomatis)
- `src/uji_komponen.cpp` – firmware diagnostik interaktif lewat Serial Monitor (`115200` baud) untuk menguji tiap komponen & kalibrasi
- `web/dashboard.html` – halaman web dashboard siap tempel ke Google Sites (*Full page embed*)
- `PANDUAN.md` – panduan setup, kalibrasi, & troubleshooting

Urutan kerja yang disarankan: rakit rangkaian → uji komponen pakai `uji_komponen` → siapkan Firebase → upload program utama → pasang dashboard → kalibrasi & uji end-to-end.

---

## 1. Broker MQTT (HiveMQ publik, gratis)

Dipakai broker publik **broker.hivemq.com**: tanpa daftar, tanpa username/password.

| Dipakai oleh | Alamat | Port |
|---|---|---|
| ESP32 | `broker.hivemq.com` | `8883` (TLS). Kalau jaringan memblokir port 8883, ganti `MQTT_PORT` ke `1883` dan ubah `WiFiClientSecure netMqtt` ke `WiFiClient netMqtt` (hapus baris `netMqtt.setInsecure()`) |
| Website | `wss://broker.hivemq.com:8884/mqtt` | `8884` (WebSocket TLS, wajib karena Google Sites memakai HTTPS) |

Karena broker ini dipakai bersama secara publik, semua topik memakai awalan unik:
`irisk5_feeder/...`
Awalan ini sudah terisi di `src/main.cpp` (konstanta `T_...`) dan `web/dashboard.html` (konstanta `P`). Jika diganti, pastikan sama di keduanya.

Uji broker tanpa alat: gunakan HiveMQ WebSocket Client (`hivemq.com/demos/websocket-client`) ke `broker.hivemq.com` port `8884`, lalu subscribe `irisk5_feeder/#`. Semua pesan alat dan dashboard akan terlihat di sana.

---

## 2. Firebase Realtime Database

Database kelompok: `https://irisk5-default-rtdb.asia-southeast1.firebasedatabase.app` (sudah terisi di `src/main.cpp` dan `web/dashboard.html`).

Rules yang dipakai (tab **Rules**, lalu **Publish**). Khusus prototipe, hanya membuka path `smartfeeder`:

```json
{
  "rules": {
    ".read": false,
    ".write": false,
    "smartfeeder": { ".read": true, ".write": true }
  }
}
```

Cek cepat: buka `https://irisk5-default-rtdb.asia-southeast1.firebasedatabase.app/smartfeeder.json` di browser. Hasil `null` (atau JSON data) = rules benar; `Permission denied` = rules belum di-publish.

Struktur data yang terbentuk otomatis:
```text
smartfeeder/
  pengaturan/  jadwal[], porsi_gram, batas_stok_persen, timeout_hewan_menit
  log_pakan/   { waktu, sumber, target_gram, gram_awal, gram_akhir, status }
  log_hewan/   { waktu, kejadian, gram_mangkuk }
  log_stok/    { waktu, stok_persen, kejadian }
```
`waktu` disimpan dalam detik (Unix epoch). Pengaturan tersimpan di Firebase dan langsung disinkronkan ke ESP32 lewat topik `irisk5_feeder/cfg_sync` maupun `irisk5_feeder/reload`.

---

## 3. Upload Program (PlatformIO di VS Code)

1. Instal ekstensi **PlatformIO IDE** di VS Code.
2. **File → Open Folder** → pilih folder `smart-feeder-pio` (yang berisi `platformio.ini`).
3. Tunggu PlatformIO mengunduh platform ESP32 dan library pada `lib_deps`.
4. Di `platformio.ini` terdapat dua environment:
   - `esp32-s3-n16r8` (default): menjalankan `src/main.cpp` (firmware utama Smart Feeder).
   - `uji_komponen`: menjalankan `src/uji_komponen.cpp` (menu uji komponen lewat Serial Monitor).
5. Buka `src/main.cpp`, sesuaikan `WIFI_SSID` dan `WIFI_PASS` (ESP32 hanya mendukung WiFi **2,4 GHz**).
6. Colok ESP32-S3 lewat port **UART/COM** (board CH343 menggunakan `-DARDUINO_USB_CDC_ON_BOOT=0` yang sudah disetel di `platformio.ini`).
7. **Matikan saklar baterai** saat upload agar suplai USB dan step-down baterai tidak bertabrakan.
8. Klik ikon ✓ (**Build**), lalu → (**Upload**). Jika gagal menyambung: tahan tombol **BOOT**, tekan **RST**, lepas BOOT, lalu upload lagi.
9. Klik ikon colokan (**Serial Monitor**, `115200` baud). Urutan normal saat boot: `[WIFI] ... OK` → `[CFG] ...` → `[MQTT] ... tersambung` → `[HX711] Timbangan di-tare siap`.

Perintah Serial Monitor pada firmware utama (`main.cpp`):
- `f` = beri pakan manual
- `i` = toggle mode isi ulang (60 dtk)
- `t` = tare timbangan (`0 g`)
- `c` = kalibrasi cepat beban `213 g` (Samsung A55 5G) dan simpan permanen ke flash NVS
- `r` = reset skala ke default (`482.43`)
- `k` = cetak nilai mentah HX711, gram, skala aktif, dan jarak HC-SR04

---

## 4. Kalibrasi & Aturan Kerja Alat

**Nilai kalibrasi aktif saat ini di `src/main.cpp`:**
- **Load cell 5 kg (HX711):** `SKALA_LOADCELL = 482.43` (dikalibrasi dengan beban referensi 213 g), `DEADBAND_GRAM = 2.5` (noise di bawah 2,5 g dianggap 0 g sehingga 5 g tetap terbaca), `BATAS_KOSONG_GRAM = 5.0`, `MAX_MANGKUK_GRAM = 5000.0` (maksimal 5 kg).
- **HC-SR04 (wadah pakan):** `JARAK_PENUH_CM = 4.0`, `JARAK_KOSONG_CM = 16.5`, memakai filter median 5 sampel dan `HISTERESIS_STOK = 5.0` (alarm menyala saat `< batasStok`, baru padam di `>= batasStok + 5%`).
- **Servo katup:** `SERVO_TUTUP = 90`, `SERVO_BUKA = 0`, bergerak halus bertahap 1° per `12 ms` lewat `gerakServoHalus()`.
- **Buzzer:**
  - Stok pakan di bawah batas → **3x beep** berulang tiap 30 detik (dijeda otomatis saat Mode Isi Ulang aktif).
  - Selesai membuka/menutup katup pakan → **1x beep** panggilan.
- **Aturan Jadwal Otomatis vs Manual:**
  - Saat jadwal harian tiba (`cekJadwal()`), jika berat di mangkuk masih `>= 5 g` (`BATAS_KOSONG_GRAM`), pemberian pakan **otomatis dilewati** (`status: "dilewati"`) agar pakan tidak menumpuk.
  - Untuk tombol manual di dashboard, pakan dilewati hanya jika berat awal `>= target`.
- **Sensor IR FC-51:** `IR_AKTIF_LOW = true`, objek bertahan `>= 3 detik` baru dicatat sebagai `datang`, hilang `> 60 detik` menjadi `pergi`, dan diabaikan saat katup terbuka (`+1,5 dtk` jeda) atau Mode Isi Ulang aktif.

---

## 5. Pasang Dashboard di Google Sites

1. `web/dashboard.html` sudah memakai broker `wss://broker.hivemq.com:8884/mqtt`, prefix `irisk5_feeder/`, Firebase RTDB, serta dukungan skala mangkuk hingga `5000 g`.
2. Di Google Sites, pilih **Halaman → `+` → Sematkan halaman penuh (*Full page embed*)** → **Tambahkan sematan → Kode sematan**, lalu tempel seluruh isi `web/dashboard.html`.
   *(Menggunakan Full page embed membuat tampilan penuh di Desktop dan layar penuh responsif di Mobile tanpa terpotong.)*
3. **Publikasikan** situs, lalu cek indikator header: `MQTT: terhubung` dan `Alat: online`.

---

## 6. Topik MQTT (`irisk5_feeder/...`)

| Topik | Arah | Isi |
|---|---|---|
| `irisk5_feeder/stok` | ESP32 → web (retained) | Persen stok pakan (`0–100`) |
| `irisk5_feeder/mangkuk` | ESP32 → web (retained) | Berat pakan di mangkuk (`gram`, maks `5000`) |
| `irisk5_feeder/hewan` | ESP32 → web (retained) | `menunggu` / `datang` / `tidak_datang` / `pergi` |
| `irisk5_feeder/mode` | ESP32 → web (retained) | `normal` / `isi_ulang` |
| `irisk5_feeder/online` | ESP32 → web (retained, LWT) | `online` / `offline` |
| `irisk5_feeder/status` | ESP32 → web | Teks notifikasi status alat |
| `irisk5_feeder/feed` | web → ESP32 | Perintah kasih makan manual (porsi gram) |
| `irisk5_feeder/isiulang` | web → ESP32 | `on` / `off` Mode Isi Ulang (60 dtk) |
| `irisk5_feeder/cfg_sync` | web → ESP32 | Payload JSON pengaturan langsung ke ESP32 |
| `irisk5_feeder/reload` | web → ESP32 | Minta ESP32 muat ulang pengaturan dari Firebase |
| `irisk5_feeder/tare` | web → ESP32 | Nol-kan timbangan mangkuk ke `0 g` |
| `irisk5_feeder/kalibrasi` | web → ESP32 | Kalibrasi beban (`"213"`, kosong = `213 g`, atau `"reset"`) dan simpan ke NVS |
| `irisk5_feeder/kalibrasi_info` | ESP32 → web (retained) | JSON status kalibrasi (`skala`, `offset`, `berat_default`, `status`, `pesan`) |
| `irisk5_feeder/log_event` | ESP32 → web (fallback) | Cadangan kirim log ke Firebase jika HTTP POST ESP32 gagal |
| `irisk5_feeder/ping` → `pong` | web → ESP32 → web | Uji latensi koneksi |

---

## 7. Masalah Umum

- **Upload `Access is denied` pada `COM15`:** Pastikan Serial Monitor di VS Code (atau tab terminal PlatformIO lain) sudah ditutup sebelum upload.
- **MQTT state -2 / gagal terus:** Cek WiFi 2,4 GHz dan akses internet; bila port 8883 diblokir jaringan, gunakan port 1883 non-TLS.
- **Firebase gagal (401/403):** Cek Rules RTDB pada path `smartfeeder`.
- **ESP32 restart saat servo bergerak** (`Brownout detector was triggered`): Pasang kapasitor 470–1000 µF di jalur 5V dan cek tegangan step-down.
- **Berat load cell merayap atau minus setelah beban diangkat:** Pastikan batang load cell dibaut kencang ke alas keras dengan spacer/celah di bagian tengah agar tidak mentok atau bergeser.
