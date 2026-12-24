#!/usr/bin/env python3
"""Run SrvrOS SDK and runtime probes in a disposable Q35 guest on Linux."""
import argparse
import os
import socket
import subprocess

from node_runtime_smoke import monitor_quote_arg, read_until, read_until_all_after_launch, run_status


# Require the monitor's matching PID/status and markers in this order.
CASES = [
    ("libcprobe", 0, ["libcprobe: heap blocks ok", "libcprobe: allocation bounds ok", "libcprobe: ok"]),
    ("cxxprobe", 0, ["cxxprobe: ok"]),
    ("cxxstlprobe", 0, ["cxxstlprobe: ok"]),
    ("cxxthreads", 0, ["cxxthreads: ok", "cxxthreads: main tls destructor",
                       "cxxthreads: static destructor"]),
    ("tlsfirst", 0, ["tls-first registered", "tls-first tls", "tls-first global"]),
    ("sdkprobe", 0, ["sdkprobe: lifetime ok", "sdkprobe: threading ok", "sdkprobe: ok"]),
    ("algorithmprobe", 0, ["browser-algorithm: ok"]),
    ("rttiprobe", 0, ["rttiprobe: ok"]),
    ("fsprobe /fat/tmp", 0, ["fsprobe: ok"]),
    ("cxxthreads exhaust", 134, ["cxxthreads: capacity=32; next construction must abort",
                                 "uncaught exception of type std::__1::system_error"]),
    ("rttiprobe badcast", 134, ["rttiprobe: badcast must abort",
                                "uncaught exception of type std::bad_cast"]),
    ("cxxthreads", 0, ["cxxthreads: ok", "cxxthreads: static destructor"]),
]


def v8_cases(version):
    def evaluate(script):
        return "v8probe -e " + monitor_quote_arg(script)

    checks = ["v8probe: 6 * 7 = 42", "v8probe: caught exception",
              "v8probe: promise resolved", "v8probe: typed array survived GC"]
    return [
        ("v8probe", 0, [version, "v8probe: isolate 1", *checks,
                        "v8probe: isolate 2", *checks, "v8probe: ok"]),
        (evaluate("1 +"), 1, ["v8probe: SyntaxError"]),
        (evaluate("throw new Error('guest')"), 1, ["v8probe: Error: guest"]),
        (evaluate("['srvr', 'os'].join('').toUpperCase()"), 0, ["SRVROS"]),
    ]


def node_cases():
    return [
        ("node --version", 0, ["v24.16.0"]),
        ('node -p "6 * 7"', 0, ["\n42\n"]),
        ('node -e "throw new Error(6 * 7)"', 1, ["Error: 42"]),
        ("node /fat/bin/node-smoke.js", 0,
         ["runtime srvros 13.6.233.17-node.49 1.52.1",
          "tick promise microtask immediate timer stat", "beforeExit 0", "exit 0"]),
        ("node /fat/bin/workers.js", 0,
         ["async filesystem ready", "worker ready 0", "worker ready 1",
          "worker ready 2", "worker ready 3", "workers passed"]),
    ]


def run_case(serial, command, status, markers, timeout=60):
    print(f"Testing {command}", flush=True)
    serial.sendall(f"run /fat/bin/{command}\n".encode())
    data = read_until_all_after_launch(serial, markers, timeout, wait_for_exit=True)
    start = data.find(b"run: entering")
    if start < 0:
        raise RuntimeError(f"launch failed: {data[-500:]!r}")
    output = data[start:]
    text = output.decode(errors="replace").replace("\r", "")
    print(text, flush=True)
    if run_status(output) != status or "unexpected success" in text.lower().replace("_", " "):
        raise RuntimeError(f"{command} expected status {status}")
    for marker in markers:
        _, found, text = text.partition(marker)
        if not found:
            raise RuntimeError(f"{command} missing or out of order: {marker}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--disk", required=True)
    parser.add_argument("--iso", required=True)
    parser.add_argument("--qemu", default=os.environ.get("QEMU", "qemu-system-x86_64"))
    parser.add_argument("--kvm", action="store_true")
    suite = parser.add_mutually_exclusive_group()
    suite.add_argument("--probe", nargs=2, metavar=("BINARY", "MARKER"),
                        help="Run a single SDK binary and require its marker and exit status 0")
    suite.add_argument("--v8-version", help="Run the standalone V8 cases with this engine version")
    suite.add_argument("--node", action="store_true", help="Run Node startup and event loop checks")
    args = parser.parse_args()
    cases = CASES
    if args.probe:
        cases = [(args.probe[0], 0, [args.probe[1]])]
    elif args.v8_version:
        cases = v8_cases(args.v8_version)
    elif args.node:
        cases = node_cases()
    # No listener or shared serial port. Snapshot writes vanish when QEMU exits.
    serial, guest = socket.socketpair()
    with serial, guest:
        cmd = [args.qemu, "-M", "q35", "-m", "768M", "-cdrom", args.iso, "-boot", "d",
               "-display", "none", "-monitor", "none", "-no-reboot",
               # libcprobe tests UDP readiness. Keep the guest network isolated.
               "-netdev", "user,id=n0,restrict=on", "-device", "e1000,netdev=n0",
               "-chardev", f"socket,id=console,fd={guest.fileno()}",
               "-serial", "chardev:console",
               "-drive", f"if=none,id=test,file={args.disk},format=raw,snapshot=on",
               "-device", "ich9-ahci,id=ahci", "-device", "ide-hd,drive=test,bus=ahci.0"]
        if args.kvm:
            cmd += ["-accel", "kvm", "-cpu", "host,-rdrand" if args.node else "host"]
        if args.node:
            cmd += ["-object", "rng-random,id=rng0,filename=/dev/urandom",
                    "-device", "virtio-rng-pci,rng=rng0,disable-legacy=on"]
        with subprocess.Popen(cmd, pass_fds=(guest.fileno(),)) as vm:
            guest.close()
            try:
                serial.settimeout(0.25)
                boot = read_until(serial, b"srv> ", 45)
                if b"srv> " not in boot:
                    raise RuntimeError(f"no guest prompt: {boot[-500:]!r}")
                for case in cases:
                    # Node parses its built-ins at startup without a Node snapshot.
                    run_case(serial, *case, timeout=180 if args.node else 60)
            finally:
                vm.terminate()
                try:
                    vm.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    vm.kill()
    print("node-runtime: ok" if args.node else "cxx-sdk: ok")


if __name__ == "__main__":
    main()
