#!/usr/bin/env python3
"""Qualify the bounded GNU sed profile in a private Q35 guest."""
import argparse
from hashlib import sha256
import json
import os
from pathlib import Path
import re
import shlex
import socket
import subprocess
import tempfile
import time

from desktop_foundation_smoke import QMP
from displayd_frame_smoke import choose_port, connect_serial, stop_process
from displayd_resolution_smoke import build_iso
from exfat_test_image import ExfatFixture
from pack_runtime_elf import runtime_elf
from patch_smoke import entries
from thread_smoke import has_fatal_exception


ROOT = Path(__file__).resolve().parents[1]
GUEST = "/fat/gsed-test"
SMALL = b"x: zebra\nremove: empty\nx: amber\nx: amber\n"
JOINT = b"x" * 65535 + b"\n" + b"x" * 47 + b"\n" + (b"x" * 23 + b"\n") * 8190
DATA = {
    "small": SMALL,
    "empty": b"",
    "eof": b"x\ny",
    "crlf": b"x\r\ny\r\n",
    "binary-high": b"\xffx\n\x80x",
    "max": JOINT,
    "spread": (b"x" * 31 + b"\n") * 8192,
    "bytes-over": JOINT + b"x",
    "records-over": b"\n" * 8193,
    "line-over": b"x" * 65536 + b"\n",
    "nul": b"x\nlate\0NUL\n",
    "commands": b"/^remove/d\ns/x:/animal:/g\n",
    "script-max": b"#" + b"x" * 1021 + b"\np",
    "script-over": b"#" + b"x" * 1022 + b"\np",
    "script-nul": b"p\n#\0\n",
    "commands-max": b"p\n" * 16,
    "commands-over": b"p\n" * 17,
}

# These commands stay within the profile and are compared with native 4.10.
CASES = {
    "bre": (["-n", r"s/^x: \(.*\)$/\1/p"], "small", False),
    "ere": (["-En", r"s/^x: (.*)$/\1/p"], "small", False),
    "bre-backref": (["-n", r"s/^\(.\): /[\1] /p"], "small", False),
    "ere-no-match": (["-nE", "s/(z+)$/<&>/p"], "small", False),
    "range": (["-n", "2,3p"], "small", False),
    "regex-range": (["-n", "/zebra/,/amber/p"], "small", False),
    "regex-blank": (["-n", "/[[:blank:]]/p"], "small", False),
    "commands": (["-e", "/^remove/d", "-e", "s/[ae]/_/g"], "small", False),
    "script-file": (["-f", "commands"], "small", False),
    "script-max": (["-nf", "script-max"], "eof", False),
    "commands-max": (["-nf", "commands-max"], "eof", False),
    "negate": (["-n", "/^x:/!p"], "small", False),
    "empty": (["s/^/new/"], "empty", True),
    "final-eof": (["-n", "$p"], "eof", False),
    "eof-substitute": (["s/y/Y/"], "eof", True),
    "crlf": (["s/x/X/g"], "crlf", False),
    "high": (["s/x/X/g"], "binary-high", False),
    "match-empty": (["s/a*/Z/g"], "eof", False),
    "zero-width": (["s/^/Q/g"], "small", False),
    "replacement-end": (["s/amber$/gold/"], "small", False),
    "finite-stdin": (["s/x:/item:/g", "-"], "small", True),
    "physical-limits": (["s/x/X/g"], "max", False),
}
REFUSALS = {
    "bytes-over": (["s/x/X/", "bytes-over"], 4),
    "records-over": (["p", "records-over"], 4),
    "line-over": (["d", "line-over"], 4),
    "nul": (["s/x/X/", "nul"], 4),
    "file-missing": (["p", "missing-data"], 2),
    "file-missing-script": (["-f", "missing-script", "small"], 4),
    "bad-regex": (["s/[x/y/", "small"], 1),
    "bad-option": (["-i", "s/x/X/", "small"], 1),
    "too-many-inputs": (["p", "small", "eof"], 1),
    "external-command": (["e true", "small"], 1),
    "sub-command": (["s/x/X/e", "small"], 1),
    "side-file": (["s/x/X/w /fat/gsed-test/forbidden", "small"], 1),
    "branch": (["b end", "small"], 1),
    "multiline": (["N", "small"], 1),
    "script-over": (["-f", "script-over", "small"], 1),
    "script-nul": (["-f", "script-nul", "small"], 1),
    "commands-over": (["-f", "commands-over", "small"], 1),
    "pattern-space": (["s/x/xxxxxxxx/g", "max"], 4),
}


