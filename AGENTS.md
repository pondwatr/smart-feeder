# Smart Feeder – Rencana Proyek & Serah Terima Bagian Web

Kelompok 5 · Tubes IRIS Laboratory · Desember 2026

Dokumen ini merangkum apa yang sedang dibuat, apa yang sudah selesai, dan semua yang perlu diketahui untuk melanjutkan **bagian website (application layer)**.

---

## 1. Ringkasan proyek

**Masalah (dari topik undian):** pemilik hewan dengan jadwal padat khawatir hewannya telat diberi makan dan lupa mengecek stok pakan. Dibutuhkan pemberi makan otomatis yang memantau pakan di mangkuk dan wadah stok, mengeluarkan porsi sesuai kebutuhan disertai tanda panggilan, serta memungkinkan pemilik mengecek sisa stok dan memberi pakan tambahan dari jarak jauh.

**Solusi:** pemberi makan kucing otomatis berbasis ESP32-S3 yang:
- mengeluarkan pakan sesuai jadwal, dengan porsi yang ditimbang (sesuai ukuran hewan);
- memantau stok pakan di wadah dan isi mangkuk;
- mendeteksi kucing yang datang makan;
- memberi tanda panggilan dan alarm stok habis lewat buzzer;
- bisa dipantau dan dikendalikan dari website, dari mana saja.

**Syarat tugas yang dipenuhi:** ESP32 ✓, minimal 2 sensor (dipakai 3) ✓, minimal 2 aktuator ✓, 4 layer IoT ✓, protokol komunikasi MQTT ✓.

---

## 2. Spesifikasi dari asisten

- ESP32 sebagai mikrokontroler utama
- HC-SR04: ketersediaan/ketinggian pakan
- Sensor IR: keberadaan hewan
- Servo: mekanisme pengeluaran pakan
- Buzzer: indikator persediaan pakan habis
- MQTT sebagai protokol komunikasi
- Firebase untuk menyimpan data dan jadwal
- Kontrol jarak jauh melalui website
- Fitur: pemantauan stok, pengaturan jadwal, load cell (berat pakan / kondisi mangkuk), jumlah pakan sesuai kebutuhan/ukuran hewan
- IR hanya aktif saat saluran pakan tertutup
- Antisipasi salah deteksi IR saat orang lewat / mengisi ulang pakan

---

## 3. Komponen & fungsinya

| Komponen | Posisi | Fungsi |
|---|---|---|
| ESP32-S3 N16R8 | PCB bolong (female header, bisa dicabut) | Otak sistem + WiFi |
| HC-SR04 | Tutup wadah stok | Mengukur sisa pakan (%) |
| Load cell + HX711 | Bawah mangkuk | Menimbang pakan, menakar porsi |
| IR FC-51 | Depan mangkuk | Mendeteksi kucing |
| Servo SG90 | Saluran pakan | Membuka/menutup katup |
| Buzzer | – | 2 bunyi pendek = panggilan makan, bunyi panjang = stok habis |
| 2× 18650 + BMS 2S + step-down 5V | – | Sumber daya |

### Rangkaian (sesuai Wokwi terakhir)

| Komponen | Pin modul | Ke ESP32-S3 |
|---|---|---|
| HC-SR04 | VCC | 3V3 |
| | TRIG | GPIO4 |
| | ECHO | GPIO5 (langsung) |
| | GND | GND |
| HX711 | VCC | 3V3 |
| | DT | GPIO6 |
| | SCK | GPIO7 |
| | GND | GND |
| Load cell → HX711 | Merah / Hitam / Putih / Hijau | E+ / E− / A− / A+ |
| IR FC-51 (di Wokwi: slide switch) | VCC | 3V3 |
| | OUT | GPIO15 (aktif LOW) |
| | GND | GND |
| Servo SG90 | Merah | 5V |
| | Oranye (sinyal) | GPIO16 |
| | Cokelat | GND |
| Buzzer | + | GPIO17 |
| | − | GND |

Catatan:
- HC-SR04 diberi 3V3, jadi ECHO aman langsung ke GPIO5 tanpa resistor. Kalau pembacaan tidak stabil, pindahkan VCC ke 5V **dan wajib** pasang pembagi tegangan di ECHO (ECHO → 1 kΩ → GPIO5, GPIO5 → 2 kΩ → GND). Atau pakai varian HC-SR04P yang memang bekerja di 3,3 V.
- Servo wajib dari 5V (tidak kuat di 3V3). Pasang kapasitor 470–1000 µF di jalur 5V–GND dekat servo (tidak ada di Wokwi).
- Di Wokwi, IR disimulasikan dengan slide switch: posisi ke GND = objek terdeteksi.
- Di PCB bolong: ESP32 di female header, semua GND ke satu rel GND, rel 5V dari step-down, rel 3V3 dari pin 3V3 board.

