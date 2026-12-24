"""Shared checks for the Ubuntu one-shot return path."""
import re
import shlex


def check_ubuntu_default(defaults, config):
    """Deliberately require the host's existing, simple Ubuntu default."""
    settings = {}
    for line in defaults.splitlines():
        words = shlex.split(line, comments=True)
        if len(words) == 1 and '=' in words[0]:
            key, value = words[0].split('=', 1)
            settings[key] = value
    if settings.get('GRUB_DEFAULT') != '0' or settings.get('GRUB_SAVEDEFAULT', 'false') != 'false':
        raise RuntimeError('Automatic return requires GRUB_DEFAULT=0 and no saved-default mode; settings were not changed')
    first = re.search(r"^(menuentry|submenu)\s+(['\"])(.*?)\2", config, re.M)
    if not first or first[1] != "menuentry" or not first[3].lower().startswith('ubuntu'):
        raise RuntimeError('The first GRUB entry is not Ubuntu; refusing to arm a reboot loop')
    selections = re.findall(r'^\s*set\s+default=(.+)$', config, re.M)
    if not selections or any(shlex.split(value) not in (["0"], ["${next_entry}"]) for value in selections):
        raise RuntimeError('Generated GRUB configuration has an unexpected default selection')
