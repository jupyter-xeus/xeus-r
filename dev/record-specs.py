"""Record the packages requested in pixi.toml in the WebAssembly prefix.

Usage: python dev/record-specs.py <prefix>

`%mamba install` keeps the packages that the JupyterLite site requested, and
what they need. jupyterlite-xeus finds them in the prefix's history, which conda
writes and Pixi doesn't: without them, installing a package removes the others.
"""

import sys
import tomllib
from pathlib import Path

MARKER = "# update specs:"


def requested(manifest):
    pixi = tomllib.loads(manifest.read_text(encoding="utf-8"))
    dependencies = pixi["feature"]["wasm-host"]["dependencies"]
    return [
        name if version == "*" else f"{name}{version}"
        for name, version in dependencies.items()
    ]


def record(prefix, specs):
    history = prefix / "conda-meta" / "history"
    lines = history.read_text(encoding="utf-8").splitlines()
    lines = [line for line in lines if not line.startswith(MARKER)]
    lines.append(f"{MARKER} {specs}")
    history.write_text("\n".join(lines) + "\n", encoding="utf-8")


if __name__ == "__main__":
    record(Path(sys.argv[1]), requested(Path(__file__).parents[1] / "pixi.toml"))
