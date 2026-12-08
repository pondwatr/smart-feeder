# Panduan Setup Smart Feeder – Kelompok 5

Isi paket (proyek PlatformIO):
- `platformio.ini` – setting board ESP32-S3 N16R8 dan library
- `src/main.cpp` – program ESP32-S3 (WiFi, MQTT, Firebase, semua sensor & aktuator)
- `web/dashboard.html` – halaman website untuk Google Sites
- `PANDUAN.md` – file ini

Urutan kerja yang disarankan: rakit & uji komponen pakai sketch Wokwi → siapkan Firebase → upload program → pasang dashboard → kalibrasi → uji.

---

## 1. Broker MQTT (HiveMQ publik, gratis)

Dipakai broker publik **broker.hivemq.com**: tanpa daftar, tanpa username/password.

| Dipakai oleh | Alamat | Port |
|---|---|---|
| ESP32 | broker.hivemq.com | 8883 (TLS). Kalau gagal terus, ganti `MQTT_PORT` ke 1883 dan `WiFiClientSecure netMqtt` ke `WiFiClient netMqtt` (hapus baris `netMqtt.setInsecure()`) |
| Website | wss://broker.hivemq.com:8884/mqtt | 8884 (WebSocket TLS, wajib karena Google Sites memakai https) |

Karena broker ini dipakai banyak orang, semua topik diberi awalan unik:
`iriskel5-d79050/smartfeeder/...`
Awalan ini sudah terisi di `src/main.cpp` (konstanta `T_...`) dan `web/dashboard.html` (konstanta `P`). Kalau diganti, ganti di keduanya.

Uji broker tanpa alat: buka **HiveMQ WebSocket Client** (hivemq.com/demos/websocket-client), host `broker.hivemq.com`, port 8884, Connect, lalu subscribe `iriskel5-d79050/smartfeeder/#`. Semua pesan alat dan website akan terlihat di sana. Ini juga berguna untuk demo dan screenshot.

Catatan: siapa pun yang tahu nama topiknya bisa membaca atau mengirim pesan. Jangan kirim data pribadi; untuk project oprec ini cukup.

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

Cek cepat: buka `https://irisk5-default-rtdb.asia-southeast1.firebasedatabase.app/smartfeeder.json` di browser. Hasil `null` (atau data) = rules benar; `Permission denied` = rules belum dipublish.

Struktur data yang akan terbentuk otomatis:
```
smartfeeder/
  pengaturan/  jadwal[], ukuran_hewan, porsi_gram, batas_stok_persen, timeout_hewan_menit
  log_pakan/   { waktu, sumber, target_gram, gram_awal, gram_akhir, status }
  log_hewan/   { waktu, kejadian, gram_mangkuk }
  log_stok/    { waktu, stok_persen, kejadian }
```
`waktu` disimpan dalam detik (Unix epoch). Pengaturan pertama kali terbentuk saat tombol **Simpan pengaturan** di dashboard ditekan.

## 3. Upload program (PlatformIO di VS Code)

1. Instal ekstensi **PlatformIO IDE** di VS Code.
2. **File → Open Folder** → pilih folder `smart-feeder-pio` (yang berisi `platformio.ini`).
3. Tunggu PlatformIO mengunduh platform ESP32 dan library (pertama kali agak lama). Library sudah tercantum di `lib_deps`, tidak perlu instal manual.
4. Buka `src/main.cpp`, isi `WIFI_SSID` dan `WIFI_PASS`. ESP32 hanya bisa WiFi **2,4 GHz**.
5. Colok ESP32-S3 lewat port USB. Board S3 biasanya punya 2 port USB-C:
   - port **USB** (native) cocok dengan setting `ARDUINO_USB_CDC_ON_BOOT=1` di `platformio.ini`;
   - kalau pakai port **COM/UART**, Serial Monitor tetap jalan, atau hapus baris `-DARDUINO_USB_CDC_ON_BOOT=1` bila output tidak muncul.
6. **Matikan saklar baterai** saat upload agar USB laptop dan step-down tidak bertabrakan.
7. Klik ikon ✓ (**Build**) di status bar bawah, lalu → (**Upload**).
   Kalau upload gagal menyambung: tahan tombol **BOOT**, tekan **RST**, lepas BOOT, lalu upload lagi.
8. Klik ikon colokan (**Serial Monitor**). Urutan yang benar: `[WIFI] ... OK` → `[CFG] ...` → `[MQTT] ... tersambung`.

Perintah Serial Monitor: `f` beri pakan, `i` mode isi ulang, `t` tare, `k` nilai mentah load cell. Ketik huruf lalu Enter.

## 4. Kalibrasi

