# PERANCANGAN SISTEM CERDAS MONITORING BENDUNGAN BERBASIS MIKROKONTROLER ESP32 DAN ESP8266

Sistem pemantauan ketinggian dan debit air bendungan secara *real-time* yang dilengkapi dengan **Edge AI (TinyML)** pada ESP32 untuk memprediksi waktu luapan air secara proaktif, aktuasi pintu air otomatis berbasis ESP8266 dengan mekanisme *fail-safe* fisik, serta pipa **MLOps semi-otomatis** menggunakan GitHub Actions dan Supabase.

---

## Arsitektur Sistem

Sistem ini mengintegrasikan tiga lapisan utama secara *end-to-end*:
1. **Edge Layer (Node Sensor & Aktuator):**
   * **ESP32 (Node Sensor):** Membaca ketinggian air (HC-SR04) dan debit masuk (YF-S201) setiap 1 detik, lalu mengeksekusi inferensi model regresi linear TinyML secara lokal untuk memprediksi waktu meluap (`estimasi_buka_menit`) tanpa bergantung pada koneksi internet.
   * **ESP8266 (Node Aktuator):** Menerima perintah status (`AMAN`, `SIAGA`, `BAHAYA`) melalui MQTT untuk menggerakkan motor servo pintu bendungan, menyalakan indikator LED, serta membunyikan alarm buzzer. Dilengkapi saklar *toggle fail-safe* fisik (Pin D7) untuk *override* manual darurat.
2. **Communication & Cloud Layer:**
   * **EMQX Cloud Serverless:** *MQTT Broker* terenkripsi TLS (port 8883) sebagai jalur pertukaran telemetri dan perintah aktuator berlatensi rendah.
   * **Python MQTT Bridge (`scripts/bridge.py`):** Layanan perantara yang melakukan *subscribe* ke topik sensor MQTT dan meneruskan data telemetri ke REST API database Supabase secara *real-time*.
   * **Supabase (PostgreSQL & Storage):** Menyimpan riwayat data telemetri (`data_bendungan`), log versi model (`riwayat_ota_model`), serta menyimpan artefak C-header model TinyML terbaru.
   * **GitHub Actions (MLOps Pipeline):** Melakukan pelatihan ulang (*retraining*) model regresi linear secara terjadwal dari data historis Supabase dan menghasilkan file C-array `model_data.h` terbaru.
3. **Application Layer:**
   * **Grafana Cloud:** *Dashboard* pemantauan operasional *real-time* untuk petugas bendungan (grafik ketinggian air, debit, prediksi waktu meluap, dan indikator status).

---

## Struktur Repositori

```text
bendungan/
├── .github/
│   └── workflows/
│       └── mlops_ota_retrain.yml   # Workflow CI/CD GitHub Actions untuk retraining otomatis
├── scripts/
│   ├── bridge.py                   # Bridge MQTT (EMQX) ke REST API Supabase
│   ├── retrain_model.py            # Skrip retraining TinyML & generate C-header (model_data.h)
│   └── requirements.txt            # Daftar dependensi Python
├── node_sensor.ino                 # Firmware ESP32 (Pembacaan sensor + Inferensi TinyML)
├── node_aktuator.ino               # Firmware ESP8266 (Kontrol Servo, LED, Buzzer, & Fail-Safe D7)
└── README.md
```

---

##  Spesifikasi Perangkat Keras & Pinout

### 1. Node Sensor (ESP32)
| Komponen | Pin ESP32 | Keterangan |
| :--- | :--- | :--- |
| **Sensor Ultrasonik HC-SR04** | `GPIO 25` (TRIG), `GPIO 26` (ECHO) | Pembacaan ketinggian air (dilengkapi *voltage divider* 4.7kΩ / 10kΩ) |
| **Sensor Debit YF-S201** | `GPIO 27` (DATA) | Pembacaan debit aliran air masuk (L/menit) berbasis *interrupt* |

### 2. Node Aktuator (ESP8266 NodeMCU)
| Komponen | Pin ESP8266 | Keterangan |
| :--- | :--- | :--- |
| **Motor Servo MG996R** | `D1` (PWM) | Penggerak pintu air (catu daya eksternal 5V terpisah) |
| **LED Indikator** | `D2` (Merah), `D5` (Kuning), `D3` (Hijau) | Indikator visual status `BAHAYA`, `SIAGA`, `AMAN` |
| **Buzzer Aktif** | `D6` | Alarm peringatan suara saat kondisi `BAHAYA` / *Override* |
| **Toggle Switch (Fail-Safe)** | `D7` (`INPUT_PULLUP`) | Saklar fisik pemintas (*override*) pembuka pintu darurat |

---

## 🚀 Panduan Instalasi & Konfigurasi

### 1. Konfigurasi Firmware (`node_sensor.ino` & `node_aktuator.ino`)
1. Buka sketsa di **Arduino IDE** dan pastikan *board* ESP32 dan ESP8266 sudah terinstal.
2. Instal library yang dibutuhkan: `PubSubClient`, `ArduinoJson` (v7), `Servo`, dan `TensorFlowLite_ESP32`.
3. Sesuaikan kredensial `WIFI_SSID`, `WIFI_PASS`, `MQTT_HOST`, `MQTT_USER`, dan `MQTT_PASS` pada bagian konfigurasi atas kode sebelum melakukan *upload*.

### 2. Menjalankan MQTT Bridge (`scripts/bridge.py`)
Pastikan sertifikat CA EMQX (`emqxsl-ca.crt`) berada di direktori kerja dan buat file `.env` berisi kredensial berikut:
```env
MQTT_HOST=your-broker.emqxsl.com
MQTT_PORT=8883
MQTT_USER=your_mqtt_user
MQTT_PASS=your_mqtt_password
MQTT_CA=emqxsl-ca.crt
MQTT_TOPIC=air/sensor/data

SUPABASE_URL=[https://your-project.supabase.co](https://your-project.supabase.co)
SUPABASE_KEY=your_supabase_service_role_key
SUPABASE_TABLE=data_bendungan

Instal dan jalankan layanan *bridge*:
```bash
pip install -r python scripts/bridge.py
```

### 3. Otomasi MLOps (`mlops_ota_retrain.yml`)
Tambahkan *Repository Secrets* pada pengaturan GitHub (`SUPABASE_URL` dan `SUPABASE_KEY`). Workflow akan otomatis melatih ulang model dari data Supabase dan mengunggah file C-header (`model_data.h`) baru ke Supabase Storage. Untuk memperbarui model pada prototipe ESP32, unduh file `.h` terbaru dari Supabase Storage, timpa file `model_data.h` di folder proyek Arduino IDE, lalu kompilasi ulang ke perangkat.

---


## 👥 Tim Pengembang 

* **Jonathan Hendri Hutajulu** 
* **Muhammad Alwansyah** 
* **Muhammad Naufal Razan** 
