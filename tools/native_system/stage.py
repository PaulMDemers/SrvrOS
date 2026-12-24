"""Stage sources and a build manifest for the guest Q35 desktop."""
from pathlib import Path
import argparse
import json
import shutil
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import check_system_ca
import system_pins
from mk_exfat_image import ca_refresh_service, system_update_service

parser = argparse.ArgumentParser()
parser.add_argument("--source-boot", action="store_true")
source_boot = parser.parse_args().source_boot

here = Path(__file__).resolve().parent
out = Path("build/selfhost/system-src" if source_boot else "build/native-system/src")
if out.exists():
    shutil.rmtree(out)
(out/"obj").mkdir(parents=True)
(out/"bin").mkdir()

# The bootstrap runtime reserves one TLS page. Append trace fields after
# its ABI-stable prefix, keeping the startup and libc offsets unchanged.
compat = Path("ports/srvros/tinycc/bootstrap/compat.h").read_text()
(out/"compat.h").write_text(compat.replace("unsigned long keys[256];", "unsigned long keys[256]; unsigned timing_lane;") +
                             "\n#define __builtin_nanf(x) ((float)__builtin_nan(x))\n")
shutil.copyfile(here/"expr.h", out/"expr.h")
commands = []
files = []
base = """arp diff expr mktemp patch sh svscan webd uname ls cat echo pwd make cp mkdir rm mv cmp env printf
basename chmod clear cut date dd df dirname du ed false find grep head host hostname
httpget id ifconfig install kill more netstat ping ps readlink realpath
route sed seq sleep sort stat tail tar tee touch tr true uniq uptime wc which
whoami write xargs yes posixutils srvapp""".split()
gui = "profile imageworker shotworker playwav deskd deskclient deskfs deskio desktools deskterm deskview deskhelp deskclock desksketch desknet deskfind deskprofiles srvpkg".split()


def stage(p):
    dest = out/p
    dest.parent.mkdir(parents=True, exist_ok=True)
    if p.suffix == ".c":
        text = p.read_text()
        if p == Path("userspace/init/init.c"):
            wrappers = "".join(
                f"long srv_syscall{i}(" + ", ".join(["long"]*(i+1)) +
                f");\n#define syscall{i} srv_syscall{i}\n" for i in range(5))
            text = text[:text.index("static long syscall0")] + wrappers + text[text.index("static size_t strlen"):]
            text = text.replace("static int system_main(void) {",
                                'static int system_main(void) {\n    write_text("init: guest-built system\\n");')
        if p.name in ("decode.c", "memory.c") and "max_align_t" in text:
            text = "typedef struct { long pad[2]; } __attribute__((aligned(16))) max_align_t;\n" + text
        if p.name == "text_runtime.c":
            start = text.index("static _Thread_local")
            end = text.index("void __posix_pthread_create_trace")
            text = text[:start] + """struct trace_tls {
    int role;
    uint64_t at;
    struct tool_phase_trace phase;
    uint64_t surface_at;
    struct tool_phase_trace surface_phase;
};
typedef char check_trace_tls[sizeof(struct trace_tls)+sizeof(struct boot_tls_block)<=4096 ? 1 : -1];
#define TRACE_TLS ((struct trace_tls *)(boot_tls()+1))
#define pthread_trace_role TRACE_TLS->role
#define pthread_trace_at TRACE_TLS->at
#define pthread_trace_phase TRACE_TLS->phase
""" + text[end:]
            text = text.replace("static _Thread_local uint64_t surface_trace_at;", "#define surface_trace_at TRACE_TLS->surface_at")
            text = text.replace("static _Thread_local struct tool_phase_trace surface_trace_phase;", "#define surface_trace_phase TRACE_TLS->surface_phase")
        if p.name in ("expr.c", "sh.c"):
            text = '#include "expr.h"\n' + text
        if p in (Path("userspace/srvpkg/review.c"), Path("userspace/srvpkg/browser.c")):
            text = text.replace("#include <stdatomic.h>", """typedef volatile int atomic_int;
#define atomic_store_explicit(p,x,o) __atomic_store_n(p,x,o)
#define atomic_load_explicit(p,o) __atomic_load_n(p,o)""")
        text = text.replace("_Alignas(struct desk_file_entry)", "_Alignas(_Alignof(struct desk_file_entry))")
        text = '#include "compat.h"\n' + text
        dest.write_text(text)
    elif p.name == "timing.h":
        dest.write_text(p.read_text().replace("static _Thread_local unsigned tool_timing_lane;",
                                             "#define tool_timing_lane (boot_tls()->timing_lane)"))
    else:
        shutil.copyfile(p, dest)
    return p.as_posix()


def copy_headers(root):
    for p in Path(root).rglob("*"):
        if p.suffix in (".h", ".inc") or p.name.startswith(("LICENSE", "LICENCE")):
            stage(p)


