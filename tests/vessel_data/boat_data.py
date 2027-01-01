"""Two local GNSS receivers, stable readings across touch interactions."""
from contextlib import ExitStack
from functools import reduce
from operator import xor
from pathlib import Path
import os
import socket
import subprocess
import sys
import tempfile
import time


def sentence(body):
    return ("$%s*%02X\r\n" % (body, reduce(xor, body.encode()))).encode()


with ExitStack() as stack:
    servers = [stack.enter_context(socket.socket()) for _ in range(2)]
    for server in servers:
        server.bind(("127.0.0.1", 0))
        server.listen()
        server.settimeout(8)
    directory = stack.enter_context(tempfile.TemporaryDirectory())
    env = os.environ.copy()
    if env.get("BBN_CAPTURE_CONNECTIONS"):
        env["TEST_CAPTURE_DIR"] = str(Path.cwd())
    app = stack.enter_context(subprocess.Popen(
        [sys.argv[1], "--boat-data", *(str(s.getsockname()[1]) for s in servers)], cwd=directory, env=env))
    sockets = [stack.enter_context(s.accept()[0]) for s in servers]
    deadline = time.monotonic() + 18
    while app.poll() is None and time.monotonic() < deadline:
        for i, conn in enumerate(sockets):
            try:
                conn.sendall(sentence(f"GPRMC,123519,A,4{8+i}00.000,N,01131.000,E,8.5,084.4,311226,,,A")
                             + (sentence("SDDPT,5.0,-1.5") if not i else b""))
            except (BrokenPipeError, ConnectionResetError):
                break
        time.sleep(.15)
    if app.wait(timeout=2):
        raise RuntimeError("Boat data interaction failed")
