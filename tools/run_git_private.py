"""Boot the HTTPS development disk with a temporary GitHub token in RAM."""
import argparse
from getpass import getpass, GetPassWarning
import re
import resource
import subprocess
import warnings

from devkit.git_credentials import credential_device, record
from devkit.stage import ROOT


def launch():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("repo", help="OWNER/REPOSITORY without .git")
    parser.add_argument("username", help="GitHub login")
    parser.add_argument("--volume", default=".local/devkit/github.exfat")
    parser.add_argument("--kvm", action="store_true")
    args = parser.parse_args()
    if (not re.fullmatch(r"[A-Za-z0-9-]+/[A-Za-z0-9_.-]+", args.repo)
            or args.repo.endswith(".git") or not re.fullmatch(r"[A-Za-z0-9-]+", args.username)):
        parser.error("expected OWNER/REPOSITORY and a GitHub username")
    # Do not allow arbitrary Make expansions from the volume argument.
    if not re.fullmatch(r"[A-Za-z0-9_./-]+", args.volume) or not (ROOT/args.volume).is_file():
        parser.error("expected a path to a prepared HTTPS developer disk")
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    url = f"https://github.com/{args.repo}.git"
    warnings.simplefilter("error", GetPassWarning)
    data = record(url, args.username, getpass(f"Fine-grained token for {url} (hidden) "))
    with credential_device(data) as device:
        print("At the monitor mount exfat virtio0 /devkit and mount exfat virtio1 /auth.")
        print("In Terminal export SRVR_GIT_CREDENTIAL_FILE=/auth/sdk/remote")
        subprocess.run(["tools/host-env.sh", "make", "run-devkit-https",
                        "HTTPS_VOLUME="+args.volume, "HTTPS_AUTH_DEVICE="+" ".join(device),
                        "SELFHOST_KVM="+str(int(args.kvm))], cwd=ROOT, check=True)


if __name__ == "__main__":
    launch()