def sources(root):
    copy_headers(root)
    return [stage(p) for p in sorted(Path(root).glob("*.c"))]


def groups(name, paths, flags=""):
    parts = []
    for start in range(0, len(paths), 5):
        part = f"obj/{name}{start//5}.o"
        commands.append(f"{flags} -r -o {part} " + " ".join(paths[start:start+5]))
        parts.append(part)
    return parts


def package_tls():
    # Use the same verified SrvrPorts profile and translation units as
    # tools/srvpkg_tls.mk. Only the guest compiler produces the objects.
    tls = out/"mbedtls"
    subprocess.run([sys.executable, "ports/srvros/mbedtls/stage.py", tls], check=True)
    units = [line.split()[-1] for line in (tls/"build.sh").read_text().splitlines()
             if line.startswith("/devkit/sdk/bin/cc ")]
    if "library/srvr_platform.c" not in units:
        raise ValueError("missing Mbed TLS platform source")
    for p in tls.rglob("*"):
        if (p.is_file() and p.suffix != ".h" and p.name not in ("LICENSE", "build.sh")
                and p.relative_to(tls).as_posix() not in units):
            p.unlink()
    return groups("tls", ["mbedtls/"+unit for unit in units], "-Imbedtls/include -Imbedtls/library")


def system_trust():
    trust = Path("initramfs/etc/ssl")
    check_system_ca.check(trust)
    system_pins.stage(trust.parent, out/trust.parent)
    for rel in ("certs/ca-certificates.crt", "NOTICE", "MPL-2.0.txt"):
        stage(trust/rel)
    policy = trust/"ca-update.conf"
    if policy.exists():
        stage(policy)
    (out/"ca-refresh.svc").write_bytes(ca_refresh_service(policy.exists()))
    files.append(("ca-refresh.svc", "etc/services/ca-refresh.svc"))
    (out/"system-update.svc").write_bytes(system_update_service())
    files.append(("system-update.svc", "etc/services/system-update.svc"))


# Keep command-line tools free of the full graphical widget/font payload.
b = "../bootstrap/"
commands.append("-I../bootstrap -r -o obj/base.o " +
                " ".join(b+n for n in ["crt.o", *[f"libc{i}.o" for i in range(3, 9)],
                                        "lib/mem.c","lib/sys.c","lib/signal_runtime.c"]))
stage(Path("ports/upstream/stb/stb_image.h"))
copy_headers("userspace/wifihttpprobe")
copy_headers("ports/upstream/linenoise")
stage(Path("userspace/playwav/io_stress_volume.h"))
cjson = "ports/upstream/cjson"
copy_headers(cjson)
commands.append(f"-c -o obj/json.o {stage(Path(cjson)/'cJSON.c')}")
zlib = "ports/upstream/zlib"
for p in Path(zlib).glob("*.h"):
    stage(p)
stage(Path(zlib)/"LICENSE")
zparts = groups("z", [stage(Path(zlib)/(x+".c")) for x in
                      "adler32 crc32 inffast inflate inftrees zutil".split()])
for name in ["init"] + base + gui:
    root = Path("userspace")/name
    if not root.exists():
        root = Path("userspace/apps")/name
    paths = sources(root)
    flags = ""
    extra = []
    if name == "httpget":
        paths.append(stage(Path("userspace/wifihttpprobe/http_exact.c")))
    if name == "sh":
        flags = "-Iports/upstream/linenoise"
        paths.append(stage(Path("ports/srvros/linenoise.c")))
    if name in ("deskd", "deskprofiles", "profile"):
        flags = "-I"+cjson
        extra.append("obj/json.o")
    if name == "deskfind":
        paths.remove("userspace/apps/deskfind/worker.c")
        commands.append("-o bin/deskfind-worker userspace/apps/deskfind/worker.c")
        files.append(("bin/deskfind-worker", "bin/deskfind-worker"))
    if name == "srvpkg":
        # Use the kernel project's staged implementation, compiled again
        # for userspace with the application's copy of the package verifier.
        flags = "-I../kernel -Iuserspace/localauth/vendor -I../kernel/kernel/include -I"+zlib
        paths += [stage(root/"vendor/monocypher-ed25519.c"),stage(Path("userspace/localauth/vendor/monocypher.c")),
                  "../kernel/kernel/src/sha256.c"]
        copy_headers("userspace/localauth/vendor")
        extra += zparts
        if source_boot:
            system_trust()
            flags += " -DSRVPKG_TLS -Imbedtls/include"
            # Share the repository verifier and TLS client. Keep the GUI
            # and its entry point out of the background workers.
            frontend = ["userspace/srvpkg/main.c", "userspace/srvpkg/review.c", "userspace/srvpkg/browser.c"]
            extra += groups("repo", [p for p in paths if p not in frontend], flags)
            extra += package_tls()
            for program in ("ca-refresh", "system-update"):
                worker = stage(Path("userspace")/program/"main.c")
                commands.append(f"{flags} -o bin/{program} {worker} " + " ".join(extra))
                files.append((f"bin/{program}", f"bin/{program}"))
            paths = frontend
    if not paths:
        raise ValueError(name)
    if len(paths) > 1:
        paths = groups(name, paths, flags)
        flags = ""
    if name not in gui + ["srvapp", "clear", "sh"]:
        flags += " -nostdlib"
        extra.append("obj/base.o")
    commands.append(f"{flags} -o bin/{name} " + " ".join(paths+extra))
    if name != "init":
        files.append(("bin/"+name,"bin/"+name))
    for p in sorted((root/"bundle").glob("*.json")):
        app = json.loads(p.read_text())
        appname = {"desknet":"Network", "deskfind":"Find"}.get(name, app["name"])
        dst = f"apps/{appname}.app/Contents/"
        files += [(stage(p),dst+"manifest.json"),("bin/"+name,dst+app["entry"])]
        if name == "desksketch":
            files.append((stage(root/"bundle/welcome.txt"),dst+"resources/welcome.txt"))