---

## 4. Arsitektur 4 layer IoT

| Layer | Isi |
|---|---|
| Physical | ESP32-S3, HC-SR04, load cell + HX711, IR, servo, buzzer, baterai |
| Network | WiFi + MQTT lewat broker publik `broker.hivemq.com` |
| Data | Pengolahan di ESP32 (cm → %, gram, filter IR) + Firebase Realtime Database |
| Application | Website (HTML + MQTT.js + Firebase JS SDK) di-embed ke Google Sites |

### Alur data

```
            ┌──> MQTT (broker.hivemq.com) ──> Website      data realtime
  ESP32 ────┤
            └──> Firebase ──────────────────> Website      riwayat

  Website ──> MQTT ──> ESP32                                perintah (beri pakan, isi ulang)
  Website ──> Firebase ──> ESP32                            pengaturan (jadwal, porsi)
```

- **MQTT** = realtime & perintah. Broker hanya meneruskan pesan, tidak menyimpan.
- **Firebase** = penyimpanan: pengaturan, jadwal, dan riwayat.

---

## 5. Cara kerja alat

1. Saat menyala: tersambung WiFi & MQTT, ambil waktu (NTP), ambil pengaturan dari Firebase, tare timbangan.
2. Terus membaca stok, berat mangkuk, dan IR; kirim ke MQTT tiap 2 detik.
3. Jadwal tiba / tombol web ditekan → cek mangkuk:
   - masih cukup → pakan dilewati;
   - kurang → servo membuka sampai berat mencapai target porsi (maks. 5 detik), lalu menutup.
4. Buzzer 2 bunyi pendek (panggilan).
5. IR mendeteksi kucing ≥ 3 detik → status "datang". Tidak datang dalam batas waktu → notifikasi.
6. Stok < batas → buzzer panjang tiap 30 detik + notifikasi.
7. Semua kejadian dicatat ke Firebase.

**Aturan IR anti salah deteksi**
- IR hanya dibaca saat katup tertutup (+1,5 detik setelah menutup).
- Objek harus terdeteksi terus ≥ 3 detik (orang lewat tidak terhitung).
- Mode isi ulang (tombol web, atau otomatis saat stok naik > 15%): IR & alarm mati 60 detik.

---

## 6. Status pekerjaan

| Bagian | Status |
|---|---|
| Rancangan sistem & komponen | ✅ Selesai |
| Rangkaian di Wokwi | ✅ Selesai |
| Jalur PCB bolong & catu daya | ✅ Dirancang, perakitan berjalan |
| Firmware ESP32 (PlatformIO) | ✅ Ditulis, **belum di-build & diuji di alat** |
| Broker MQTT | ✅ Pakai broker publik, tidak perlu akun |
| Firebase Realtime Database | ✅ Dibuat, rules dibuka untuk path `smartfeeder` |
| Website `web/dashboard.html` | ✅ Versi awal jadi, responsif HP & laptop → **diserahkan untuk dilanjutkan** |
| Kalibrasi load cell, HC-SR04, servo, IR | ⏳ Setelah alat dirakit |
| Pengujian & tabel hasil | ⏳ |
| Video demo | ⏳ |
| PPT (maks. 10 slide) | ⏳ |

---

## 7. SERAH TERIMA BAGIAN WEB

### 7.1 File

`web/dashboard.html` – satu file berisi HTML, CSS, dan JavaScript. Satu file sengaja dipakai karena Google Sites hanya menerima satu blok kode embed. Library dimuat dari CDN:
- MQTT.js 5 (`cdn.jsdelivr.net/npm/mqtt@5.10.1/dist/mqtt.min.js`)
- Firebase compat 10.12.2 (`firebase-app-compat.js`, `firebase-database-compat.js`)

### 7.2 Konfigurasi (di awal `<script>`)

```js
const MQTT_URL  = "wss://broker.hivemq.com:8884/mqtt";   // WSS wajib, Google Sites pakai https
const MQTT_USER = "";                                     // broker publik: tanpa login
const MQTT_PASS = "";
const P = "iriskel5-d79050/smartfeeder/";                 // awalan topik, HARUS sama dengan ESP32
const firebaseConfig = {
  databaseURL: "https://irisk5-default-rtdb.asia-southeast1.firebasedatabase.app",
  projectId: "irisk5"
};
```

> ⚠️ Jangan ubah awalan topik `P` tanpa mengubah juga `include/config.h` di firmware.

