#!/usr/bin/env python3
"""Run the shared host validator against format-one bundle fixtures."""
import json
import os
import resource
import signal
from pathlib import Path
import struct
import subprocess
import sys
import tempfile


def check(validator, bundle, succeeds):
    result = subprocess.run([validator, "inspect", str(bundle)], capture_output=True, text=True)
    assert (result.returncode == 0) == succeeds, (result.stdout, result.stderr)
    if succeeds:
        assert "Fixture (org.srvros.fixture) 1.2.3" in result.stdout


def check_install(validator, bundle, manifest_path, manifest, temporary):
    home = temporary / "home"
    home.mkdir()
    env = os.environ.copy()
    for name in ("XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_CACHE_HOME"):
        env.pop(name, None)
    env.update(HOME=str(home), SRVROS_DESKTOP_HOME=str(home),
               SRVROS_PROFILE_ID="12345678-1234-4567-89ab-123456789abc")

    def command(*args, succeeds=True):
        result = subprocess.run([validator, *map(str, args)], capture_output=True, text=True, env=env)
        assert (result.returncode == 0) == succeeds, (result.stdout, result.stderr)
        return result.stdout

    app = home / ".local/share/srvros/apps/org.srvros.fixture"
    command("install", bundle)
    active = app / "active"
    original = active.read_text()
    original_exe = Path(command("inspect", manifest["id"]).splitlines()[-1])
    assert original_exe.is_file() and os.access(original_exe, os.X_OK)
    manifest_path.write_text(json.dumps(manifest | {"version": "2.0"}))

    resources = bundle / "Contents/resources"
    resources.mkdir()
    (resources / "Letter").write_text("one")
    lower = resources / "letter"
    if not lower.exists():
        lower.write_text("two")
        command("install", bundle, succeeds=False)
        assert active.read_text() == original
        lower.unlink()

    (resources / "oversized").touch()
    with (resources / "oversized").open("wb") as stream:
        stream.truncate(32 * 1024 * 1024 + 1)
    command("install", bundle, succeeds=False)
    assert active.read_text() == original
    (resources / "oversized").unlink()

    # Limit only the installer process. The condition terminates a write after
    # the new directory exists without using up space on the host filesystem.
    interrupted = resources / "interrupted"
    interrupted.write_bytes(b"x" * 8192)

    def limit_file_size():
        resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
        resource.setrlimit(resource.RLIMIT_FSIZE, (4096, 4096))

    result = subprocess.run([validator, "install", bundle], env=env, capture_output=True,
                            preexec_fn=limit_file_size)
    assert result.returncode == -signal.SIGXFSZ, (result.stdout, result.stderr)
    assert active.read_text() == original and original_exe.is_file()
    interrupted.unlink()

    command("install", bundle)
    assert active.read_text() != original and original_exe.is_file()
    assert "Fixture (org.srvros.fixture) 2.0" in command("inspect", manifest["id"])
    active.write_text("../malformed.app\n")
    command("inspect", manifest["id"], succeeds=False)


def main():
    validator = sys.argv[1]
    with tempfile.TemporaryDirectory(prefix="srvapp-", dir="/tmp") as temp:
        temporary = Path(temp).resolve()
        bundle = temporary / "Relocated Fixture.app"
        contents = bundle / "Contents"
        executable = contents / "bin" / "fixture"
        executable.parent.mkdir(parents=True)
        manifest_path = contents / "manifest.json"
        manifest = dict(format=1, id="org.srvros.fixture", name="Fixture", version="1.2.3",
                        entry="bin/fixture", platform="x86_64-srvros", sdk=1)

        def write_manifest(**changes):
            manifest_path.write_text(json.dumps(manifest | changes), encoding="ascii")

        size = 64 + 56 + 1
        ident = b"\x7fELF\x02\x01\x01" + bytes(9)
        elf = struct.pack("<16sHHIQQQIHHHHHH", ident, 2, 62, 1, 0x400078,
                          64, 0, 0, 64, 56, 1, 0, 0, 0)
        elf += struct.pack("<IIQQQQQQ", 1, 5, 0, 0x400000, 0, size, size, 4096) + b"\xc3"
        executable.write_bytes(elf)
        write_manifest()
        check(validator, bundle, True)
        write_manifest(documents=["bmp", "txt", "7z"])
        check(validator, bundle, True)
        write_manifest(documents=[])
        check(validator, bundle, True)
        write_manifest()
        check_install(validator, bundle, manifest_path, manifest, temporary)

        for changes in (
            {"format": 2}, {"sdk": 2}, {"format": 1.0}, {"id": "UPPER.bad"},
            {"entry": "../bin/fixture"}, {"entry": "bin/../bin/fixture"},
            {"entry": "/bin/fixture"}, {"entry": "bin/missing"},
            {"entry": "bin\\fixture"}, {"platform": "arm64-srvros"},
            {"name": "Fixture\0suffix"}, {"icon": "resources/missing.png"},
            {"unknown": True},
            {"documents": "bmp"}, {"documents": ["BMP"]}, {"documents": [".bmp"]},
            {"documents": ["bmp", "bmp"]}, {"documents": ["one.two"]},
            {"documents": ["x" * 16]}, {"documents": [str(i) for i in range(9)]},
        ):
            write_manifest(**changes)
            check(validator, bundle, False)
        manifest_path.write_text(json.dumps(manifest)[:-1] + ', "id": "org.evil.app"}')
        check(validator, bundle, False)
        manifest_path.write_text(json.dumps(manifest) + '\n{"format":1}')
        check(validator, bundle, False)
        manifest_path.write_text(" " * 4097)
        check(validator, bundle, False)
        write_manifest()
        for index, value in ((18, 3), (64, 3), (68, 4)):
            damaged = bytearray(elf)
            damaged[index] = value
            executable.write_bytes(damaged)
            check(validator, bundle, False)
        executable.write_bytes(elf[:-1])
        check(validator, bundle, False)
        if hasattr(executable, "symlink_to"):
            outside = temporary / "outside"
            outside.write_bytes(elf)
            executable.unlink()
            try:
                executable.symlink_to(outside)
            except (OSError, NotImplementedError):
                pass
            else:
                check(validator, bundle, False)
    print("app-bundle: PASS manifest types, staged install, failed and interrupted replacement, version retention")


if __name__ == "__main__":
    main()