for name in "[ cksum comm file hexdump join ln nice nohup od paste split strings stty sum sync test time timeout tty".split():
    files.append(("bin/posixutils","bin/"+name))

if source_boot:
    for header in ("esp.h", "usb.h"):
        shutil.copyfile(here/header, out/header)
    files.append(("../uefi/COPYING", "licenses/PicoEFI"))
    files.append(("../nasm/LICENSE", "licenses/NASM"))
else:
    for name in ("limine-bios-cd.bin", "limine-bios.sys", "LICENSE"):
        shutil.copyfile(Path("build/limine-binary")/name, out/name)
for name in ("README","etc/motd"):
    stage(Path("initramfs")/name)
for name in ("Makefile", "build.c", "mkiso.c", "volume.h", "limine.conf"):
    shutil.copyfile(here/name,out/name)
for p in sorted((here/"root").rglob("*")):
    if p.is_file():
        dst = p.relative_to(here/"root").as_posix()
        shutil.copyfile(p,out/p.name)
        files.append((p.name,dst))

sdk = Path("build/ports/tinycc/sdk")
for p in sorted((sdk/"include").rglob("*")):
    if p.is_file():
        rel = p.relative_to(sdk).as_posix()
        files.append(("../"+rel,"sdk/"+rel))
if source_boot:
    files += [("../bootstrap/livecc", "bin/" + cmd) for cmd in ("cc", "as", "ld")]
    files += [("../ar/livear", "bin/ar"), ("../ar/liveranlib", "bin/ranlib"),
              ("../gmake/gmake", "bin/gmake"), ("../gmake/COPYING", "licenses/GNU-Make"),
              ("../bootstrap/crt.o", "sdk/lib/crt.o"), ("../lib/libc.a", "sdk/lib/libc.a"),
              ("../lib/libsrvrui.a", "sdk/lib/libsrvrui.a")]
    files += [("../elftools/elftools", "bin/" + cmd)
              for cmd in ("nm", "size", "readelf", "strip", "objcopy")]
    files.append(("../elftools/objdump", "bin/objdump"))
else:
    files += [("../bootstrap/cc","bin/cc"), ("../bootstrap/runtime.o","sdk/bootstrap/runtime.o")]
files += [("../COPYING","sdk/COPYING"), ("LICENSE","licenses/Limine")]
for p in sorted(Path("assets/wallpapers").rglob("*.png")):
    files.append((stage(p), p.relative_to("assets").as_posix()))
files += [("../kernel/LICENSE-limine-protocol", "licenses/Limine-protocol"),
          ("../kernel/ports/upstream/uacpi/LICENSE", "licenses/uACPI"),
          ("userspace/localauth/vendor/LICENCE.md", "licenses/Monocypher"),
          ("ports/upstream/stb/stb_image.h", "licenses/stb_image.h"),
          (stage(Path("userspace/lib/assets/fonts/LICENSE-DejaVu.txt")), "licenses/DejaVu"),
          ("LICENSE-SrvrOS", "licenses/SrvrOS")]
shutil.copyfile("LICENSE",out/"LICENSE-SrvrOS")
for p in sorted(out.rglob("LICENSE")):
    if p != out/"LICENSE":
        files.append((p.relative_to(out).as_posix(), "licenses/"+p.parent.name))
if len({dst.upper() for _, dst in files}) != len(files):
    raise ValueError("duplicate destination")
for src, dst in files:
    if any(c.isspace() for c in src+dst) or len(src)+len(dst)+2 >= 512:
        raise ValueError(f"unsupported files entry {src} {dst}")
for command in commands:
    if len(command)+1 >= 1024 or len(command.split()) > 61:
        raise ValueError(f"command exceeds guest builder limits: {command}")
(out/"commands").write_text("".join(c.strip()+"\n" for c in commands))
(out/"files").write_text("".join(f"{src} {dst}\n" for src, dst in files))