### 7.3 Kontrak MQTT (semua topik diawali `iriskel5-d79050/smartfeeder/`)

**Dikirim ESP32 → website subscribe**

| Topik | Retained | Isi (string) | Keterangan |
|---|---|---|---|
| `stok` | ya | `"0"`–`"100"` (atau `"-1"` = belum terbaca) | persen stok wadah, tiap 2 dtk |
| `mangkuk` | ya | angka gram, mis. `"48"` | berat mangkuk, tiap 2 dtk |
| `hewan` | ya | `menunggu` / `datang` / `tidak_datang` / `pergi` | status kucing |
| `mode` | ya | `normal` / `isi_ulang` | mode isi ulang |
| `online` | ya (LWT) | `online` / `offline` | otomatis `offline` kalau alat putus |
| `status` | tidak | teks bebas, mis. `"Pakan keluar 45 g (jadwal)"` | notifikasi kejadian |
| `pong` | tidak | angka yang sama dengan `ping` | balasan uji latensi |

**Dikirim website → ESP32 subscribe**

| Topik | Isi | Efek |
|---|---|---|
| `feed` | angka gram, mis. `"50"` (kosong/0 = pakai porsi pengaturan) | beri pakan sekarang |
| `isiulang` | `on` / `off` | mode isi ulang 60 detik / batalkan |
| `reload` | apa saja, mis. `"1"` | ESP32 mengambil ulang pengaturan dari Firebase |
| `ping` | `Date.now()` | ESP32 langsung membalas ke `pong` |

### 7.4 Kontrak Firebase

Database: `https://irisk5-default-rtdb.asia-southeast1.firebasedatabase.app`

```
smartfeeder/
  pengaturan/                 ← ditulis website, dibaca ESP32
    jadwal: ["07:00","18:00"]     (maks. 6, format HH:MM, 24 jam, WIB)
    ukuran_hewan: "kecil" | "sedang" | "besar" | "custom"
    porsi_gram: 50
    batas_stok_persen: 20
    timeout_hewan_menit: 30
  log_pakan/<pushId>          ← ditulis ESP32
    { waktu, sumber: "jadwal"|"manual", target_gram, gram_awal, gram_akhir, status: "keluar"|"kurang"|"dilewati" }
  log_hewan/<pushId>          ← ditulis ESP32
    { waktu, kejadian: "datang"|"tidak_datang", gram_mangkuk }
  log_stok/<pushId>           ← ditulis ESP32
    { waktu, stok_persen, kejadian: "berkala"|"hampir_habis" }
```

- `waktu` = **detik** Unix epoch (kalikan 1000 untuk `new Date()` di JS).
- `gram_akhir` tidak ada kalau status `dilewati`.
- Porsi ukuran: kecil 30 g, sedang 50 g, besar 80 g.
- Setelah menyimpan pengaturan, website **harus** publish `reload` supaya ESP32 langsung memakai pengaturan baru (kalau tidak, ESP32 baru mengambil ulang tiap 10 menit).

Rules (khusus prototipe):
```json
{ "rules": { ".read": false, ".write": false,
  "smartfeeder": { ".read": true, ".write": true } } }
```

### 7.5 Fitur yang sudah ada di dashboard

- Status koneksi web & alat (pill kanan atas)
- Kartu stok (% + bar, merah kalau di bawah batas), isi mangkuk, status hewan & mode
- Tombol beri pakan, mode isi ulang, uji latensi (hasil ms untuk tabel pengujian)
- Daftar notifikasi (30 terakhir, peringatan berwarna)
- Form pengaturan: ukuran hewan ↔ porsi gram, batas stok, timeout hewan, jadwal (tambah/hapus, maks. 6)
- Riwayat pemberian pakan & riwayat hewan (10 terakhir, realtime dari Firebase)
- Responsif: HP satu kolom + tombol cepat di bawah, tabel jadi kartu; laptop dua kolom

### 7.6 Ide lanjutan (opsional, silakan dipilih)

- Grafik level stok dari `log_stok` (mis. Chart.js dari cdnjs/jsdelivr)
- Ringkasan harian: berapa kali makan, total gram, kunjungan kucing
- Filter riwayat per tanggal
- Notifikasi browser (Notification API) saat stok habis / hewan tidak datang
- Halaman "Tentang" berisi arsitektur 4 layer untuk dilihat penguji
- Tema gelap

### 7.7 Cara mengembangkan & menguji tanpa alat

