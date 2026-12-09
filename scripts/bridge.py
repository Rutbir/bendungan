import json
import os
import ssl

import paho.mqtt.client as mqtt
from dotenv import load_dotenv
import httpx

load_dotenv(override=True)  # .env menang atas variabel sistem

MQTT_HOST = os.environ["MQTT_HOST"]
MQTT_PORT = int(os.getenv("MQTT_PORT", "8883"))
MQTT_USER = os.environ["MQTT_USER"]
MQTT_PASS = os.environ["MQTT_PASS"]
MQTT_CA = os.getenv("MQTT_CA", "emqxsl-ca.crt")
TOPIC = os.getenv("MQTT_TOPIC", "air/sensor/data")

SUPABASE_URL = os.environ["SUPABASE_URL"]
SUPABASE_KEY = os.environ["SUPABASE_KEY"]
TABLE = os.getenv("SUPABASE_TABLE", "data_bendungan")

INSERT_URL = f"{SUPABASE_URL.rstrip('/')}/rest/v1/{TABLE}"
http = httpx.Client(
    headers={
        "apikey": SUPABASE_KEY,
        "Content-Type": "application/json",
        "Prefer": "return=minimal",
    },
    timeout=10,
)
jumlah = 0


def on_connect(client, userdata, flags, reason_code, properties=None):
    print("Terhubung ke EMQX:", reason_code)
    client.subscribe(TOPIC, qos=1)


def on_message(client, userdata, msg):
    global jumlah
    try:
        d = json.loads(msg.payload)
        # kunci kiri = nama kolom di Supabase, kanan = kunci JSON dari ESP32
        row = {
            "ketinggian_air_cm": d["ketinggian_air"],
            "debit_air_lpm": d["kecepatan_debit"],
            "estimasi_buka_menit": d["estimasi_buka"],
            "status": d["status"],
        }
        # kolom id dan waktu diisi otomatis oleh Supabase
        r = http.post(INSERT_URL, json=row)
        if r.status_code >= 300:
            print("Gagal simpan:", r.status_code, r.text)
            return
        jumlah += 1
        print(f"[{jumlah}] tersimpan: {row}")
    except Exception as e:
        print("Gagal simpan:", e, "| payload:", msg.payload)


client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id="bridge-python")
client.username_pw_set(MQTT_USER, MQTT_PASS)
client.tls_set(ca_certs=MQTT_CA, tls_version=ssl.PROTOCOL_TLS_CLIENT)
client.on_connect = on_connect
client.on_message = on_message

client.connect(MQTT_HOST, MQTT_PORT)
client.loop_forever()  # reconnect otomatis kalau koneksi putus
