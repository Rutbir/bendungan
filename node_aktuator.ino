// ==========================================
// NODE AKTUATOR (ESP8266): servo continuous + LED + buzzer + MQTT + Fail-Safe Switch
// Gerak servo berbasis waktu (bukan sudut)
// ==========================================
#include <ESP8266WiFi.h>
#include <WiFiClientSecure.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>   // v7
#include <Servo.h>
#include <time.h>

// ---------- WiFi & MQTT (ISI SENDIRI) ----------
const char* WIFI_SSID      = "";
const char* WIFI_PASS      = "";
const char* MQTT_HOST      = "";
const int   MQTT_PORT      = ;
const char* MQTT_USER      = "";
const char* MQTT_PASS      = "";
const char* MQTT_CLIENT_ID = "";

const char* T_PERINTAH = "";
const char* T_STATUS_A = "";
const char* T_ONLINE   = "";

// Sertifikat CA (DigiCert Global Root G2)
const char CA_CERT[] PROGMEM = R"EOF(
-----BEGIN CERTIFICATE-----
MIIDjjCCAnagAwIBAgIQAzrx5qcRqaC7KGSxHQn65TANBgkqhkiG9w0BAQsFADBh
MQswCQYDVQQGEwJVUzEVMBMGA1UEChMMRGlnaUNlcnQgSW5jMRkwFwYDVQQLExB3
d3cuZGlnaWNlcnQuY29tMSAwHgYDVQQDExdEaWdpQ2VydCBHbG9iYWwgUm9vdCBH
MjAeFw0xMzA4MDExMjAwMDBaFw0zODAxMTUxMjAwMDBaMGExCzAJBgNVBAYTAlVT
MRUwEwYDVQQKEwxEaWdpQ2VydCBJbmMxGTAXBgNVBAsTEHd3dy5kaWdpY2VydC5j
b20xIDAeBgNVBAMTF0RpZ2lDZXJ0IEdsb2JhbCBSb290IEcyMIIBIjANBgkqhkiG
9w0BAQEFAAOCAQ8AMIIBCgKCAQEAuzfNNNx7a8myaJCtSnX/RrohCgiN9RlUyfuI
2/Ou8jqJkTx65qsGGmvPrC3oXgkkRLpimn7Wo6h+4FR1IAWsULecYxpsMNzaHxmx
1x7e/dfgy5SDN67sH0NO3Xss0r0upS/kqbitOtSZpLYl6ZtrAGCSYP9PIUkY92eQ
q2EGnI/yuum06ZIya7XzV+hdG82MHauVBJVJ8zUtluNJbd134/tJS7SsVQepj5Wz
tCO7TG1F8PapspUwtP1MVYwnSlcUfIKdzXOS0xZKBgyMUNGPHgm+F6HmIcr9g+UQ
vIOlCsRnKPZzFBQ9RnbDhxSJITRNrw9FDKZJobq7nMWxM4MphQIDAQABo0IwQDAP
BgNVHRMBAf8EBTADAQH/MA4GA1UdDwEB/wQEAwIBhjAdBgNVHQ4EFgQUTiJUIBiV
5uNu5g/6+rkS7QYXjzkwDQYJKoZIhvcNAQELBQADggEBAGBnKJRvDkhj6zHd6mcY
1Yl9PMWLSn/pvtsrF9+wX3N3KjITOYFnQoQj8kVnNeyIv/iPsGEMNKSuIEyExtv4
NeF22d+mQrvHRAiGfzZ0JFrabA0UWTW98kndth/Jsw1HKj2ZL7tcu7XUIOGZX1NG
Fdtom/DzMNU+MeKNhJ7jitralj41E6Vf8PlwUHBHQRFXGU7Aj64GxJUTFy8bJZ91
8rGOmaFvE7FBcf6IKshPECBV1/MUReXgRPTqh5Uykw7+U0b6LJ3/iyK5S9kJRaTe
pLiaWN0bfVKfjllDiIGknibVb63dDcY3fe0Dkhvld1927jyNxF1WW6LZZm6zNTfl
MrY=
-----END CERTIFICATE-----
)EOF";

// ---------- Pin ----------
const int pinServo  = D1;
const int ledMerah  = D2;
const int ledHijau  = D3;
const int ledKuning = D5;
const int buzzer    = D6;
const int pinSwitch = D7; // Pin Saklar Fail-Safe (Toggle Switch)

// ---------- Opsi ----------
const bool UJI_SAAT_BOOT = false;   // true = putar 3 level sekali saat boot
const unsigned long JEDA_UJI = 2000;

// ---------- 3 Level ----------
const int JUMLAH_LEVEL = 3;
const char* const LEVEL_NAMA[JUMLAH_LEVEL] = {"AMAN", "SIAGA", "BAHAYA"};
int levelSekarang = -1;

// ---------- Status Manual Override ----------
bool isManualOverride = false;

