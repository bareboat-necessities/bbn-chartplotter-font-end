"""A loopback-only Signal K discovery, REST and WebSocket fixture."""
import base64
import hashlib
import json
import select
import socket
import struct
import subprocess
import sys


def session(server, app, cycle):
    authority = "127.0.0.1:%d" % server.getsockname()[1]
    endpoints = {"endpoints": {"v1": {"signalk-http": "http://" + authority + "/api/",
                                     "signalk-ws": "ws://" + authority + "/stream"}}}
    initial = {"self": "vessels.boat", "vessels": {"boat": {}}}
    for path, reply in (("/signalk", endpoints), ("/api/", initial), ("/stream?subscribe=none", None)):
        with server.accept()[0] as conn:
            conn.settimeout(4)
            with conn.makefile("rb", buffering=0) as stream:
                request = stream.readline(512).split()
                if request[:2] != [b"GET", path.encode()]:
                    raise RuntimeError(request)
                headers = {}
                while True:
                    line = stream.readline(1024)
                    if line == b"\r\n":
                        break
                    name, value = line.strip().split(b":", 1)
                    headers[name.lower()] = value.strip()
                if reply is not None:
                    data = json.dumps(reply).encode()
                    conn.sendall(b"HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: %d\r\n\r\n" % len(data) + data)
                    continue
                key = headers[b"sec-websocket-key"] + b"258EAFA5-E914-47DA-95CA-C5AB0DC85B11"
                accept = base64.b64encode(hashlib.sha1(key).digest())
                conn.sendall(b"HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                             b"Sec-WebSocket-Accept: " + accept + b"\r\n\r\n")

                def read(size):
                    result = b""
                    while len(result) < size:
                        part = stream.read(size - len(result))
                        if not part:
                            raise EOFError()
                        result += part
                    return result

                header, length = read(2)
                if header != 129 or not (128 <= length < 254):
                    raise RuntimeError("Expected one short masked subscription")
                mask = read(4)
                message = bytes(c ^ mask[i % 4] for i, c in enumerate(read(length - 128)))
                if json.loads(message) != {"context": "vessels.*", "subscribe": [{"path": "*"}]}:
                    raise RuntimeError("Unexpected subscription")
                values = [{"path": "navigation.position", "value": {"latitude": 48+cycle, "longitude": 11}},
                          {"path": "environment.depth.belowTransducer", "value": 8.5},
                          {"path": "navigation.headingTrue", "value": 1.5707963267948966}]
                payload = json.dumps({"updates": [{"$source": "fixture", "values": values}]}).encode()
                conn.sendall(b"\x81\x7e" + struct.pack("!H", len(payload)) + payload)
                if app.stdout.readline().strip() != b"received":
                    raise RuntimeError("Remote measurements did not reach the subscription")
                if select.select([conn], [], [], .12)[0]:
                    raise RuntimeError("Unexpected extra subscription or echo")
                if not cycle:
                    conn.sendall(b"\x88\x00")


with socket.socket() as server:
    server.settimeout(9)
    server.bind(("127.0.0.1", 0))
    server.listen()
    url = "http://127.0.0.1:%d/signalk" % server.getsockname()[1]
    with subprocess.Popen([sys.argv[1], url], stdout=subprocess.PIPE) as app:
        session(server, app, 0)
        session(server, app, 1)
        if app.wait(timeout=3):
            raise RuntimeError("Playback failed")
