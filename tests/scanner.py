"""Coordinate each transition with the real helm loop, including a quiet reconnect."""
import asyncio
import http
import json
import sys
import tempfile
from datetime import datetime, timezone, timedelta
from websockets.asyncio.server import serve

async def main():
    hidden, lost, clear = asyncio.Event(), asyncio.Event(), asyncio.Event()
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
        async def batch(state):
            stamp = (start + timedelta(seconds=2)).isoformat()
            items = [dict(path=f"notifications.radar.{channel}.test{i}", value=state)
                     for i in range(513)]
            await ws.send(json.dumps(dict(updates=[dict(timestamp=stamp, values=items)])))
        if len(paths) > 1:  # display stream
            await send("guard", "alarm", 1)
        elif channel == "B":
            await hidden.wait()
            await send("guard", "warn", 1)
            await batch(dict(state="warn"))  # Signal degraded coverage if all slots are active.
        else:
            sessions += 1
            if sessions == 1:
                await send("guard", "alarm", 1)
                await hidden.wait()
                return await ws.close()
            await send("guard", None, 0)
            await batch(None)  # Historical clears must not crowd out a real alarm.
            await send("test512", "alarm", 1)  # A stale raise after the latest clear.
            await send("other", "warn", 2)
            await clear.wait()
            await send("guard", "normal", 3)
            await send("guard", None, 4)
            await send("guard", "alarm", 5)
        await ws.wait_closed()

    async with serve(socket, "127.0.0.1", 0, process_request=request) as server:
        # Detect commands before the WebSocket server's GET-only HTTP parser.
        async def proxy(reader, writer):
            async def copy(src, dest):
                try:
                    while data := await src.read(65536):
                        dest.write(data)
                        await dest.drain()
                except ConnectionError:
                    pass
                finally:
                    dest.close()
            try:
                header = await reader.readuntil(b"\r\n\r\n")
                if not header.startswith(b"GET "):
                    writes.append(header.split()[0])
                    return
                # Hold the replacement WebSocket handshake until the helm
                # observes the disconnect, even when the test runner is busy.
                if hidden.is_set() and header.startswith(b"GET /signalk/v1/stream"):
                    await lost.wait()
                upstream, out = await asyncio.open_connection("127.0.0.1", server.sockets[0].getsockname()[1])
                out.write(header)
                await asyncio.gather(copy(reader, out), copy(upstream, writer))
            except asyncio.IncompleteReadError:
                pass
            finally:
                writer.close()

        async with await asyncio.start_server(proxy, "127.0.0.1", 0) as entry:
            port = entry.sockets[0].getsockname()[1]
            # Prove the fixture observes a rejected write before starting the helm.
            reader, writer = await asyncio.open_connection("127.0.0.1", port)
            writer.write(b"PUT / HTTP/1.1\r\nHost: localhost\r\n\r\n")
            await writer.drain()
            await reader.read()
            writer.close()
            assert writes == [b"PUT"]
            writes.clear()
            root = f"http://127.0.0.1:{port}"
            with tempfile.TemporaryDirectory() as work:
                proc = await asyncio.create_subprocess_exec(sys.argv[1], root, cwd=work, stdout=asyncio.subprocess.PIPE)
                async for line in proc.stdout:
                    if line.strip() == b"hidden":
                        hidden.set()
                    if line.strip() == b"lost":
                        lost.set()
                    if line.strip() == b"clear":
                        clear.set()
                hidden.set()
                lost.set()
                clear.set()
                assert await proc.wait() == 0
        assert sessions == 2 and not writes

asyncio.run(main())
