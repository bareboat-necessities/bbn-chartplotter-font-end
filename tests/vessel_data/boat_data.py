"""Two local GNSS receivers, stable readings across touch interactions."""
from contextlib import ExitStack
from datetime import datetime, timezone
from functools import reduce
from operator import xor
from pathlib import Path
import os
import select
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
    connections = [1, 1]
    deadline = time.monotonic() + 23
    while app.poll() is None and time.monotonic() < deadline:
        drop = (Path(directory) / "drop-helm").exists()
        if drop:
            sockets[0].close()
        # A repeated UTC epoch is still the original fix. Keep sending new
        # fixes while the operator edits settings, even on slower runners.
        now = datetime.now(timezone.utc)
        epoch = now.strftime("%H%M%S.%f")[:-3]
        date = now.strftime("%d%m%y")
        for i, server in enumerate(servers):
            if i == 0 and drop:
                continue
            if select.select([server], [], [], 0)[0]:
                sockets[i].close()
                sockets[i] = stack.enter_context(server.accept()[0])
                connections[i] += 1
            conn = sockets[i]
            if conn.fileno() == -1:
                continue
            try:
                depth = "SDDPT,6.5,0" if i else "SDDPT,5.0,-1.5"
                conn.sendall(sentence(f"GPRMC,{epoch},A,4{8+i}00.000,N,01131.000,E,8.5,084.4,{date},,,A")
                             + sentence(depth)
                             + sentence("HCHDG,091.5,,,003.0,W")
                             + sentence("IIMWV,315.0,R,12.2,N,A"))
            except (BrokenPipeError, ConnectionResetError, ConnectionAbortedError):
                conn.close()
        time.sleep(.08)
    if app.poll() is None:
        app.kill()
    if app.wait(timeout=2):
        raise RuntimeError("Boat data interaction failed")
    # Three approved saves reconnect both feeds. Only the failed input retries.
    if connections != [5, 4]:
        raise RuntimeError(f"Unexpected reconnects during navigation or editing: {connections}")
