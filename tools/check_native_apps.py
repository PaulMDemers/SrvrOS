"""Verify that the default bundles and direct launch paths use the same apps."""
import json
from pathlib import Path
import sys

from generated_exfat import GeneratedExfat


APPS = Path(__file__).resolve().parents[1] / "userspace/apps"


def check_native_apps(live):
    names = set()
    for source in sorted(APPS.glob("*/bundle/*.json")):
        app = json.loads(source.read_bytes())
        name = app["id"].removeprefix("srvros.").capitalize()
        root = f"apps/{name}.app/Contents/"
        if name in names or json.loads(live.read(root + "manifest.json")) != app:
            raise RuntimeError("wrong or duplicate manifest for " + name)
        names.add(name)
        entry = live.read(root + app["entry"])
        program = source.parents[1].name
        if not entry.startswith(b"\x7fELF\x02\x01") or entry != live.read("bin/" + program):
            raise RuntimeError("bundle and direct launch disagree for " + name)
    expected = set("Calculator Clock Files Find Help Network Preview Profiles "
                   "Settings Sketch System Terminal Text".split())
    if expected - names:
        raise RuntimeError(f"missing native applications {sorted(expected - names)}")
    welcome = live.read("apps/Sketch.app/Contents/resources/welcome.txt")
    if welcome != (APPS / "desksketch/bundle/welcome.txt").read_bytes():
        raise RuntimeError("wrong Sketch toolbar guide")
    print(f"Verified {len(names)} native applications, bundle entries and Sketch guide", flush=True)


if __name__ == "__main__":
    check_native_apps(GeneratedExfat(Path(sys.argv[1]).read_bytes()))
