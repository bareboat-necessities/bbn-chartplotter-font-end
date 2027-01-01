"""Run a TCP receiver alongside UDP wind and backup GNSS, PTY and stalled HTTP."""
import contextlib
import functools
import operator
import os
import socket
import subprocess
import tempfile
import sys
import json


def line(body):
    return ("$%s*%02X\r\n" % (body, functools.reduce(operator.xor, body.encode()))).encode()


with contextlib.ExitStack() as stack:
    def bind(kind):
        sock = stack.enter_context(socket.socket(type=kind))
        sock.settimeout(7)
        sock.bind(("127.0.0.1", 0))
        if kind == socket.SOCK_STREAM:
            sock.listen()
        return sock

    gps = bind(socket.SOCK_STREAM)
    wind = bind(socket.SOCK_DGRAM)
    spare = bind(socket.SOCK_DGRAM)
    destination = spare.getsockname()
    spare.close()
    device = ""
    if os.name == "posix":
        import fcntl
        import termios
        held_master, held_slave = os.openpty()
        stack.callback(os.close, held_master)
        stack.callback(os.close, held_slave)
        fcntl.flock(held_slave, fcntl.LOCK_EX | fcntl.LOCK_NB)
        original = termios.tcgetattr(held_slave)
        free_master, free_slave = os.openpty()
        stack.callback(os.close, free_master)
        stack.callback(os.close, free_slave)
        saved = termios.tcgetattr(free_slave)
        master, slave = os.openpty()
        unplug = stack.enter_context(contextlib.ExitStack())
        unplug.callback(os.close, master)
        stack.callback(os.close, slave)
        device = os.ttyname(slave)
        aliases = stack.enter_context(tempfile.TemporaryDirectory())
        os.symlink(device, os.path.join(aliases, "serial-by-id"))
    ais = bind(socket.SOCK_STREAM)
    args = [sys.argv[1], str(gps.getsockname()[1]), str(destination[1]), device, str(ais.getsockname()[1])]
    if len(sys.argv) > 2:
        stalled = bind(socket.SOCK_STREAM)
        args.append("http://127.0.0.1:%d/signalk" % stalled.getsockname()[1])
    env = os.environ.copy()
    env["TEST_BUSY_UDP"] = str(wind.getsockname()[1])
    if device:
        env["TEST_FREE_SERIAL"] = os.ttyname(free_slave)
        env["TEST_BUSY_SERIAL"] = os.ttyname(held_slave)
        env["TEST_SERIAL_ALIAS"] = os.path.join(aliases, "serial-by-id")
    app = stack.enter_context(subprocess.Popen(args, stdout=subprocess.PIPE, env=env))

    def check():
        if app.stdout.readline().strip() != b"ok":
            raise RuntimeError("Missing sensor acknowledgement")

    conn = stack.enter_context(gps.accept()[0])
    receiver = stack.enter_context(ais.accept()[0])
    receiver.sendall(line("GPRMC,123519,A,4500.000,N,01131.000,E,8.5,084.4,311226,003.1,W")
                     + b"!AIVDM,1,1,,A,13HOI:0P0000VOHLCnHQKwvL05Ip,0*23\r\n")
    if len(sys.argv) > 2:
        authority = "127.0.0.1:%d" % stalled.getsockname()[1]
        endpoints = {"endpoints": {"v1": {"signalk-http": "http://" + authority + "/api/",
                                         "signalk-ws": "ws://" + authority + "/stream"}}}
        model = {"self": "vessels.boat", "vessels": {"boat": {}}}
        for path, reply in [("discovery", endpoints), ("rest", model), ("upgrade", None)]:
            blocked = stack.enter_context(stalled.accept()[0])
            blocked.settimeout(3)
            headers = b""
            while b"\r\n\r\n" not in headers:
                data = blocked.recv(1024)
                if not data or len(headers) > 16384:
                    raise RuntimeError("Invalid HTTP request")
                headers += data
            assert headers.startswith(b"GET ")
            if path == sys.argv[2]:
                break
            body = json.dumps(reply).encode()
            blocked.sendall(b"HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: %d\r\n\r\n" % len(body) + body)
            blocked.close()
    check()  # UDP listener is bound, including on Windows.
    conn.sendall(line("GPRMC,123519,A,4800.000,N,01131.000,E,8.5,084.4,311226,003.1,W"))
    wind.sendto(line("IIMWV,315.0,R,12.2,N,A"), destination)
    check()
    wind.sendto(line("GPGGA,123520,4900.000,N,01131.000,E,1,08,0.9,30,M,0,M,,"), destination)
    conn.sendall(line("GPRMC,123521,V,,,,,,,311226,,,N"))
    check()
    wind.sendto(line("IIMWV,315.0,R,12.2,N,V"), destination)
    check()
    if device:
        os.write(master,line("HCHDG,091.5,,,003.0,W"))
        check()
        unplug.close()
        check()
    with gps.accept()[0] as probe:
        probe.sendall(line("GPRMC,123522,A,4600.000,N,01131.000,E,8.5,084.4,311226,003.1,W"))
    if app.wait(timeout=10):
        raise RuntimeError("Connector shutdown failed")
    if device:
        assert termios.tcgetattr(held_slave) == original
        assert termios.tcgetattr(free_slave) == saved
