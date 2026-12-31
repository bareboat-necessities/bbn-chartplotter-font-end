"""Reuse the pinned SDK's recursive DLL, runtime data and license staging."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path("build/_deps/chart_api-src/tools").resolve()))
import package_windows as sdk

prefix, root = map(Path, sys.argv[1:3])
sdk.EXECUTABLES = ("chartplotter-front-end",)
if sys.argv[3] == "arm64ec":
    # The SDK helper selects x64-only CRT binaries. Do not shadow Windows
    # on Arm's hybrid CRT with those copies in the application directory.
    for directory in sdk.runtime_sources(prefix):
        sdk.SYSTEM_ONLY.update(p.name.lower() for p in directory.glob("*.dll")
                               if sdk.VC_RUNTIME.match(p.name) and not p.name.lower().startswith("vcomp"))
sdk.package(prefix, prefix / "Library", root)
# Match GDAL_DATA to this exact conda GDAL build.
stage = sdk.Stage()
stage.copy_tree(prefix / "Library/share/gdal", root / "share/chart_api/gdal")
