"""Stage a Node-only ISO with the SrvrOS virtio entropy driver enabled."""
import os
from pathlib import Path
import sys
import tempfile

from displayd_resolution_smoke import build_iso


def main(target, clean=False, multicast_router=False, dynamic=False):
    target.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=target.parent) as tmp:
        iso = build_iso(os.getcwd(), tmp, 1280, 800, os.environ.copy(),
                        cmdline="srvros.virtio=on" + (" srvros.exfat=clean" if clean else "") +
                        (" srvros.ip6-mroute=on" if multicast_router else "") +
                        (" srvros.mroute=dynamic srvros.eth1=10.42.7.15 srvros.dns1=10.42.7.53"
                         if dynamic else ""))
        os.replace(iso, target)


if __name__ == "__main__":
    main(Path(sys.argv[1]), "--clean" in sys.argv[2:], "--multicast-router" in sys.argv[2:],
         "--dynamic" in sys.argv[2:])
