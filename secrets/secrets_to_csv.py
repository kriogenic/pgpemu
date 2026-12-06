#!/usr/bin/env python3
# Convert secrets.yaml (format of secrets.example.yaml) to secrets.csv for the
# micro SD card of the ESP32-S3 build.
# run with: poetry run ./secrets_to_csv.py secrets.yaml secrets.csv

import sys

import yaml


def main():
    if len(sys.argv) != 3:
        print(f"Usage: {sys.argv[0]} <secrets.yaml> <secrets.csv>")
        sys.exit(1)

    with open(sys.argv[1], "r") as f:
        devices = yaml.safe_load(f)["devices"]

    lines = ["name,mac,key,blob"]
    for i, d in enumerate(devices):
        name = str(d["name"])
        mac, key, blob = bytes(d["mac"]), bytes(d["key"]), bytes(d["blob"])
        if "," in name or not 1 <= len(name) <= 15:
            sys.exit(f"device {i}: name must be 1..15 characters without commas")
        if (len(mac), len(key), len(blob)) != (6, 16, 256):
            sys.exit(f"device {i} ({name}): need mac=6, key=16, blob=256 bytes")
        lines.append(",".join([name, mac.hex(":").upper(), key.hex().upper(), blob.hex().upper()]))
        print(f"device {i}: {name}")

    with open(sys.argv[2], "w", newline="\n") as f:
        f.write("\n".join(lines) + "\n")
    print(f"wrote {len(devices)} device(s) to {sys.argv[2]}")


if __name__ == "__main__":
    main()
