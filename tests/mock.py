"""Loopback-only provider. Requires Python websockets >= 14."""
import asyncio
import http
import json
import sys
import time
from websockets.asyncio.server import serve

async def main(binary, mode):
    base = "/mount/signalk/v2/api/vessels/self/radars"
    opened = closed = writes = 0
    changed = asyncio.Event()

    def http_request(conn, request):
        nonlocal writes
        path = request.path
        if "Upgrade" in request.headers:
            return None
        if path == base:
            data = dict(version="3.4.0", radars={"A": {"name": "Loopback", "replay": mode == "replay"}, "B": {"replay": True}})
        elif path == base + "/A/capabilities":
            data = dict(spokesPerRevolution=2048, maxSpokeLength=1024, supportedRanges=[1000],
                        controls=dict(gain=dict(dataType="number", minValue=0, maxValue=100, hasAuto=True)),
                        legend=dict(pixels=[dict(color="#00000000"), dict(color="#00ff00ff")]))
        elif path == base + "/A/controls":
            data = dict(gain=dict(value=50))
        elif path == base + "/A/targets":
            data = []
        else:
            raise AssertionError(path)
        return conn.respond(http.HTTPStatus.OK, json.dumps(data))

    async def socket(ws):
        nonlocal opened, closed
        path = ws.request.path
        if path.startswith("/mount/signalk/v1/stream?"):
            sub = json.loads(await ws.recv())
            assert any(p["path"] == "radars.A.controls.*" for p in sub["subscribe"])
            async def send(key, value):
                await ws.send(json.dumps({"updates":[{key:[dict(path="radars.A.controls.gain", value=value)]}]}))
            await send("values", dict(value=51))
            if opened >= 1 and mode == "commands":
                await changed.wait()
                await send("values", dict(value=60, auto=False))
                await send("meta", dict(isReadOnly=True))
            await ws.wait_closed()
        else:
            assert path == base + "/A/spokes"
            opened += 1
            try:
                await ws.send(bytes([18, 64, 0]))
                count = 0
                def varint(n):
                    return bytes([n]) if n < 128 else bytes([128 | (n & 127)]) + varint(n >> 7)
                start = int(time.time() * 1000)
                while True:
                    count += 1
                    if mode == "reconnect" and opened == 2 and count == 18:
                        await ws.close()
                        return
                    if mode in ("range", "replay"):
                        # Simulate a seek, a change of scale, then one delayed old row.
                        origin = start - 60000 if mode == "replay" and count >= 12 else start
                        distance = 2000 if count < 12 or count == 16 else 500
                        stamp = origin + (1 if count == 16 else count) * 10
                        row = bytes([16, 0, 24]) + varint(distance) + bytes([32]) + varint(stamp) + bytes([42, 3, 0, 1, 1])
                        await ws.send(bytes([18, len(row)]) + row)
                    else:
                        await ws.send(bytes([18, 10, 16, 0, 24, 232, 7, 42, 3, 0, 1, 1]))
                    await asyncio.sleep(.03)
            except Exception:
                pass
            finally:
                closed += 1

    # websockets' HTTP parser accepts GET only. Route PUT requests through a
    # tiny loopback proxy so the test also checks the method and JSON body.
    async with serve(socket, "127.0.0.1", 0, process_request=http_request) as server:
        async def proxy(reader, writer):
            nonlocal writes
            async def copy(src, dest):
                try:
                    while data := await src.read(65536):
                        dest.write(data)
                        await dest.drain()
                except ConnectionResetError:
                    pass
                finally:
                    dest.close()
            header = await reader.readuntil(b"\r\n\r\n")
            if not header.startswith(b"GET "):
                writes += 1
                assert header.startswith(f"PUT {base}/A/controls/gain ".encode())
                size = int(header.split(b"Content-Length: ")[1].split(b"\r")[0])
                assert json.loads(await reader.readexactly(size)) == dict(value=60, auto=False)
                result = dict(state="FAILED", statusCode=400) if mode == "failure" else dict(state="COMPLETED", statusCode=200)
                writer.write(b"HTTP/1.1 200 OK\r\nConnection: close\r\n\r\n" + json.dumps(result).encode())
                await writer.drain()
                writer.close()
                changed.set()
                return
            r,w = await asyncio.open_connection("127.0.0.1",server.sockets[0].getsockname()[1])
            w.write(header)
            await asyncio.gather(copy(reader,w),copy(r,writer))
        async with await asyncio.start_server(proxy,"127.0.0.1",0) as entry:
            port = entry.sockets[0].getsockname()[1]
            proc = await asyncio.create_subprocess_exec(binary,f"http://127.0.0.1:{port}/mount",mode)
            assert await proc.wait() == 0
            await asyncio.sleep(.15)
            assert opened == closed == {"range": 1, "replay": 1, "reconnect": 3}.get(mode, 2), (opened, closed)
            assert writes == int(mode in ("commands", "failure")), writes

asyncio.run(main(*sys.argv[1:]))