def digest(data):
    return sha256(data).hexdigest()


def temporary_names(image):
    return {name for name, _ in image.entries(image.chain(image.root))
            if name.startswith("tmp-")}


def substitute_paths(arguments, directory):
    return [f"{directory}/{arg}" if arg in DATA or arg.startswith("missing-") else arg
            for arg in arguments]


def expected_results(reference, scratch):
    env = dict(os.environ, LC_ALL="C", LANG="C")
    version = subprocess.check_output([reference, "--version"], env=env)
    if not version.splitlines()[0].endswith(b" (GNU sed) 4.10"):
        raise ValueError("native reference must be GNU sed 4.10")
    for name, value in DATA.items():
        (scratch / name).write_bytes(value)
    cases = {}
    for name, (options, fixture, stdin) in CASES.items():
        arguments = substitute_paths(options, scratch)
        if not stdin:
            arguments.append(str(scratch / fixture))
        run = subprocess.run([reference, *arguments], input=DATA[fixture] if stdin else None,
                             capture_output=True, env=env, timeout=12)
        if run.returncode or run.stderr:
            raise RuntimeError(f"native {name}: {run.returncode} {run.stderr!r}")
        cases[name] = run.stdout
    with (scratch / "small").open("rb") as readonly:
        run = subprocess.run([reference, "p"], input=SMALL, stdout=readonly,
                             stderr=subprocess.PIPE, env=env, timeout=12)
    if run.returncode != 4:
        raise RuntimeError(f"native write error: {run.returncode}")
    for name in ("file-missing", "file-missing-script", "bad-regex"):
        arguments, status = REFUSALS[name]
        run = subprocess.run([reference, *substitute_paths(arguments, scratch)],
                             capture_output=True, env=env, timeout=12)
        if run.returncode != status or run.stdout or not run.stderr:
            raise RuntimeError(f"native {name}: {run.returncode}")
    return cases


def workflow():
    lines = ["#!/fat/bin/sh"]

    def capture(name, command):
        lines.append(f"{command} > {GUEST}/{name}.out 2> {GUEST}/{name}.err")
        lines.append(f"echo $? > {GUEST}/{name}.status")

    for name, (options, fixture, stdin) in CASES.items():
        arguments = substitute_paths(options, GUEST)
        if not stdin:
            arguments.append(f"{GUEST}/{fixture}")
        command = shlex.join(["gsed", *arguments])
        if stdin:
            command += f" < {GUEST}/{fixture}"
        capture("case-" + name, command)
    for name, (options, _) in REFUSALS.items():
        capture("fail-" + name, shlex.join(["gsed", *substitute_paths(options, GUEST)]))
    capture("output-cap", f"gsed 's/x/xxxxx/g' {GUEST}/spread")
    lines.extend([f"chmod 755 {GUEST}/diagnostic", f"chmod 755 {GUEST}/probe"])
    capture("probe", f"{GUEST}/probe")
    capture("heap", f"SRV_GSED_HEAP=1 {GUEST}/diagnostic 's/x/X/g' {GUEST}/max")
    capture("heap-refused", f"SRV_GSED_MAX_HEAP=0 {GUEST}/diagnostic p {GUEST}/small")
    capture("retry", f"gsed 's/x/X/g' {GUEST}/small")
    lines.append("echo GSED_WORKFLOW_DONE")
    return ("\n".join(lines) + "\n").encode()


