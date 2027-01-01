"""An actual window and receive-only local instruments, with no GPSD or server."""
import functools
import operator
import socket
import subprocess
import sys
import tempfile


def line(body):
    return ("$%s*%02X\r\n" % (body, functools.reduce(operator.xor, body.encode()))).encode()


with socket.socket() as server, tempfile.TemporaryDirectory() as directory:
    server.settimeout(10)
    server.bind(("127.0.0.1", 0))
    server.listen()
    with subprocess.Popen([sys.argv[1], "--sensors", str(server.getsockname()[1])],
                          cwd=directory, stdout=subprocess.PIPE) as app:
        with server.accept()[0] as conn:
            conn.sendall(b"".join(line(body) for body in (
                "GPRMC,123519,A,4800.000,N,01131.000,E,8.5,084.4,311226,003.1,W",
                "SDDPT,12.5,-1.5", "IIMWV,315.0,R,12.2,N,A", "HCHDG,091.5,,,003.0,W")))
            if app.stdout.readline().strip() != b"live":
                raise RuntimeError("Missing live measurements")
            conn.sendall(line("IIMWV,315.0,R,12.2,N,V"))
            if app.wait(timeout=12):
                raise RuntimeError("Wind loss or silent expiry failed")
