"""
Erzeugt aus dem PlatformIO-Build die Release-Dateien eines Envs (leser oder tipper):
  <env>_vollstaendig.bin   komplettes Image ab 0x0 (Neuinstallation per esptool)
  <env>_firmware.bin       nur die Firmware (OTA-Upload über die Web-Oberfläche des Lesers)
  leser_littlefs.bin       nur beim Leser: Web-Oberfläche
  <env>_manifest.json      Version, Dateien, Offsets und Block "ota" (Größe + MD5 fürs Selbst-Update)

Aufruf (nach "pio run -e <env>", beim Leser auch "pio run -e leser -t buildfs"):
  python tools/release.py <ausgabeordner> <env> [version]
Die Offsets kommen aus partitions.csv.

Für GitHub Pages (Selbst-Update des Lesers, src/leser/update.cpp), nachdem beide Envs erzeugt sind:
  python tools/release.py pages <ausgabeordner> <zielordner>
schreibt <zielordner>/manifest.json und kopiert die Dateien dazu. Leser und Tipper müssen dieselbe Version haben.
Das Manifest dient zwei Zwecken:
  ota                       Selbst-Update des Lesers: {firmware, littlefs, tipper} mit Größe + MD5
  leser / tipper            Webflasher (webflasher/index.html): "neuinstallation" und "update" als
                            Listen {datei, offset}, beim Leser zusätzlich "wcfg" {offset, groesse}
"""
import csv
import hashlib
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

PROJEKT = Path(__file__).resolve().parent.parent
PIO = Path(os.environ.get("PLATFORMIO_CORE_DIR", Path.home() / ".platformio"))
BOOT_APP0 = PIO / "packages" / "framework-arduinoespressif32" / "tools" / "partitions" / "boot_app0.bin"
ESPTOOL = PIO / "packages" / "tool-esptoolpy" / "esptool.py"


def partitionen() -> dict[str, tuple[int, int]]:
    """Name -> (Offset, Größe) aus partitions.csv"""
    ergebnis = {}
    with open(PROJEKT / "partitions.csv") as f:
        zeilen = (z for z in f if z.strip() and not z.lstrip().startswith("#"))
        for name, _typ, _subtyp, offset, groesse, *_ in csv.reader(zeilen):
            ergebnis[name.strip()] = (int(offset, 0), int(groesse, 0))
    return ergebnis


def ota_angaben(ordner: Path, name: str) -> dict:
    inhalt = (ordner / name).read_bytes()
    return {"datei": name, "groesse": len(inhalt), "md5": hashlib.md5(inhalt).hexdigest()}


def webflasher_teile(manifest: dict) -> tuple[list[dict], list[dict]]:
    """(Neuinstallation, Update) aus den Dateien eines <env>_manifest.json. Das Update lässt Bootloader und
    Partitionstabelle weg, damit das NVS (Einstellungen, Registrierung) erhalten bleibt; boot_app0 sorgt dafür,
    dass nach einem früheren OTA-Update wieder app0 startet."""
    neu = [{"datei": d["datei"], "offset": d["offset"]} for d in manifest["dateien"]]
    update = [d for d in neu if not d["datei"].endswith(("_bootloader.bin", "_partitions.bin"))]
    return neu, update


def pages(quelle: Path, ziel: Path):
    leser = json.loads((quelle / "leser_manifest.json").read_text())
    tipper = json.loads((quelle / "tipper_manifest.json").read_text())
    if leser["version"] != tipper["version"]:
        sys.exit(f"Leser ({leser['version']}) und Tipper ({tipper['version']}) haben verschiedene Versionen")
    ziel.mkdir(parents=True, exist_ok=True)
    leser_neu, leser_update = webflasher_teile(leser)
    tipper_neu, tipper_update = webflasher_teile(tipper)
    for name in {d["datei"] for d in leser_neu + tipper_neu}:
        shutil.copyfile(quelle / name, ziel / name)
    wcfg = partitionen()["wcfg"]
    manifest = {
        "version": leser["version"],
        "ota": {
            "firmware": leser["ota"]["firmware"],
            "littlefs": leser["ota"]["littlefs"],
            "tipper": tipper["ota"]["firmware"],
        },
        "leser": {
            "neuinstallation": leser_neu,
            "update": leser_update,
            "wcfg": {"offset": wcfg[0], "groesse": wcfg[1]},
        },
        "tipper": {"neuinstallation": tipper_neu, "update": tipper_update},
    }
    (ziel / "manifest.json").write_text(json.dumps(manifest, indent=2, ensure_ascii=False))
    print(f"GitHub Pages: {ziel}/manifest.json ({manifest['version']})")


def main():
    if len(sys.argv) == 4 and sys.argv[1] == "pages":
        pages(Path(sys.argv[2]), Path(sys.argv[3]))
        return
    if len(sys.argv) < 3 or sys.argv[2] not in ("leser", "tipper"):
        sys.exit("Aufruf: python tools/release.py <ausgabeordner> leser|tipper [version]\n"
                 "       python tools/release.py pages <ausgabeordner> <zielordner>")
    ziel = Path(sys.argv[1])
    env = sys.argv[2]
    version = sys.argv[3] if len(sys.argv) > 3 else os.environ.get("FIRMWARE_VERSION", "dev")
    build = PROJEKT / ".pio" / "build" / env
    ziel.mkdir(parents=True, exist_ok=True)
    teile = partitionen()

    dateien = {
        f"{env}_bootloader.bin": (build / "bootloader.bin", 0x0),
        f"{env}_partitions.bin": (build / "partitions.bin", 0x8000),
        f"{env}_boot_app0.bin": (BOOT_APP0, teile["otadata"][0]),
        f"{env}_firmware.bin": (build / "firmware.bin", teile["app0"][0]),
    }
    if env == "leser":
        dateien["leser_littlefs.bin"] = (build / "littlefs.bin", teile["spiffs"][0])
    for name, (quelle, _) in dateien.items():
        shutil.copyfile(quelle, ziel / name)

    try:
        import esptool  # noqa: F401
        befehl = [sys.executable, "-m", "esptool"]
    except ImportError:
        befehl = [sys.executable, str(ESPTOOL)]
    befehl += ["--chip", "esp32s3", "merge_bin", "-o", str(ziel / f"{env}_vollstaendig.bin"),
               "--flash_mode", "keep", "--flash_freq", "keep", "--flash_size", "16MB"]
    for name, (_, offset) in sorted(dateien.items(), key=lambda d: d[1][1]):
        befehl += [hex(offset), str(ziel / name)]
    subprocess.run(befehl, check=True)

    def md5(name):
        return hashlib.md5((ziel / name).read_bytes()).hexdigest()

    manifest = {
        "version": version,
        "env": env,
        "chip": "ESP32-S3",
        "dateien": [{"datei": n, "offset": o, "md5": md5(n)} for n, (_, o) in sorted(dateien.items(), key=lambda d: d[1][1])],
        "ota": {"firmware": ota_angaben(ziel, f"{env}_firmware.bin")},
    }
    if env == "leser":
        manifest["ota"]["littlefs"] = ota_angaben(ziel, "leser_littlefs.bin")
    (ziel / f"{env}_manifest.json").write_text(json.dumps(manifest, indent=2, ensure_ascii=False))
    print(f"{env}: Release-Dateien in {ziel}")


if __name__ == "__main__":
    main()
