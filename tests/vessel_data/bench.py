"""Optional Linux SDL measurements, including bursts from an AIS-only UDP receiver."""
import functools
import json
import operator
import os
from pathlib import Path
import select
import socket
import subprocess
import sys
import tempfile
import time


def sentence(mmsi):
    # Type 1 anonymous test position. Change the 30-bit identity only.
    payload = "13HOI:0P0000VOHLCnHQKwvL05Ip"
    six = [ord(c) - (56 if ord(c) > 87 else 48) for c in payload]
    bits = "".join(f"{value:06b}" for value in six)
    bits = bits[:8] + f"{mmsi:030b}" + bits[38:]
    six = [int(bits[i:i + 6], 2) for i in range(0, len(bits), 6)]
    payload = "".join(chr(n + (56 if n > 39 else 48)) for n in six)
    body = "AIVDM,1,1,,A," + payload + ",0"
    return ("!%s*%02X\r\n" % (body, functools.reduce(operator.xor, body.encode()))).encode()


def run(binary, count):
    with tempfile.TemporaryDirectory() as folder, socket.socket(type=socket.SOCK_DGRAM) as sock:
        with socket.socket(type=socket.SOCK_DGRAM) as spare:
            spare.bind(("127.0.0.1", 0))
            endpoint = spare.getsockname()
        item = dict(id=11, protocol=3, transport=2, address="127.0.0.1", portOrBaud=endpoint[1],
                    priority=0, independentMotion=False, enabled=True)
        config = dict(version=2, preferredSources=dict(gnss=0, depth=0, speed=0, wind=0, heading=0),
                      gpsd="", device="", remote="", recoveryMs=0, inputs=[item] if count else [])
        Path(folder, "measure.connections.json").write_text(json.dumps(config))
        lines = [sentence(220000000 + i) for i in range(count)]
        with subprocess.Popen([str(Path(binary).resolve())], cwd=folder, stdout=subprocess.PIPE,
                              env=dict(os.environ, SDL_VIDEODRIVER="dummy", **({"BENCH_PAN": "1"} if count else {})), text=True) as app:
            try:
                if not select.select([app.stdout], [], [], 15)[0]:
                    raise subprocess.TimeoutExpired(app.args, 15)
                if os.read(app.stdout.fileno(), 6) != b"ready\n":
                    raise RuntimeError("Benchmark failed to initialize")
                if count:
                    start = time.monotonic()
                    for n in range(45):
                        time.sleep(max(0, start + (n+1)*.1 - time.monotonic()))
                        for packet in range(4):
                            first = (n*4 + packet)*32
                            sock.sendto(b"".join(lines[i % count] for i in range(first, first+32)), endpoint)
                output, _ = app.communicate(timeout=15)
            except Exception:
                app.kill()
                app.communicate()
                raise
            if app.returncode:
                raise RuntimeError("Benchmark failed")
            print(binary, count, output, flush=True)


for binary in sys.argv[1:]:
    for count in (0, 4096):
        run(binary, count)