def terminal_checks(qmp, wait, serial, evidence):
    serial.sendall(b"run /fat/bin/deskd --apps-trace\n")
    wait(b"desktools: starting role=text", 90)
    wait(b"deskd: commit", 90)
    qmp.mouse(-1600, -1000)
    qmp.mouse(890, 750)
    qmp.mouse(0, 0, 1)
    qmp.mouse(0, 0, 0)
    wait(b"deskterm: ready", 90)
    time.sleep(1)
    keys = {
        " ": "spc", "/": "slash", ".": "dot", "-": "minus", "\n": "ret",
        ">": "shift-dot", "?": "shift-slash", "$": "shift-4", "=": "equal",
        "_": "shift-minus", "'": "apostrophe",
    }

    def type_text(text):
        for char in text:
            key = keys.get(char, char.lower())
            qmp.key(key.removeprefix("shift-"), char.isupper() or key.startswith("shift-"))

    def status(name):
        type_text(f"echo $? > {name}.status\n")
        time.sleep(.6)

    def shot(name):
        qmp.call("screendump", {"filename": str(evidence / f"{name}.ppm")})

    type_text(f"cd {GUEST}\n")
    time.sleep(.6)
    status("terminal-cd")
    type_text("gsed 's/x/X/g' -\n")
    wait(b"/fat/bin/gsed entry=", 30)
    time.sleep(.5)
    type_text("x\n")
    qmp.call("human-monitor-command", {"command-line": "sendkey ctrl-c"})
    wait(b"process: exited status=130", 30)
    status("terminal-stdin")
    shot("01-stdin-interrupt")

    type_text(f"SRV_GSED_PAUSE=1 {GUEST}/diagnostic 's/x/X/g' max 2> terminal-progress\n")
    wait(f"{GUEST}/diagnostic entry=".encode(), 30)
    # The workflow already enables the diagnostic executable. The marker is
    # written from the active substitution after the replacement is appended.
    time.sleep(2)
    shot("02-substituting")
    qmp.call("human-monitor-command", {"command-line": "sendkey ctrl-c"})
    wait(b"process: exited status=130", 30)
    status("terminal-substitution")
    type_text("gsed 's/x/X/g' small > terminal.out\n")
    time.sleep(.8)
    status("terminal-retry")
    type_text("cat terminal.out\n")
    time.sleep(.5)
    shot("03-recovery")

    type_text("exit\n")
    wait(b"deskterm: shell exited status=0", 40)
    qmp.call("human-monitor-command", {"command-line": "sendkey ctrl-shift-w"})
    wait(b"deskterm: exited failure=0", 40)
    qmp.call("human-monitor-command", {"command-line": "sendkey f10"})
    time.sleep(.3)
    qmp.key("end")
    qmp.key("ret")
    wait(b"deskd: exited", 60)
    wait(b"srv> ", 30)


