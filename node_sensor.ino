// ==========================================
// NODE SENSOR (ESP32): HC-SR04 + YF-S201 + model TFLite + MQTT
// Status (AMAN/SIAGA/BAHAYA) dan estimasi buka SEPENUHNYA dari output model.
// Model: input [tinggi_cm, debit_lpm] -> output [p_aman, p_siaga, p_bahaya, estimasi_menit]
// ==========================================
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <time.h>

// TensorFlow Lite Micro (library: Chirale_TensorFlowLite)
#include <Chirale_TensorFlowLite.h>
#include "tensorflow/lite/micro/all_ops_resolver.h"
#include "tensorflow/lite/micro/micro_interpreter.h"
#include "tensorflow/lite/schema/schema_generated.h"
#include "model_data.h"   // harus satu folder dengan file .ino ini

// ---------- WiFi & MQTT (ISI SENDIRI) ----------
const char* WIFI_SSID      = "";
const char* WIFI_PASS      = "";
const char* MQTT_HOST      = "";
const int   MQTT_PORT      = ;
const char* MQTT_USER      = "";
const char* MQTT_PASS      = "";
const char* MQTT_CLIENT_ID = "";

const char* T_DATA     = "";
const char* T_PERINTAH = "";
const char* T_STATUS   = "";

// Tempel isi emqxsl-ca.crt di sini
const char* CA_CERT = R"EOF(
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

// ---------- Kalibrasi fisik sensor (WAJIB DIUKUR) ----------
// Jarak sensor HC-SR04 ke dasar bendungan saat KOSONG (cm).
// Air tertinggi 14 cm -> sisa jarak sensor ke permukaan harus >= 3 cm
// (HC-SR04 tidak akurat di bawah ~2 cm), jadi nilai ini minimal ~17 cm.
const float JARAK_SENSOR_KE_DASAR_CM = 15.4;   // isi ulang dari "jarak mentah" saat bendungan KOSONG

// ---------- Pin ----------
const int trigPin = 25;  // TRIG langsung ke GPIO
const int echoPin = 26;  // ECHO via voltage divider (4,7k + 10k)
const int flowPin = 27;  // Data YF-S201 (via voltage divider)

// ---------- Ultrasonik ----------
const int   NUM_SAMPLES  = 5;
const int   SAMPLE_DELAY = 60;
const long  ECHO_TIMEOUT = 30000;
float distance_cm = -1;

// ---------- Water flow (YF-S201: F[Hz] = 7,5 x Q[L/min]) ----------
volatile unsigned long pulseCount = 0;
float flowRate_Lmin = 0.0;
unsigned long lastTime = 0;
const unsigned long INTERVAL = 1000;

portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;

// ---------- Model TFLite ----------
constexpr int kArenaSize = 8 * 1024;
alignas(16) uint8_t tensor_arena[kArenaSize];
tflite::MicroInterpreter* interpreter = nullptr;
TfLiteTensor* inTensor  = nullptr;
TfLiteTensor* outTensor = nullptr;
bool modelSiap = false;

// ---------- Status & perintah ----------
const char* LEVEL_NAMA[] = {"AMAN", "SIAGA", "BAHAYA"};   // urutan kelas = urutan output model
int lastLevel = -1;
unsigned long lastPerintahMs = 0;
const unsigned long PERINTAH_ULANG_MS = 30000;  // kirim ulang perintah tiap 30 detik

WiFiClientSecure net;
PubSubClient mqtt(net);
unsigned long lastWifiTry = 0, lastMqttTry = 0;

void IRAM_ATTR pulseCounter() {
  portENTER_CRITICAL_ISR(&mux);
  pulseCount++;
  portEXIT_CRITICAL_ISR(&mux);
}

// ---------- Model: init & inferensi ----------
bool initModel() {
  const tflite::Model* model = tflite::GetModel(model_tflite);
  if (model->version() != TFLITE_SCHEMA_VERSION) {
    Serial.println("TFLite: versi schema model tidak cocok");
    return false;
  }
  static tflite::AllOpsResolver resolver;
  static tflite::MicroInterpreter staticInterpreter(model, resolver,
                                                    tensor_arena, kArenaSize);
  interpreter = &staticInterpreter;

  if (interpreter->AllocateTensors() != kTfLiteOk) {
    Serial.println("TFLite: AllocateTensors gagal (naikkan kArenaSize)");
    return false;
  }
  inTensor  = interpreter->input(0);
  outTensor = interpreter->output(0);

  bool bentukOk = inTensor->dims->data[inTensor->dims->size - 1] == 2 &&
                  outTensor->dims->data[outTensor->dims->size - 1] == 4;
  if (inTensor->type != kTfLiteFloat32 || outTensor->type != kTfLiteFloat32 || !bentukOk) {
    Serial.println("TFLite: bentuk/tipe tensor tidak sesuai (harus in[2] out[4] float32)");
    return false;
  }
  Serial.printf("TFLite siap (model %u byte, arena terpakai %u byte)\n",
                (unsigned)model_tflite_len, (unsigned)interpreter->arena_used_bytes());
  return true;
}

// Jalankan model. Return true jika sukses.
// level = kelas dengan probabilitas tertinggi (argmax output model).
bool jalankanModel(float tinggi, float debit, int &level, float &keyakinan, float &estimasiMenit) {
  inTensor->data.f[0] = tinggi;   // urutan HARUS sama dengan saat training
  inTensor->data.f[1] = debit;
  if (interpreter->Invoke() != kTfLiteOk) return false;

  const float* o = outTensor->data.f;
  level = 0;
  for (int i = 1; i < 3; i++) if (o[i] > o[level]) level = i;
  keyakinan     = o[level];
  estimasiMenit = o[3] > 0 ? o[3] : 0;   // waktu tidak boleh negatif
  return true;
}

