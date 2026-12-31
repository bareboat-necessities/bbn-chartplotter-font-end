"""Record the installed Vulkan helm on a private 800x480 Xvfb display."""

import argparse
from contextlib import closing, contextmanager
import json
import math
import os
from pathlib import Path
import sqlite3
import subprocess
import tempfile
import time
import xml.etree.ElementTree as ET


def xdo(*args):
    return subprocess.check_output(["xdotool", *map(str, args)], text=True, timeout=30).strip()


def tap(x, y, pause=.35):
    xdo("mousemove", x, y, "click", 1)
    time.sleep(pause)


def number(x, y, value):
    tap(x, y)
    for digit in value:
        row, col = divmod("123456789.0".index(digit), 3)
        tap(188 + 141 * col, 169 + 87 * row, .13)
    tap(612, 388)  # OK


def saved_view(cache, lon, lat, scale, anchor=(400, 244)):
    # The viewer's last-noaa-view uses Web Mercator metres and projected metres/pixel.
    x = 6378137 * math.radians(lon)
    y = 6378137 * math.asinh(math.tan(math.radians(lat)))
    # The helm chart runs from y=48 to 440. Put the requested fix at anchor.
    x += (400 - anchor[0]) * scale
    y += (anchor[1] - 244) * scale
    (cache / "last-noaa-view").write_text(f"NOAA-INTERACTIVE-VIEW-2\n{x} {y} {scale} 0 0 0\n")


