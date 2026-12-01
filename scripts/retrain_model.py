import os
import datetime
import numpy as np
import tensorflow as tf
from supabase import create_client, Client

# 1. Inisialisasi Supabase Client
url: str = os.environ.get("SUPABASE_URL")
key: str = os.environ.get("SUPABASE_SERVICE_ROLE_KEY")
supabase: Client = create_client(url, key)

# 2. Tarik Data Telemetri Historis
response = supabase.table("data_bendungan").select("ketinggian_air_cm, debit_air_lpm, estimasi_buka_menit").execute()
data = response.data

if len(data) < 50:
    print("Data telemetri belum cukup untuk retraining (min 50 entri). Pipeline dibatalkan.")
    exit(0)

# 3. Preprocessing & Retraining (Contoh Regresi Sederhana)
X = np.array([[d["ketinggian_air_cm"], d["debit_air_lpm"]] for d in data])
y = np.array([d["estimasi_buka_menit"] for d in data])

model = tf.keras.Sequential([
    tf.keras.layers.Dense(8, activation='relu', input_shape=(2,)),
    tf.keras.layers.Dense(1)
])
model.compile(optimizer='adam', loss='mse', metrics=['mae'])
history = model.fit(X, y, epochs=50, verbose=0)

loss_mae = float(history.history['mae'][-1])
print(f"Retraining selesai. New Loss MAE: {loss_mae:.4f}")

# 4. Konversi ke TensorFlow Lite Binary (.bin)
converter = tf.lite.TFLiteConverter.from_keras_model(model)
tflite_model = converter.convert()

timestamp = datetime.datetime.now().strftime("%Y%m%d_%H%M%S")
version_name = f"model_{timestamp}"
file_name = f"{version_name}.bin"

with open(file_name, "wb") as f:
    f.write(tflite_model)

# 5. Upload File .bin ke Supabase Storage
with open(file_name, "rb") as f:
    supabase.storage.from_("firmware-ota").upload(
        path=file_name,
        file=f,
        file_options={"cache-control": "3600", "upsert": "true"}
    )

# Buat URL Publik setelah upload berhasil
public_url = f"{url}/storage/v1/object/public/firmware-ota/{file_name}"

# 6. Catat Log MLOps ke Tabel DB (riwayat_ota_model)
supabase.table("riwayat_ota_model").insert({
    "versi_firmware": version_name,
    "loss_mae": loss_mae,
    "binary_url": public_url,  # <-- Sekarang public_url sudah terdefinisi dengan benar
    "keterangan": "Automated retraining via GitHub Actions"
}).execute()

print(f"OTA Artifact berhasil di-deploy: {public_url}")
