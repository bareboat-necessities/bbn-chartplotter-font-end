"""Local Signal K v2 provider with rejection, timeout and readback."""
import http.server
import json
import math
import subprocess
import sys
import threading
import time

writes = []
prefix = "/signalk/v2/api/vessels/self/autopilots/"

class Pilot(http.server.BaseHTTPRequestHandler):
    def reply(self, data):
        self.send_response(200)
        self.end_headers()
        self.wfile.write(json.dumps(data).encode())

    def do_GET(self):
        if self.path == prefix + "D":
            self.reply(dict(state="off-line", engaged=False))
            return
        assert self.path in (prefix + "A", prefix + "B", prefix + "C")
        modes = ["wind"] if self.path == prefix + "C" else ["compass"]
        active = 3 <= len(writes) < 5
        states = [dict(name="auto", engaged=True), dict(name="standby", engaged=False)]
        self.reply(dict(state="auto" if active else "standby", engaged=active, mode="compass",
                        target=math.radians(91 if len(writes) == 4 else 90),
                        options=dict(modes=modes, states=states, actions=[])))

    def do_POST(self):
        writes.append((self.command, self.path))
        if len(writes) == 1:
            self.send_error(403)
        elif len(writes) == 2:
            time.sleep(1.6)
        else:
            self.reply(dict(statusCode=200))

    def do_PUT(self):
        assert json.loads(self.rfile.read(int(self.headers["Content-Length"]))) == dict(value=1, units="deg")
        self.do_POST()

with http.server.ThreadingHTTPServer(("127.0.0.1", 0), Pilot) as server:
    threading.Thread(target=server.serve_forever, daemon=True).start()
    subprocess.run([sys.argv[1], f"http://127.0.0.1:{server.server_port}"], check=True, timeout=20)
    server.shutdown()
assert writes == [("POST", prefix + "B/engage")] * 3 + [
    ("PUT", prefix + "B/target/adjust"), ("POST", prefix + "B/disengage")]
