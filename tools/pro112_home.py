"""Local Home selection shared by Make, desktop staging and VM qualification."""
from pathlib import Path


def pro112_desktop_host(dmi=Path("/sys/class/dmi/id")):
    try:
        return ((dmi / "product_name").read_text().strip() == "MacBookPro11,2" and
                (dmi / "board_name").read_text().strip() == "Mac-3CBD00234E554E41")
    except OSError:
        return False


def wifi_enabled():
    # Installing this package is the opt-in. Never infer it from build/
    # or from a key left by an experimental boot.
    return (Path.home() / ".local/share/srvros/private/pro112-home").is_dir()


if __name__ == "__main__":
    print("wifi" if pro112_desktop_host() and wifi_enabled() else "offline")