def run_guest(qemu, disk, evidence, temp, iso):
    port = choose_port(30001, 38000)
    qmp_socket = temp / "qmp"
    arguments = [
        qemu, "-M", "q35", "-smp", "1", "-m", "512M", "-cdrom", iso, "-boot", "d",
        "-drive", f"if=none,id=disk,file={disk},format=raw",
        "-device", "ich9-ahci,id=ahci", "-device", "ide-hd,drive=disk,bus=ahci.0",
        "-device", "qemu-xhci,id=xhci", "-device", "usb-kbd,bus=xhci.0",
        "-serial", f"tcp:127.0.0.1:{port},server=on,wait=off",
        "-qmp", f"unix:{qmp_socket},server=on,wait=off",
        "-display", "none", "-monitor", "none", "-no-reboot",
    ]
    output = bytearray()
    offset = 0
    qmp = None
    with (evidence / "qemu.log").open("wb") as log:
        vm = subprocess.Popen(arguments, stdout=log, stderr=log)
        try:
            with connect_serial(port, 25) as serial:
                serial.settimeout(.25)
                qmp = QMP(qmp_socket)

                def wait(marker, timeout):
                    nonlocal offset
                    start = time.monotonic()
                    while marker not in output[offset:]:
                        elapsed = time.monotonic() - start
                        if not offset:
                            qmp.boot_if_menu_stalled(output, elapsed)
                        if elapsed > timeout or vm.poll() is not None:
                            raise RuntimeError(f"serial marker missing: {marker!r}")
                        try:
                            data = serial.recv(16384)
                        except socket.timeout:
                            continue
                        if not data:
                            raise RuntimeError("serial disconnected")
                        output.extend(data)
                    offset = output.index(marker, offset) + len(marker)

                wait(b"srv> ", 120)
                serial.sendall(f"run /fat/bin/sh {GUEST}/workflow.sh\n".encode())
                wait(b"GSED_WORKFLOW_DONE", 360)
                wait(b"srv> ", 30)
                terminal_checks(qmp, wait, serial, evidence)
                serial.sendall(b"fsck /fat\n")
                wait(b"exfat-check:", 40)
                wait(b"srv> ", 40)
        except Exception:
            if qmp:
                try:
                    qmp.call("screendump", {"filename": str(evidence / "failure.ppm")})
                except Exception:
                    pass
            raise
        finally:
            if qmp:
                qmp.stream.close()
                qmp.sock.close()
            stop_process(vm)
            (evidence / "serial.log").write_bytes(output)
    if not re.search(rb"exfat-check: mounts=1 files=\d+ clusters=\d+ leaks=0 fat=0 errors=0 ok", output):
        raise RuntimeError("guest fsck failed")
    if has_fatal_exception(output.decode(errors="replace")):
        raise RuntimeError("guest fatal exception")


def inspect_guest(image, fixtures, cases, evidence):
    hashes = {}

    def read(name):
        data = image.read(f"gsed-test/{name}")
        hashes[name] = digest(data)
        return data

    def checked(name, status, expected=None):
        result = read(name + ".status")
        out = read(name + ".out")
        err = read(name + ".err")
        if result != f"{status}\n".encode() or (expected is not None and out != expected):
            raise RuntimeError(f"{name}: status={result!r}, stdout={out[:100]!r}, stderr={err[:300]!r}")
        return out, err

    for name, expected in cases.items():
        if checked("case-" + name, 0, expected)[1]:
            raise RuntimeError(f"{name}: unexpected stderr")
    for name, (_, status) in REFUSALS.items():
        if not checked("fail-" + name, status, b"")[1]:
            raise RuntimeError(f"{name}: missing diagnostic")
    stdout, stderr = checked("output-cap", 4)
    output_limit = 1024 * 1024
    if not output_limit - 156 <= len(stdout) <= output_limit or b"output exceeds 1048576 bytes" not in stderr:
        raise RuntimeError("output cap failed")
    stdout, _ = checked("probe", 0)
    if b"gsed-probe: readonly stdout status=4" not in stdout:
        raise RuntimeError("write-error probe failed")
    _, stderr = checked("heap", 0, cases["physical-limits"])
    heap = re.fullmatch(rb"GSED_HEAP=(\d+)\n", stderr)
    if not heap or not 0 < int(heap[1]) <= 16 * 1024 * 1024:
        raise RuntimeError(f"heap measurement: {stderr!r}")
    if b"GSED_HEAP_LIMIT" not in checked("heap-refused", 4, b"")[1]:
        raise RuntimeError("forced heap refusal was not observed")
    retry = SMALL.replace(b"x", b"X")
    checked("retry", 0, retry)
    for stage, status in (("cd", 0), ("stdin", 130), ("substitution", 130), ("retry", 0)):
        value = read(f"terminal-{stage}.status")
        if value != f"{status}\n".encode():
            raise RuntimeError(f"Terminal {stage}: {value!r}")
    if read("terminal.out") != retry:
        raise RuntimeError("Terminal retry output differs")
    if read("terminal-progress") != b"GSED_SUBSTITUTING\n":
        raise RuntimeError("Ctrl-C arrived before the substitution checkpoint")
    if "forbidden" in entries(image, "gsed-test"):
        raise RuntimeError("out-of-profile script created a file")
    for name, data in fixtures.items():
        if read(name) != data:
            raise RuntimeError(f"test fixture changed: {name}")
    (evidence / "guest-hashes.json").write_text(json.dumps(hashes, indent=2, sort_keys=True) + "\n")
    return int(heap[1])


