"""Coordinate each transition with the real helm loop, including a quiet reconnect."""
import asyncio
import http
import json
import sys
import tempfile
from datetime import datetime, timezone, timedelta
from websockets.asyncio.server import serve

async def main():
    hidden, clear = asyncio.Event(), asyncio.Event()
    base = "/signalk/v2/api/vessels/self/radars"
    sessions = 0
    writes = []
    def request(conn, req):
        if "Upgrade" in req.headers:
            return None
        if req.path == base:
            data = dict(version="3.4.0", radars={"A": {}, "B": {}, "R": {"replay": True},
                                                    "E": {"brand": "Emulator"}})
        elif req.path.endswith("/capabilities"):
            data = dict(spokesPerRevolution=64, maxSpokeLength=64, supportedRanges=[1000],
                        controls={}, legend=dict(pixels=[dict(color="#00000000"), dict(color="#00ff00ff")]))
        elif req.path.endswith("/controls"):
            data = {}
        elif req.path.endswith("/targets"):
            data = []
        else:
            writes.append(req.path)
            return conn.respond(http.HTTPStatus.BAD_REQUEST, "")
        return conn.respond(http.HTTPStatus.OK, json.dumps(data))

    start = datetime.now(timezone.utc) - timedelta(seconds=6)
    async def socket(ws):
        nonlocal sessions
        if ws.request.path.endswith("/spokes"):
            return await ws.wait_closed()
        paths = [p["path"] for p in json.loads(await ws.recv())["subscribe"]]
        channel = "B" if "notifications.radar.B.*" in paths else "A"
        async def send(name, state, sec):
            stamp = (start + timedelta(seconds=sec)).isoformat()
            value = dict(state=state, message=name) if state else None
            item = dict(path=f"notifications.radar.{channel}.{name}", value=value)
            await ws.send(json.dumps(dict(updates=[dict(timestamp=stamp, values=[item])])))
        if len(paths) > 1:  # display stream
            await send("guard", "alarm", 1)
        elif channel == "B":
            await hidden.wait()
            await send("guard", "warn", 1)
        else:
            sessions += 1
            if sessions == 1:
                await send("guard", "alarm", 1)
                await hidden.wait()
                return await ws.close()
            await send("guard", None, 0)
            await send("other", "warn", 2)
            await clear.wait()
            await send("guard", "normal", 3)
            await send("guard", None, 4)
            await send("guard", "alarm", 5)
        await ws.wait_closed()

    async with serve(socket, "127.0.0.1", 0, process_request=request) as server:
        root = f"http://127.0.0.1:{server.sockets[0].getsockname()[1]}"
        with tempfile.TemporaryDirectory() as work:
            proc = await asyncio.create_subprocess_exec(sys.argv[1], root, cwd=work, stdout=asyncio.subprocess.PIPE)
            async for line in proc.stdout:
                if line.strip() == b"hidden":
                    hidden.set()
                if line.strip() == b"clear":
                    clear.set()
            hidden.set()
            clear.set()
            assert await proc.wait() == 0
        assert sessions == 2 and not writes

asyncio.run(main())
