"""Stage a Node-only ISO with the SrvrOS virtio entropy driver enabled."""
import os
from pathlib import Path
import sys
import tempfile

from displayd_resolution_smoke import build_iso


ROUTING = (" srvros.eth0=dhcp srvros.eth1=dhcp srvros.pim=ssm"
           " srvros.route4=198.51.0.0/16,10.42.7.2,20 srvros.route4=198.51.0.0/16,10.0.2.2,10"
           " srvros.route4=198.51.100.0/24,10.42.7.2,50 srvros.route6=2001:db8:7::/48,eth1,10")


SPARSE = (" srvros.eth1=10.42.7.15 srvros.dhcp6=eth0 srvros.dhcp6=eth1 srvros.pim=sm")
BOOTSTRAP = SPARSE + " srvros.crp=eth1"
DELEGATE = (" srvros.eth1=10.42.7.15 srvros.pd=eth0 srvros.pim=sm"
            " srvros.pd-subnet=7 srvros.pd-subnet=7 srvros.pd-subnet=255 srvros.pd-subnet=256"
            " srvros.bsr=eth0 srvros.crp=eth0")
REMOTE_RP = " srvros.rp4=198.51.100.44 srvros.rp6=2001:db8:7::44"
LOCAL_RP = " srvros.rp4=10.0.2.15 srvros.rp6=2001:db8:1::15"


def main(target, clean=False, multicast_router=False, dynamic=False, routing=False, sparse=False, rp=False,
         bootstrap=False, delegate=False):
    target.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=target.parent) as tmp:
        iso = build_iso(os.getcwd(), tmp, 1280, 800, os.environ.copy(),
                        cmdline="srvros.virtio=on" + (" srvros.exfat=clean" if clean else "") +
                        (" srvros.ip6-mroute=on" if multicast_router else "") +
                        (" srvros.mroute=dynamic srvros.eth1=10.42.7.15 srvros.dns1=10.42.7.53"
                         if dynamic else "") + (ROUTING if routing else "") +
                        (SPARSE + (LOCAL_RP if rp else REMOTE_RP) if sparse or rp else "") +
                        (BOOTSTRAP if bootstrap else DELEGATE if delegate else ""))
        os.replace(iso, target)


if __name__ == "__main__":
    main(Path(sys.argv[1]), "--clean" in sys.argv[2:], "--multicast-router" in sys.argv[2:],
         "--dynamic" in sys.argv[2:], "--routing" in sys.argv[2:],
         "--sparse" in sys.argv[2:], "--rp" in sys.argv[2:],
         "--bootstrap" in sys.argv[2:], "--delegate" in sys.argv[2:])