class Demo:
    def __init__(self, binary, work):
        self.binary = binary
        self.work = work
        self.cache = work / "cache"
        self.cache.mkdir()
        self.log = work / "helm.log"
        self.clips = []
        self.navigation = work / "data/chartplotter/navigation.sqlite"

    @contextmanager
    def launch(self, *options):
        env = dict(os.environ, HOME=str(self.work), XDG_CONFIG_HOME=str(self.work),
                   XDG_CACHE_HOME=str(self.cache), XDG_DATA_HOME=str(self.work / "data"),
                   BBN_GPSD="off", LC_ALL="C", SDL_VIDEODRIVER="x11", CHART_API_STATUS_TRACE="1")
        env.pop("BBN_CHART_FILE", None)
        with self.log.open("w") as log, subprocess.Popen(
                [self.binary, "--cache-dir", self.cache, *options], cwd=self.work, env=env,
                stdout=log, stderr=subprocess.STDOUT) as self.app:
            try:
                self.focus("Front End")
                yield
                xdo("key", "Home", "Escape")
                if self.app.wait(timeout=30):
                    raise RuntimeError("Helm exited unsuccessfully")
            except Exception:
                print(self.log.read_text())
                raise
            finally:
                if self.app.poll() is None:
                    self.app.kill()

    def focus(self, title):
        self.window = xdo("search", "--sync", "--onlyvisible", "--limit", 1, "--all",
                          "--pid", self.app.pid, "--name", f"^BBN Chartplotter .*{title}$")
        xdo("windowfocus", "--sync", self.window, "mousemove", 310, 460)
        if "800x480" not in xdo("getwindowgeometry", self.window):
            raise RuntimeError("Expected an 800x480 window")
        # SDL maps its window before the first Vulkan frame is ready.
        self.wait(title, self.painted)

    def painted(self):
        pixel = subprocess.check_output([
            "ffmpeg", "-loglevel", "error", "-f", "x11grab", "-draw_mouse", "0",
            "-window_id", self.window, "-i", os.environ["DISPLAY"], "-frames:v", "1",
            "-vf", "scale=1:1", "-pix_fmt", "gray", "-f", "rawvideo", "-"], timeout=10)
        return pixel[0] > 20

    def wait(self, description, ready, timeout=30):
        print("Waiting for", description, flush=True)
        deadline = time.monotonic() + timeout
        while not ready():
            if self.app.poll() is not None or time.monotonic() > deadline:
                raise RuntimeError(f"Did not reach {description}")
            time.sleep(.2)

    def page(self, title, timeout=30):
        self.wait(title, lambda: f"Setup status | {title} |" in self.log.read_text(), timeout)

    def profile(self):
        return json.loads((self.work / "bbn-chartplotter/config.json").read_text())

    @contextmanager
    def record(self, caption):
        # Stop between scenes so network and routing latency stay out of the movie.
        print(caption, flush=True)
        clip = self.work / f"{len(self.clips)}.mp4"
        filters = ("fps=20,pad=iw:ih+64:0:0:color=0x081625,"
                   f"drawtext=font=DejaVu Sans:text='{caption}':fontsize=20:fontcolor=0x68e6d1:"
                   "x=(w-text_w)/2:y=490,"
                   "drawtext=font=DejaVu Sans:fontsize=13:fontcolor=0xb1c6d4:x=(w-text_w)/2:y=520:"
                   "text='NOAA ENC   ·   © OpenStreetMap contributors   ·   GEBCO 2026   /   Not for navigation'")
        with subprocess.Popen([
                "ffmpeg", "-loglevel", "error", "-f", "x11grab", "-framerate", "20",
                "-window_id", self.window, "-i", os.environ["DISPLAY"], "-vf", filters,
                "-c:v", "libx264", "-preset", "veryfast", "-crf", "20", "-pix_fmt", "yuv420p",
                "-threads", "2", clip], stdin=subprocess.PIPE) as recorder:
            try:
                time.sleep(.65)
                yield
            finally:
                recorder.communicate(b"q", timeout=15)
        if recorder.returncode or self.app.poll() is not None:
            raise RuntimeError(f"Recording failed during {caption}")
        self.clips.append(clip)

    def setup(self):
        with self.record("BBN Chartplotter  /  Home"):
            time.sleep(1.6)
        xdo("key", "F6")
        self.focus("Setup")
        self.page("Welcome")
        with self.record("My boat  /  Dimensions and clearance in metres"):
            tap(610, 445)
            self.page("Boat")
            number(262, 279, "8.5")
            number(363, 356, "2.7")
            number(445, 218, "1.3")
            number(78, 122, "12")
            time.sleep(.7)
            tap(644, 365)  # Routes
            number(500, 93, "0.5")
            number(500, 162, "1")
            time.sleep(.5)
            tap(38, 32)
            tap(610, 445)
            self.page("GPS antenna")
            tap(210, 300, .8)
        config = self.profile()
        if ([config["vessel"][key] for key in ("lengthMeters", "beamMeters", "draftMeters", "airDraftMeters")]
                != [8.5, 2.7, 1.3, 12] or config["routing"]["underKeelClearanceMeters"] != .5
                or config["routing"]["overheadClearanceMeters"] != 1):
            raise RuntimeError("Unexpected boat profile")

    def charts(self):
        tap(610, 445)
        self.page("Charts", 90)
        with self.record("NOAA East  /  New York and Long Island Sound"):
            tap(355, 85, .6)   # 3D relief
            tap(380, 180, .8)  # North America
            tap(525, 145, 1)   # Atlantic and Caribbean
            setup = self.profile()["setup"]
            if not setup["autoRelief"] or set(setup["selected"]) != {"world-shapes", "noaa-east"}:
                raise RuntimeError("NOAA East and 3D relief were not selected")
        tap(610, 445)  # Download
        # Only reached with explicit --accept-noaa-enc. Advance through the terms
        # until the wizard itself records acceptance, not into the next screen.
        for _ in range(30):
            if "noaa" in self.profile().get("agreements", {}):
                break
            tap(610, 445, .5)
        else:
            raise RuntimeError("NOAA agreement not recorded")

        # The world basemap installs first. Show progress once it is active.
        registry = self.cache / "packs/registry.sqlite"
        with closing(sqlite3.connect(registry.as_uri() + "?mode=ro", uri=True)) as db:
            def installed():
                if "Setup status | Installation |" in self.log.read_text():
                    raise RuntimeError("Chart installation stopped")
                return {row[0] for row in db.execute("SELECT id FROM active")}

            self.wait("world basemap", lambda: "world-shapes" in installed(), 1200)
            with self.record("Installing charts and 3D relief"):
                time.sleep(1.6)
            packs = {"world-shapes", "noaa-east", "world-3d", "noaa-east-3d"}
            self.wait("NOAA East and relief", lambda: packs <= installed(), 1500)
        self.page("Ready")
        with self.record("Charts installed  /  Ready to explore"):
            time.sleep(1.2)
        saved_view(self.cache, -74.022, 40.695, 16)
        tap(610, 445)
        self.focus("Front End")

    def harbor(self):
        tap(211, 185, 5)
        with self.record("New York Harbor  /  Tilt into 3D and rotate"):
            xdo("key", "--delay", 140, *(["w"] * 13))
            time.sleep(2.3)
            xdo("key", "--delay", 360, *(["e"] * 5))
            time.sleep(2)
        frames = subprocess.check_output([
            "ffmpeg", "-v", "error", "-i", self.clips[-1], "-vf",
            "crop=600:300:100:90,fps=4,mpdecimate", "-f", "framemd5", "-"], text=True)
        if frames.count("\n0,") < 5:
            raise RuntimeError("Chart did not move during tilt and rotation")

    def route(self):
        tap(211, 185, 4)
        with self.record("Auto route  /  Hudson River to Long Island Sound"):
            tap(51, 80, .7)     # Routes
            tap(355, 90, .9)    # Haverstraw
            # Zoom out 8x about A to reveal the Sound without moving A.
            xdo("mousemove", 355, 90, "click", "--repeat", 12, "--delay", 135, 5)
            time.sleep(1)
            tap(460, 212, 1)    # Western Sound
            tap(612, 406, 1.4)  # Auto route
            tap(663, 405, 1)    # Confirm the wizard's boat and planner margins

        # Save is a no-op until a reviewed proposal exists. Read only the
        # application's own saved passage, never inject a route into the demo.
        with closing(sqlite3.connect(self.navigation.as_uri() + "?mode=ro", uri=True)) as db:
            def saved():
                xdo("key", "ctrl+alt+s")
                time.sleep(.7)
                return db.execute("SELECT gpx FROM passages_v1 WHERE name='viewer'").fetchone()

            self.wait("a checked proposal", saved, 180)
            xml, = db.execute("SELECT gpx FROM passages_v1 WHERE name='viewer'").fetchone()
            points = [(float(p.get("lon")), float(p.get("lat")))
                      for p in ET.fromstring(xml).findall(".//{*}rtept")]
            if (math.dist(points[0], (-73.935, 41.19)) > .002 or math.dist(points[-1], (-73.65, 40.94)) > .002
                    or not any(-74.03 < lon < -74 and lat < 40.71 for lon, lat in points)
                    or not db.execute("SELECT 1 FROM passage_sources_v1 WHERE name='viewer' AND producer='550'").fetchone()):
                raise RuntimeError("Expected a NOAA passage around the Battery")
        with self.record("Around the Battery and up the East River"):
            time.sleep(2)
            xdo("mousemove", 322, 345, "click", "--repeat", 12, "--delay", 150, 4)
            time.sleep(2)
            tap(711, 405, 1.5)  # Use route

    def finish(self, output):
        # The helm saves the draft on exit. It must include generated turns.
        with closing(sqlite3.connect(self.navigation.as_uri() + "?mode=ro", uri=True)) as db:
            if not db.execute("SELECT 1 FROM draft_points WHERE generated=1").fetchone():
                raise RuntimeError("Auto route not applied")
        playlist = self.work / "clips.txt"
        playlist.write_text("".join(f"file {clip.name}\n" for clip in self.clips))
        output.parent.mkdir(parents=True, exist_ok=True)
        subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-f", "concat", "-i", playlist,
                        "-c", "copy", "-movflags", "+faststart", output], check=True)
        duration = float(subprocess.check_output([
            "ffprobe", "-v", "error", "-show_entries", "format=duration", "-of", "csv=p=0", output]))
        if not 25 < duration < 60 or output.stat().st_size > 10 * 1024**2:
            raise RuntimeError("Expected a short demo under 10 MiB")
        print(f"{output}: {duration:.1f} seconds, {output.stat().st_size} bytes")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--accept-noaa-enc", action="store_true", required=True,
                        help="Accept https://charts.noaa.gov/ENCs/Agreement.shtml for this run")
    parser.add_argument("binary", type=Path)
    args = parser.parse_args()
    subprocess.run(["xsetroot", "-cursor_name", "left_ptr"], check=True)
    with tempfile.TemporaryDirectory() as directory:
        demo = Demo(args.binary.resolve(strict=True), Path(directory))
        with demo.launch("--skip-setup"):
            demo.setup()
            demo.charts()
            demo.harbor()
        # Start close to the Hudson. After zooming out, B is 105 pixels east of A.
        scale = 6378137 * math.radians(-73.65 - (-73.935)) / 105
        saved_view(demo.cache, -73.935, 41.19, scale / 8, anchor=(355, 90))
        with demo.launch():
            demo.route()
        demo.finish(Path("build/demo-video.mp4"))