// ---------- Ultrasonik: satu tembakan ----------
float readDistanceOnce() {
  digitalWrite(trigPin, LOW);
  delayMicroseconds(2);
  digitalWrite(trigPin, HIGH);
  delayMicroseconds(10);
  digitalWrite(trigPin, LOW);

  long d = pulseIn(echoPin, HIGH, ECHO_TIMEOUT);
  if (d == 0) return -1;
  return d * 0.034 / 2;
}

// ---------- Ultrasonik: beberapa sampel + median ----------
float readDistance() {
  float samples[NUM_SAMPLES];
  int n = 0;

  for (int i = 0; i < NUM_SAMPLES; i++) {
    float v = readDistanceOnce();
    if (v > 0) samples[n++] = v;
    delay(SAMPLE_DELAY);
  }

  if (n == 0) return -1;

  for (int i = 1; i < n; i++) {
    float key = samples[i];
    int j = i - 1;
    while (j >= 0 && samples[j] > key) {
      samples[j + 1] = samples[j];
      j--;
    }
    samples[j + 1] = key;
  }
  return samples[n / 2];
}

// ---------- Koneksi ----------
void syncWaktu() {
  configTime(7 * 3600, 0, "pool.ntp.org", "time.google.com");
  unsigned long t0 = millis();
  while (time(nullptr) < 1700000000 && millis() - t0 < 10000) delay(200);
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
                         T_STATUS, 1, true, "offline");
  if (ok) {
    Serial.println("OK");
    mqtt.publish(T_STATUS, "online", true);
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

// ---------- Publish ----------
void kirimData(float tinggi, float debit, float estimasi, float keyakinan, int lv) {
  JsonDocument doc;
  doc["ketinggian_air"]  = tinggi;
  doc["kecepatan_debit"] = debit;
  doc["estimasi_buka"]   = estimasi;    // menit, dari model
  doc["status"]          = LEVEL_NAMA[lv];
  doc["keyakinan"]       = keyakinan;   // probabilitas kelas terpilih (0-1)
  char buf[256];
  serializeJson(doc, buf);
  mqtt.publish(T_DATA, buf);
  Serial.println(buf);
}

void kirimPerintah(int lv, float estimasi, unsigned long now) {
  if (lv == lastLevel && now - lastPerintahMs < PERINTAH_ULANG_MS) return;
  JsonDocument doc;
  doc["status"]        = LEVEL_NAMA[lv];
  doc["estimasi_buka"] = estimasi;
  char buf[96];
  serializeJson(doc, buf);
  if (mqtt.publish(T_PERINTAH, buf)) {
    lastLevel = lv;
    lastPerintahMs = now;
    Serial.printf("Perintah aktuator: %s\n", buf);
  }
}

void setup() {
  Serial.begin(115200);
  Serial.println("Memulai Node Sensor v3 (kalibrasi 15.4 cm)...");

  pinMode(trigPin, OUTPUT);
  pinMode(echoPin, INPUT);
  digitalWrite(trigPin, LOW);

  pinMode(flowPin, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(flowPin), pulseCounter, RISING);

  modelSiap = initModel();
  if (!modelSiap) Serial.println("PERINGATAN: model gagal dimuat, tidak ada perintah yang dikirim");

  connectWifi();
  syncWaktu();

  net.setCACert(CA_CERT);
  mqtt.setServer(MQTT_HOST, MQTT_PORT);
  mqtt.setBufferSize(512);
  mqtt.setKeepAlive(30);

  lastTime = millis();
}

void loop() {
  unsigned long now = millis();

  jagaKoneksi(now);
  if (mqtt.connected()) mqtt.loop();

  if (now - lastTime >= INTERVAL) {
    unsigned long pulses;
    portENTER_CRITICAL(&mux);
    pulses = pulseCount;
    pulseCount = 0;
    portEXIT_CRITICAL(&mux);

    float elapsedSec = (now - lastTime) / 1000.0;
    float freqHz = pulses / elapsedSec;
    flowRate_Lmin = freqHz / 7.5;   // YF-S201: Hz / 7.5 = L/min
    lastTime = now;

    distance_cm = readDistance();
    if (distance_cm < 0) {
      Serial.println("Ultrasonik gagal baca, data dilewati");
      return;
    }
    Serial.printf("jarak mentah=%.1f cm\n", distance_cm);   // untuk kalibrasi

    // Ketinggian air = jarak ke dasar - jarak terukur (hanya konversi pengukuran)
    float tinggi = constrain(JARAK_SENSOR_KE_DASAR_CM - distance_cm,
                             0, JARAK_SENSOR_KE_DASAR_CM);

    if (!modelSiap) {
      Serial.printf("tinggi=%.1f cm, debit=%.2f L/min (model tidak siap)\n", tinggi, flowRate_Lmin);
      return;
    }

    // Semua keputusan datang dari model
    int lv; float keyakinan, estimasi;
    if (!jalankanModel(tinggi, flowRate_Lmin, lv, keyakinan, estimasi)) {
      Serial.println("TFLite: Invoke gagal, data dilewati");
      return;
    }

    if (mqtt.connected()) {
      kirimData(tinggi, flowRate_Lmin, estimasi, keyakinan, lv);
      kirimPerintah(lv, estimasi, now);
    } else {
      Serial.println("MQTT putus, data tidak terkirim");
    }
  }
}