// ---------- Servo continuous: gerak berbasis waktu ----------
const int SERVO_DIAM  = 90;   // kalau servo merayap saat diam, geser 88-92
const int SERVO_BUKA  = 60;   // arah menuju AMAN (naik)
const int SERVO_TUTUP = 120;  // arah menuju BAHAYA (turun)

// Waktu putar (ms) dari posisi AMAN. Ganti dengan hasil kalibrasi kamu.
unsigned long POSISI_MS[JUMLAH_LEVEL] = {300, 300, 900};
long posisiMs = 0;            // posisi sekarang; saat boot dianggap AMAN

Servo pintuBendungan;

BearSSL::WiFiClientSecure net;
BearSSL::X509List caList(CA_CERT);
PubSubClient mqtt(net);
unsigned long lastWifiTry = 0, lastMqttTry = 0;

// ---------- Buzzer non-blocking (BAHAYA: 500 ms nyala, 500 ms mati) ----------
bool buzzerOn = false;
unsigned long lastBuzzer = 0;

void matikanSemua() {
  digitalWrite(ledMerah, LOW);
  digitalWrite(ledHijau, LOW);
  digitalWrite(ledKuning, LOW);
  digitalWrite(buzzer, LOW);
  buzzerOn = false;
}

void putarServo(int arah, unsigned long ms) {
  if (!pintuBendungan.attached()) pintuBendungan.attach(pinServo);
  pintuBendungan.write(arah);
  delay(ms);
  pintuBendungan.write(SERVO_DIAM);
  delay(100);
  pintuBendungan.detach();
}

void gerakKe(int lv) {
  long selisih = (long)POSISI_MS[lv] - posisiMs;
  if (selisih == 0) return;
  putarServo(selisih > 0 ? SERVO_TUTUP : SERVO_BUKA, (unsigned long)abs(selisih));
  posisiMs = POSISI_MS[lv];
}

void publishStatus() {
  JsonDocument doc;
  if (isManualOverride) {
    doc["status"] = "OVERRIDE MANUAL";
  } else {
    doc["status"] = LEVEL_NAMA[levelSekarang];
  }
  doc["posisi_ms"] = posisiMs;
  char buf[64];
  serializeJson(doc, buf);
  mqtt.publish(T_STATUS_A, buf, true);
}

void terapkanLevel(int lv) {
  if (lv < 0 || lv >= JUMLAH_LEVEL) return;
  if (lv == levelSekarang && !isManualOverride) return;
  levelSekarang = lv;

  matikanSemua();
  if (lv == 0) digitalWrite(ledHijau, HIGH);
  if (lv == 1) digitalWrite(ledKuning, HIGH);
  if (lv == 2) digitalWrite(ledMerah, HIGH);

  gerakKe(lv);
  Serial.printf("Level %d: %s (posisi %ld ms)\n", lv, LEVEL_NAMA[lv], posisiMs);
  if (mqtt.connected()) publishStatus();
}

// ---------- Terima perintah MQTT ----------
void onMessage(char* topic, byte* payload, unsigned int len) {
  // Abaikan perintah MQTT jika saklar manual sedang aktif
  if (isManualOverride) {
    Serial.println("Perintah MQTT diabaikan karena Override Manual Aktif!");
    return;
  }

  JsonDocument doc;
  if (deserializeJson(doc, payload, len) != DeserializationError::Ok) return;
  const char* s = doc["status"] | "";
  for (int i = 0; i < JUMLAH_LEVEL; i++) {
    if (strcmp(s, LEVEL_NAMA[i]) == 0) {
      terapkanLevel(i);
      return;
    }
  }
}

// ---------- Cek Saklar Fail-Safe (Pin D7) ----------
void cekSwitchFailSafe() {
  // Saklar aktif jika terhubung ke GND (LOW) karena INPUT_PULLUP
  bool saklarAktif = (digitalRead(pinSwitch) == LOW);

  if (saklarAktif && !isManualOverride) {
    // Mode Override Manual Baru Saja Dinyalakan
    isManualOverride = true;
    Serial.println("\n[FAIL-SAFE] SAKLAR MANUAL DIANTARKAN D7! Membuka pintu air (BAHAYA)...");
    terapkanLevel(2); // Paksa ke BAHAYA (Pintu Terbuka Penuh)
  } else if (!saklarAktif && isManualOverride) {
    // Mode Override Manual Baru Saja Dimatikan
    isManualOverride = false;
    Serial.println("\n[FAIL-SAFE] Saklar Manual Dimatikan. Memulihkan kontrol otomatis...");
    levelSekarang = -1; // Reset status agar terapkanLevel bereksperimen dari awal
    terapkanLevel(0);   // Kembalikan ke posisi AMAN
  }
}

