"""Reuse the pinned SDK's recursive DLL, runtime data and license staging."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path("build/_deps/chart_api-src/tools").resolve()))
import package_windows as sdk

prefix, root = map(Path, sys.argv[1:])
sdk.EXECUTABLES = ("chartplotter-front-end",)
sdk.package(prefix, prefix / "Library", root)
# Match GDAL_DATA to this exact conda GDAL build.
stage = sdk.Stage()
stage.copy_tree(prefix / "Library/share/gdal", root / "share/chart_api/gdal")
