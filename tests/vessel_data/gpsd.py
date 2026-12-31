"""GPSD loopback test, including records split across reads and reconnect."""
import socket
import subprocess
import sys
import time

with socket.socket() as server:
    server.bind(("127.0.0.1", 0))
    server.listen()
    server.settimeout(10)
    endpoint = "127.0.0.1:%d" % server.getsockname()[1]
    with subprocess.Popen([sys.argv[1], endpoint], stdout=subprocess.PIPE) as app:
        def check():
            if app.stdout.readline().strip() != b"ok":
                raise RuntimeError("Missing GPSD client acknowledgement")

        # This device never supplies coordinates. Its identity belongs only
        # to this WATCH, even when the daemon disconnects immediately.
        with server.accept()[0] as conn:
            conn.settimeout(5)
            with conn.makefile("rb") as stream:
                if not stream.readline().startswith(b"?WATCH="):
                    raise RuntimeError("Expected initial watch request")
                conn.sendall(b'{"class":"TPV","device":"old","mode":3,"speed":2}\n')
        for attempt in range(2):
            with server.accept()[0] as conn:
                conn.settimeout(5)
                with conn.makefile("rb") as stream:
                    if stream.readline() != b'?WATCH={"enable":true,"json":true};\n':
                        raise RuntimeError("Expected JSON watch request")
                    conn.sendall(b'{"class":"VERSION"}\r\ninvalid\n{"class":"T')
                    time.sleep(.1)
                    conn.sendall(b'PV","mode":3,"lat":42,"lon":-71}\r\n')
                    check()
                    if not attempt:
                        conn.sendall(b'{"class":"TPV","mode":1}\r\n' * 300)
                        check()
            if not attempt:
                check()
        if app.wait(timeout=5) != 0:
            raise RuntimeError("GPSD test failed")