// ---------- Serial Monitor (115200): kalibrasi & tes manual ----------
void cekSerial() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\n' || c == '\r') continue;

    if (c >= '0' && c <= '2') {
      int lv = c - '0';
      if (lv == levelSekarang) {
        gerakKe(lv);
        Serial.printf("Level %d (%s) sinkron ke %ld ms\n", lv, LEVEL_NAMA[lv], posisiMs);
      } else {
        terapkanLevel(lv);
      }
    } else if (c == 'a') {             // jog arah buka 100 ms
      putarServo(SERVO_BUKA, 100);
      posisiMs -= 100;
      Serial.printf("Jog buka, posisi %ld ms\n", posisiMs);
    } else if (c == 'd') {             // jog arah tutup 100 ms
      putarServo(SERVO_TUTUP, 100);
      posisiMs += 100;
      Serial.printf("Jog tutup, posisi %ld ms\n", posisiMs);
    } else if (c == 's') {             // simpan posisi sekarang ke level aktif
      if (levelSekarang >= 0) {
        POSISI_MS[levelSekarang] = (unsigned long)max(0L, posisiMs);
        Serial.printf("Level %d disimpan = %lu ms\n", levelSekarang, POSISI_MS[levelSekarang]);
      }
    } else if (c == 'p') {             // cetak semua titik kalibrasi
      for (int i = 0; i < JUMLAH_LEVEL; i++)
        Serial.printf("POSISI_MS[%d] = %lu\n", i, POSISI_MS[i]);
    } else {
      Serial.println("Perintah: 0/1/2 level, a/d jog, s simpan, p cetak");
    }
  }
}

// ---------- Tes semua level berurutan, lalu kembali ke AMAN ----------
void ujiSemuaLevel() {
  Serial.println("== Uji semua level ==");
  for (int i = 0; i < JUMLAH_LEVEL; i++) {
    terapkanLevel(i);
    delay(JEDA_UJI);
  }
  terapkanLevel(0);
  Serial.println("== Uji selesai, kembali ke AMAN ==");
}

// ---------- Koneksi ----------
void syncWaktu() {
  configTime(7 * 3600, 0, "pool.ntp.org", "time.google.com");
  unsigned long t0 = millis();
  while (time(nullptr) < 1700000000 && millis() - t0 < 10000) delay(200);
  net.setX509Time(time(nullptr));
}

void connectWifi() {
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  Serial.print("WiFi");
  unsigned long t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 20000) {
    delay(300);
    Serial.print(".");
  }
  Serial.println(WiFi.status() == WL_CONNECTED ? " terhubung" : " gagal");
}

bool connectMqtt() {
  Serial.print("Konek MQTT... ");
  bool ok = mqtt.connect(MQTT_CLIENT_ID, MQTT_USER, MQTT_PASS,
                         T_ONLINE, 1, true, "offline");
  if (ok) {
    Serial.println("OK");
    mqtt.publish(T_ONLINE, "online", true);
    mqtt.subscribe(T_PERINTAH, 1);
    if (levelSekarang >= 0) publishStatus();
  } else {
    Serial.printf("gagal, state=%d\n", mqtt.state());
  }
  return ok;
}

void jagaKoneksi(unsigned long now) {
  if (WiFi.status() != WL_CONNECTED) {
    if (now - lastWifiTry > 10000) {
      lastWifiTry = now;
      WiFi.disconnect();
      WiFi.begin(WIFI_SSID, WIFI_PASS);
    }
    return;
  }
  if (!mqtt.connected()) {
    if (now - lastMqttTry > 5000) {
      lastMqttTry = now;
      connectMqtt();
    }
  }
}

void setup() {
  Serial.begin(115200);
  Serial.println("\nMemulai Node Aktuator...");
  Serial.println("Pastikan pintu di posisi AMAN saat boot.");
  Serial.println("Perintah: 0/1/2 level, a/d jog, s simpan, p cetak");

  pinMode(ledMerah, OUTPUT);
  pinMode(ledHijau, OUTPUT);
  pinMode(ledKuning, OUTPUT);
  pinMode(buzzer, OUTPUT);
  pinMode(pinSwitch, INPUT_PULLUP); // Konfigurasi Saklar D7
  
  matikanSemua();

  // Setiap boot selalu mulai dari AMAN (posisiMs = 0, servo tidak bergerak)
  terapkanLevel(0);

  if (UJI_SAAT_BOOT) ujiSemuaLevel();

  connectWifi();
  syncWaktu();

  net.setTrustAnchors(&caList);
  net.setBufferSizes(512, 512);
  mqtt.setServer(MQTT_HOST, MQTT_PORT);
  mqtt.setCallback(onMessage);
  mqtt.setBufferSize(256);
  mqtt.setKeepAlive(30);
}

void loop() {
  unsigned long now = millis();

  // Cek status saklar fisik D7 terlebih dahulu
  cekSwitchFailSafe();

  jagaKoneksi(now);
  if (mqtt.connected()) mqtt.loop();
  cekSerial();

  // Alarm Buzzer menyala saat BAHAYA (Level 2) atau Override Manual aktif
  if ((levelSekarang == 2 || isManualOverride) && now - lastBuzzer >= 500) {
    lastBuzzer = now;
    buzzerOn = !buzzerOn;
    digitalWrite(buzzer, buzzerOn ? HIGH : LOW);
  }
}