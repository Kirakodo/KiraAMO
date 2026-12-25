#!/usr/bin/env bash
# Baut drei Ordner:
#   dist/release/  -> Dateien für das GitHub Release (Firmware-Teile, Gesamtdatei, OTA-Datei, manifest.json)
#   dist/pages/    -> GitHub Pages: Skript, Stil, Installer (esptool-js); Firmware kommt aus dem neuesten Release
#   dist/keylink/  -> devsven.de SUBPAGES/keylink/ESPAMO/ (nur PHP-Karten)
set -euo pipefail
VER="${1:?Version fehlt}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
PIO="${PLATFORMIO_CORE_DIR:-$HOME/.platformio}"
rm -rf "$ROOT/dist" && mkdir -p "$ROOT/dist"
cp -r "$ROOT/pages" "$ROOT/dist/pages"
cp -r "$ROOT/keylink" "$ROOT/dist/keylink"
OUT="$ROOT/dist/release"
B="$ROOT/firmware/.pio/build/amoled-175"
mkdir -p "$OUT"

cp "$PIO/packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin" "$OUT/boot_app0.bin"
cp "$B/bootloader.bin" "$B/partitions.bin" "$OUT/"
cp "$B/firmware.bin" "$OUT/kiraamo-ota.bin"
# ESP32-S3: Bootloader liegt bei 0x0 (nicht 0x1000 wie beim ESP32)
python3 "$PIO/packages/tool-esptoolpy/esptool.py" --chip esp32s3 merge_bin -o "$OUT/kiraamo-full.bin" \
  --flash_mode keep --flash_freq keep --flash_size keep \
  0x0 "$OUT/bootloader.bin" 0x8000 "$OUT/partitions.bin" 0xe000 "$OUT/boot_app0.bin" 0x10000 "$OUT/kiraamo-ota.bin"

TEILE='[ { "datei": "bootloader.bin", "adresse": 0 }, { "datei": "partitions.bin", "adresse": 32768 }, { "datei": "boot_app0.bin", "adresse": 57344 }, { "datei": "kiraamo-ota.bin", "adresse": 65536 } ]'
cat > "$OUT/manifest.json" <<JSON
{
  "name": "KiraAMO",
  "version": "$VER",
  "chip": "ESP32-S3",
  "ota": "kiraamo-ota.bin",
  "teile": $TEILE,
  "komplett": { "datei": "kiraamo-full.bin", "adresse": 0 },
  "varianten": [
    { "id": "16mb", "name": "AMOLED 1,75\" rund (16 MB Flash)", "flash_mb": 16, "teile": $TEILE, "komplett": { "datei": "kiraamo-full.bin", "adresse": 0 } }
  ]
}
JSON
python3 -m json.tool "$OUT/manifest.json" >/dev/null
touch "$ROOT/dist/pages/.nojekyll"
echo "Fertig (Version $VER)"
find "$ROOT/dist" -maxdepth 2 | sort
