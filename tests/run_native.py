"""Run TAC policy, C++ to TTN interoperability and regional LMIC tests locally."""
import json
from pathlib import Path
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
SERIAL = ROOT / ".pio/libdeps/EU/LoRa Serialization/src"


def run(*args, **kwargs):
    return subprocess.run(args, cwd=ROOT, check=True, **kwargs)


def decoder(tmp):
    js = shutil.which("node") or shutil.which("cjs")
    if not js:
        raise SystemExit("Install Node.js or cjs for TTN tests")
    binary = tmp / "fixtures"
    run("g++", "-std=c++11", "-include", "cstdio", "-include", "cmath",
        "-include", "cstring", "-Itests/native/stubs", "-Ilib/init_TAC/src",
        "-Ilib/lora_TAC/src", "-Iinclude", "-I", SERIAL, "tests/native/fixtures.cpp",
        SERIAL / "LoraEncoder.cpp", SERIAL / "LoraMessage.cpp", "-o", binary)
    frames = [json.loads(line) for line in run(binary, stdout=subprocess.PIPE).stdout.splitlines()]
    names = """Battery temp hum press height TDS MOIS LUX Ambient H2 CO CO2 NO2 NH3
               C4H10 C3H8 CH4 C2H5OH alt OPR DO EC PH SOUND DEPTH UV_I RGB ANGLE
               KOHM red green blue clear wind_dir wind_spd BPM acc_x acc_y acc_z flame""".split()
    integers = set(range(5, 19)) | {26, 29, 30, 31, 32, 33, 35}
    if len(frames) != len(names)+2 or frames[-1] != [77, 2, 0, 15, 118, 8, 145]:
        raise ValueError("Unexpected sensor count or FPort 2 layout")
    tenths = {"press", "height", "DEPTH", "SOUND", "ANGLE", "wind_spd"}
    cases = [[1, frames[i], {name: 42 if i in integers else 42.3 if name in tenths else 42.25}]
             for i, name in enumerate(names)]
    cases.extend([[1, frames[-2], {"temp": -12.5, "temp2": 0}], [2, frames[-1], {}]])
    source = (ROOT / "TTN_JS/ttn_encoder.js").read_text()
    tests = (ROOT / "TTN_JS/ttn_encoder.test.js").read_text()
    # Supply the same source to Node and cjs, which lacks Node's fs module.
    script = tmp / "decoder.js"
    script.write_text("const source = " + json.dumps(source) + ";\n" +
                      tests[tests.index("const decode ="):] +
                      "\nfor (const args of " + json.dumps(cases) + ") check(...args);\n")
    run(js, script)
    print(f"{len(cases)} firmware to TTN cases passed", flush=True)


def main():
    if not SERIAL.is_dir():
        raise SystemExit("Run pio pkg install -e EU from the project root first")
    with tempfile.TemporaryDirectory() as directory:
        tmp = Path(directory)
        for test in sorted((ROOT / "tests").glob("*_test.cpp")):
            run("g++", "-std=c++11", "-Wall", "-Wextra", "-Werror", test, "-o", tmp/test.stem)
            run(tmp/test.stem)
        decoder(tmp)
    pio = shutil.which("pio") or Path.home() / ".platformio/penv/bin/pio"
    if not Path(pio).is_file():
        raise SystemExit("Install PlatformIO Core or add pio to PATH")
    raise SystemExit(subprocess.call([pio, "test", "-d", "tests/native"], cwd=ROOT))


if __name__ == "__main__":
    main()