**Load cell**
1. Nyalakan alat dengan mangkuk kosong terpasang (otomatis di-tare). Bisa juga ketik `t`.
2. Letakkan benda yang beratnya diketahui (misalnya 100 g, timbang dulu di timbangan dapur).
3. Ketik `k` di Serial Monitor, catat nilainya.
4. `SKALA_LOADCELL = nilai_k / berat_gram`. Contoh: `k` menampilkan 42000 untuk benda 100 g → skala = 420.
5. Ganti `SKALA_LOADCELL`, upload ulang, cek angka gram di Serial Monitor sudah sesuai.

**HC-SR04**
- Ukur jarak sensor ke permukaan pakan saat wadah penuh → `JARAK_PENUH_CM`.
- Ukur jarak sensor ke dasar wadah → `JARAK_KOSONG_CM`.

**Servo**
- Sesuaikan `SERVO_TUTUP` dan `SERVO_BUKA` (derajat) dengan mekanisme katup kalian.

**Sensor IR FC-51**
- Putar potensiometer di modul sampai hanya mendeteksi objek ±10–15 cm di depan mangkuk.
- Pasang rendah, setinggi kepala kucing. LED di modul menyala saat ada objek.

## 5. Pasang dashboard di Google Sites

1. `web/dashboard.html` sudah berisi alamat broker dan Firebase, tidak ada yang perlu diganti.
2. Coba dulu: buka `web/dashboard.html` langsung di browser laptop. Status kanan atas harus "Web: tersambung" dan "Alat: online".
3. Google Sites → buat situs → **Sisipkan → Sematkan → tab Kode sematan** → tempel seluruh isi `web/dashboard.html` → **Berikutnya → Sisipkan**.
4. Tarik sudut kotak embed agar cukup tinggi (seluruh dashboard terlihat).
5. **Publikasikan** situs, buka link-nya, cek ulang koneksinya.

## 6. Topik MQTT

| Topik | Arah | Isi |
|---|---|---|
| (awalan `iriskel5-d79050/`) smartfeeder/stok | ESP32 → web (retained) | persen stok |
| smartfeeder/mangkuk | ESP32 → web (retained) | gram di mangkuk |
| smartfeeder/hewan | ESP32 → web (retained) | menunggu / datang / tidak_datang / pergi |
| smartfeeder/mode | ESP32 → web (retained) | normal / isi_ulang |
| smartfeeder/online | ESP32 → web (retained, LWT) | online / offline |
| smartfeeder/status | ESP32 → web | teks notifikasi |
| smartfeeder/feed | web → ESP32 | porsi gram |
| smartfeeder/isiulang | web → ESP32 | on / off |
| smartfeeder/reload | web → ESP32 | minta ambil ulang pengaturan |
| smartfeeder/ping → pong | web → ESP32 → web | uji latensi |

## 7. Bahan tabel pengujian

| Uji | Cara | Data yang dicatat |
|---|---|---|
| Akurasi HC-SR04 | Bandingkan dengan penggaris di 3–5 ketinggian | selisih cm |
| Akurasi porsi | Beri pakan 5–10 kali dengan target sama | target vs gram_akhir (ada di riwayat) |
| IR – kucing | Kucing/tangan diam di depan mangkuk > 3 dtk | terdeteksi / tidak |
| IR – orang lewat | Lewat cepat < 3 dtk | harus tidak terdeteksi |
| IR – saat katup terbuka | Beri pakan, amati | harus tidak terdeteksi |
| IR – isi ulang | Aktifkan mode isi ulang, halangi IR | harus tidak terdeteksi |
| Latensi | Tombol "Uji latensi" 10 kali | rata-rata ms |
| Latensi perintah | Tombol "Beri pakan" → servo bergerak (rekam video) | detik |
| Alarm stok | Kurangi pakan sampai di bawah batas | buzzer & notifikasi muncul |
| Baterai | Nyalakan dari baterai penuh | lama menyala |

## 8. Masalah umum

- **MQTT state -2 / gagal terus**: cek WiFi 2,4 GHz dan internet; coba port 1883 (lihat bagian 1).
- **Firebase gagal (401/403)**: rules belum dipublish atau URL salah.
- **ESP32 restart saat servo bergerak** (`Brownout detector was triggered`): pasang kapasitor 470–1000 µF di jalur 5V, cek tegangan step-down 5,0 V.
- **Berat negatif**: tukar kabel A+ dan A− load cell, atau ulangi tare.
- **Jadwal tidak jalan**: waktu NTP belum didapat (perlu internet saat menyala). Cek jam di Serial Monitor.
- **Dashboard tidak tersambung di Google Sites tapi jalan di laptop**: tunggu beberapa detik, muat ulang halaman; pastikan URL memakai `wss://` dan port 8884.

## Catatan keamanan (prototipe)
- Broker MQTT publik tanpa login: siapa pun yang tahu nama topik bisa membaca/mengirim pesan. Awalan topik unik mengurangi risiko tabrakan.
- Rules Firebase membuka path `smartfeeder` untuk umum. Cukup untuk demo, jangan untuk produk sungguhan.
- Koneksi TLS memakai `setInsecure()` (tanpa verifikasi sertifikat) agar setup sederhana.
