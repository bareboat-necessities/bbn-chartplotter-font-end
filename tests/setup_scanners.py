"""Send a new alarm only after the first hosted wizard frame is visible."""
import asyncio
from datetime import datetime, timezone
import http
import json
import os
import sys
import tempfile
from websockets.asyncio.server import serve


async def main():
    visible = asyncio.Event()
    base = "/signalk/v2/api/vessels/self/radars"

    def request(conn, req):
        if "Upgrade" in req.headers:
            return None
        if req.path == base:
            data = dict(version="3.4.0", radars={"A": {}, "B": {}})
        elif req.path.endswith("/capabilities"):
            data = dict(spokesPerRevolution=64, maxSpokeLength=64, supportedRanges=[1000],
                        controls={}, legend=dict(pixels=[dict(color="#00000000"), dict(color="#00ff00ff")]))
        elif req.path.endswith("/controls"):
            data = {}
        elif req.path.endswith("/targets"):
            data = []
        else:
            return conn.respond(http.HTTPStatus.NOT_FOUND, "")
        return conn.respond(http.HTTPStatus.OK, json.dumps(data))

    async def socket(ws):
        paths = [p["path"] for p in json.loads(await ws.recv())["subscribe"]]
        if len(paths) != 1:
            return await ws.wait_closed()
        channel = "B" if "notifications.radar.B.*" in paths else "A"

        async def alarm(name):
            item = dict(path=f"notifications.radar.{channel}.{name}", value=dict(state="alarm", message=name))
            update = dict(timestamp=datetime.now(timezone.utc).isoformat(), values=[item])
            await ws.send(json.dumps(dict(updates=[update])))

        await alarm("guard")
        if channel == "A":
            await visible.wait()
            await alarm("late")
        await ws.wait_closed()

    async with serve(socket, "127.0.0.1", 0, process_request=request) as server:
        root = f"http://127.0.0.1:{server.sockets[0].getsockname()[1]}"
        with tempfile.TemporaryDirectory() as folder:
            proc = await asyncio.create_subprocess_exec(
                sys.argv[1], "--setup-scanners", root, cwd=folder, stderr=asyncio.subprocess.PIPE,
                env=dict(os.environ, CHART_API_STATUS_TRACE="1"))

            async def exercise():
                async for line in proc.stderr:
                    sys.stderr.buffer.write(line)
                    if b"Setup status |" in line:
                        visible.set()
                assert await proc.wait() == 0 and visible.is_set()

            try:
                await asyncio.wait_for(exercise(), 40)
            finally:
                visible.set()
                if proc.returncode is None:
                    proc.kill()
                    await proc.wait()


asyncio.run(main())
