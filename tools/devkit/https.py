"""Build a fresh source volume for the Git Smart HTTPS profile."""
import argparse
from pathlib import Path
import shutil
import ssl
import tempfile

try:
    from .stage import HERE, PORTS, ROOT, command, compiler, initialize_metadata
except ImportError:
    from stage import HERE, PORTS, ROOT, command, compiler, initialize_metadata


def sources(output, bundle, libs_only=False, checkout=None):
    if output.exists() or output.is_symlink():
        raise FileExistsError(output)
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output.parent) as tmp:
        sdk = Path(tmp).resolve()/"sdk"
        sdk.mkdir()
        compiler(sdk)
        # Only copy public trust anchors. Do not import a user's Git config,
        # credential store, proxy settings, or local signing keys.
        anchors = bundle.read_bytes()
        if b"PRIVATE KEY" in anchors or b"BEGIN CERTIFICATE" not in anchors:
            raise ValueError("expected a PEM certificate bundle")
        ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT).load_verify_locations(cadata=anchors.decode('ascii'))
        (sdk/"certs.pem").write_bytes(anchors)
        for port in ("mbedtls", "curl"):
            command(PORTS/port/"stage.py", sdk/port)
        recipe = (HERE/"https-build.sh").read_text()
        if libs_only:
            recipe = recipe.split("cd ../git\n")[0]
        else:
            command(PORTS/"git/stage.py", sdk/"git", "--https")
            script = sdk/"git/build.sh"
            script.write_text(script.read_text().replace("/build/sdk/bootstrap/workcc", "/devkit/sdk/bin/cc")
                              .replace("/build/sdk/ar/ar", "/fat/bin/ar"))
        if checkout:
            checkout(sdk)
        (sdk/"build.sh").write_text(recipe)
        shutil.copyfile(HERE/"env.sh", sdk/"env.sh")
        for path in sdk.rglob("*"):
            if path.is_file() and (path.suffix.lower() in {".a", ".so", ".o", ".elf", ".pyc"}
                                   or path.read_bytes()[:4] == b"\x7fELF"):
                raise ValueError("unexpected build product " + str(path))
        image = sdk.parent/"sources.exfat"
        command(ROOT/"tools/mk_exfat_image.py", image, "--work-disk", "--sdk="+str(sdk))
        initialize_metadata(image)
        output.hardlink_to(image)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--ca", type=Path, default=Path("/etc/ssl/certs/ca-certificates.crt"))
    parser.add_argument("--libs-only", action="store_true")
    args = parser.parse_args()
    sources(args.output, args.ca, args.libs_only)