def git(*args):
    return subprocess.check_output(["git", *args], cwd=ROOT, text=True).strip()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qemu", default=os.environ.get("QEMU", "qemu-system-x86_64"))
    parser.add_argument("--reference", type=Path, required=True)
    args = parser.parse_args()
    reference = args.reference.resolve(strict=True)
    build = ROOT / "build"
    base = build / "review" / "gsed"
    base.mkdir(parents=True, exist_ok=True)
    evidence = Path(tempfile.mkdtemp(prefix="proof-", dir=base))
    print("gsed evidence:", evidence, flush=True)
    receipt = {
        "status": "INCOMPLETE", "source": git("rev-parse", "HEAD"),
        "ports_pin": git("-C", "ports", "rev-parse", "HEAD"),
        "source_status": git("status", "--porcelain"),
        "reference_sha256": digest(reference.read_bytes()),
    }

    def save():
        (evidence / "receipt.json").write_text(json.dumps(receipt, indent=2, sort_keys=True) + "\n")

    save()
    try:
        with tempfile.TemporaryDirectory(prefix="gsed-") as td:
            temp = Path(td)
            cases = expected_results(reference, temp)
            artifacts = {
                "disk": build / "srvros.exfat", "initramfs": build / "initramfs.tar",
                "kernel": build / "kernel" / "srvros.elf", "binary": build / "userspace" / "gsed.elf",
                "diagnostic": build / "userspace" / "gsed-diagnostic.elf",
                "probe": build / "userspace" / "test_gsed_probe.elf",
            }
            receipt["artifacts"] = {key: digest(path.read_bytes()) for key, path in artifacts.items()}
            image = ExfatFixture(artifacts["disk"].read_bytes())
            initial_temporary_names = temporary_names(image)
            binary = artifacts["binary"].read_bytes()
            if b"SRV_GSED_PAUSE" in binary or b"GSED_HEAP_LIMIT" in binary:
                raise RuntimeError("production ELF contains diagnostic controls")
            if image.read("bin/gsed") != runtime_elf(binary):
                raise RuntimeError("staged gsed differs from the matched ELF")
            fixtures = dict(DATA, diagnostic=runtime_elf(artifacts["diagnostic"].read_bytes()),
                            probe=runtime_elf(artifacts["probe"].read_bytes()),
                            **{"workflow.sh": workflow()})
            image.add_directory_files("gsed-test", fixtures)
            disk = evidence / "disk.exfat"
            disk.write_bytes(image.data)
            del image
            iso = build_iso(str(ROOT), str(temp), 1280, 800, os.environ.copy())
            boot = temp / "iso_root_1280x800" / "boot"
            for name, path in (("kernel", "srvros.elf"), ("initramfs", "initramfs.tar")):
                if digest((boot / path).read_bytes()) != receipt["artifacts"][name]:
                    raise RuntimeError(f"{name} differs from the matched build")
            run_guest(args.qemu, disk, evidence, temp, iso)
            image = ExfatFixture(disk.read_bytes())
            if temporary_names(image) != initial_temporary_names:
                raise RuntimeError("temporary input snapshot remained after exit")
            heap = inspect_guest(image, fixtures, cases, evidence)
            receipt.update(status="PASS", mapped_heap_bytes=heap, native_cases=len(cases),
                           refusal_cases=len(REFUSALS), terminal_ctrl_c=[130, 130], fsck="clean")
            save()
    except Exception as error:
        receipt.update(status="FAIL", error=str(error))
        save()
        raise
    print("gsed smoke: PASS", evidence)


if __name__ == "__main__":
    main()
