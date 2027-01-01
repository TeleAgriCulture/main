"""Compile the firmware's LMIC sources except the physical radio driver."""
import configparser
import re
from pathlib import Path

Import("env")
root = Path(env["PROJECT_DIR"]).parents[1]
config = configparser.RawConfigParser()
config.read(root / "platformio.ini")
flags = "\n".join(config[s]["build_flags"] for s in
                  ("env:esp32-s3-devkitc-1", "env:" + env["PIOENV"]))
defines = re.findall(r"-D\s+((?:CFG_|LMIC_COUNTRY_|LMIC_LORAWAN_|ARDUINO_LMIC_|DISABLE_)\S+)", flags)
src = root / ".pio/libdeps/EU/MCCI LoRaWAN LMIC library/src"
if not src.is_dir():
    raise RuntimeError("Run pio pkg install -e EU in the repository root first")
env.Append(CPPPATH=[str(src), str(root / "lib/lora_TAC/src")], LIBS=["crypto"],
           CPPDEFINES=[tuple(d.split("=", 1)) if "=" in d else d for d in defines])
env.BuildSources("$BUILD_DIR/mac", str(src), src_filter=[
    "+<lmic/*.c>", "-<lmic/radio.c>", "-<lmic/lmic_compliance.c>", "+<aes/*.c>", "+<aes/ideetron/*.cpp>"])