1. Buka `web/dashboard.html` langsung di browser (double-click). Harus muncul **"Web: tersambung"**.
2. Buka **HiveMQ WebSocket Client** (hivemq.com/demos/websocket-client), host `broker.hivemq.com`, port `8884`, SSL aktif, Connect.
3. Subscribe `iriskel5-d79050/smartfeeder/#` untuk melihat perintah yang dikirim dashboard.
4. Pura-pura jadi ESP32 dengan publish ke topik di bawah (centang **Retain** untuk yang retained):

| Topik | Pesan contoh |
|---|---|
| `iriskel5-d79050/smartfeeder/online` | `online` |
| `iriskel5-d79050/smartfeeder/stok` | `15` (coba nilai di bawah batas) |
| `iriskel5-d79050/smartfeeder/mangkuk` | `42` |
| `iriskel5-d79050/smartfeeder/hewan` | `datang` |
| `iriskel5-d79050/smartfeeder/mode` | `isi_ulang` |
| `iriskel5-d79050/smartfeeder/status` | `Stok pakan hampir habis (15%)` |

5. Data riwayat palsu bisa ditambah lewat Firebase console (tab Data → `+`), mengikuti struktur di 7.4, atau lewat konsol browser:
   ```js
   db.ref("smartfeeder/log_pakan").push({waktu: Math.floor(Date.now()/1000), sumber:"jadwal", target_gram:50, gram_awal:3, gram_akhir:51, status:"keluar"})
   ```
6. Uji tampilan HP: DevTools → Toggle device toolbar (Ctrl+Shift+M).

> 💡 Bersihkan pesan retained palsu setelah selesai: publish pesan **kosong** dengan Retain ke topik yang sama.

### 7.8 Pasang di Google Sites

1. Google Sites → situs baru → **Sisipkan → Sematkan → Kode sematan**.
2. Tempel seluruh isi `dashboard.html` → **Berikutnya → Sisipkan**.
3. Tarik kotak embed sampai seluruh dashboard terlihat (di HP Google Sites membatasi tinggi, jadi cek juga tampilan seluler di pratinjau).
4. **Publikasikan**, buka link-nya, cek koneksi.

Batasan embed Google Sites: kode berjalan di iframe, jadi `localStorage` dan pop-up bisa dibatasi. Notification API kemungkinan tidak berjalan di dalam embed.

### 7.9 Yang perlu dijaga

- Satu file saja (HTML + CSS + JS), library hanya dari CDN.
- Nama topik, isi pesan, dan struktur Firebase mengikuti kontrak di atas. Kalau perlu field/topik baru, kabari bagian firmware.
- Tampilkan data dengan `textContent` (bukan `innerHTML`) untuk data dari MQTT/Firebase, karena broker publik bisa dikirimi pesan oleh siapa saja.
- Broker publik tanpa login: jangan menaruh data pribadi.

---

## 8. Pengujian (untuk tabel di PPT)

| Uji | Cara | Data |
|---|---|---|
| Akurasi HC-SR04 | Bandingkan dengan penggaris di 3–5 ketinggian | selisih cm |
| Akurasi porsi | 5–10 kali beri pakan target sama | target vs gram_akhir (riwayat) |
| IR – kucing | Diam di depan mangkuk > 3 dtk | terdeteksi |
| IR – orang lewat | Lewat < 3 dtk | tidak terdeteksi |
| IR – katup terbuka / isi ulang | Amati saat pakan keluar / mode isi ulang | tidak terdeteksi |
| Latensi | Tombol "Uji latensi" 10 kali | rata-rata ms |
| Perintah → servo | Rekam video tombol ditekan sampai servo bergerak | detik |
| Alarm stok | Kurangi pakan di bawah batas | buzzer + notifikasi |
| Baterai | Nyalakan dari penuh | lama menyala |

---

## 9. Output yang dikumpulkan

1. Prototipe alat
2. Video demo
3. Source code (firmware PlatformIO + `dashboard.html`)
4. PPT maks. 10 slide:
   1. Cover (judul, nomor kelompok, anggota & peran)
   2. Masalah & gambaran solusi
   3. Arsitektur 4 layer IoT
   4. Komponen & alasan pemilihan
   5. Diagram blok
   6. Schematic
   7. Flowchart
   8. Protokol komunikasi
   9. Screenshot dashboard ← **dari bagian web**
   10. Hasil pengujian & kesimpulan

---

## 10. Struktur source code

```
smart-feeder/
├── platformio.ini        board ESP32-S3 N16R8 + library
├── include/config.h      WiFi, broker, Firebase, pin, kalibrasi, topik
├── lib/                  kosong (library dari lib_deps)
├── src/main.cpp          firmware
└── web/dashboard.html    website
```
