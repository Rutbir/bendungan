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
X = np.array([[d["ketinggian_air_cm"], d["debit_air_lpm"]] for d in data], dtype=np.float32)
y = np.array([d["estimasi_buka_menit"] for d in data], dtype=np.float32)

model = tf.keras.Sequential([
    tf.keras.layers.Input(shape=(2,)),
    tf.keras.layers.Dense(8, activation='relu'),
    tf.keras.layers.Dense(1)
])
model.compile(optimizer='adam', loss='mse', metrics=['mae'])
history = model.fit(X, y, epochs=50, verbose=0)

loss_mae = float(history.history['mae'][-1])
print(f"Retraining selesai. New Loss MAE: {loss_mae:.4f}")

# 4. Konversi ke TensorFlow Lite lalu ke C header (model_data.h)
converter = tf.lite.TFLiteConverter.from_keras_model(model)
tflite_model = converter.convert()


def to_c_header(data: bytes, array_name: str = "model_tflite") -> str:
    """Ubah bytes TFLite jadi header C (setara `xxd -i`)."""
    lines = []
    for i in range(0, len(data), 12):
        chunk = data[i:i + 12]
        lines.append("  " + ", ".join(f"0x{b:02x}" for b in chunk))
    body = ",\n".join(lines)
    return (
        "#ifndef MODEL_DATA_H\n"
        "#define MODEL_DATA_H\n\n"
        f"// Auto-generated oleh retrain_model.py, MAE = {loss_mae:.4f}\n"
        f"alignas(8) const unsigned char {array_name}[] = {{\n"
        f"{body}\n"
        "};\n\n"
        f"const unsigned int {array_name}_len = {len(data)};\n\n"
        "#endif\n"
    )


header_text = to_c_header(tflite_model)

timestamp = datetime.datetime.now().strftime("%Y%m%d_%H%M%S")
version_name = f"model_{timestamp}"
file_name = "model_data.h"                       # nama yang di-include di sketch ESP32
versioned_name = f"model_data_{timestamp}.h"     # arsip per versi

with open(file_name, "w") as f:
    f.write(header_text)

# 5. Upload ke Supabase Storage (arsip versi + salinan terbaru)
upload_opts = {"cache-control": "3600", "upsert": "true", "content-type": "text/plain"}

for target in (versioned_name, file_name):
    with open(file_name, "rb") as f:
        supabase.storage.from_("firmware-ota").upload(
            path=target,
            file=f.read(),
            file_options=upload_opts
        )

public_url = f"{url}/storage/v1/object/public/firmware-ota/{versioned_name}"

# 6. Catat Log MLOps ke Tabel DB (riwayat_ota_model)
supabase.table("riwayat_ota_model").insert({
    "versi_firmware": version_name,
    "loss_mae": loss_mae,
    "binary_url": public_url,
    "keterangan": "Automated retraining via GitHub Actions (output: model_data.h)"
}).execute()

print(f"Header model berhasil di-deploy: {public_url}")
