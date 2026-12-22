"""Fail closed to Ubuntu when a private, release-specific GRUB request cannot be consumed."""
import os
from pathlib import Path
import re
import subprocess
import tempfile

GRUB = Path('/boot/grub')
HOOK = '''if [ -f  ${config_directory}/custom.cfg ]; then
  source ${config_directory}/custom.cfg
elif [ -z "${config_directory}" -a -f  $prefix/custom.cfg ]; then
  source $prefix/custom.cfg
fi'''
NAME = 'srvros-air71.env'
MARKER = '# SrvrOS Air7,1 one-time selection '
KEY = 'srvros_air71'
# Each fixed-width name plus its separator or final newline uses 28 bytes.
# Retain the complete sorted baseline and a separate bounded hook.
MAX_SESSIONS = 256
BASELINE_BYTES = MAX_SESSIONS * 28
HOOK_BYTES = 48 * 1024


def validate_sessions(names):
    if (not 2 <= len(names) <= MAX_SESSIONS or names != sorted(set(names)) or
            any(not re.fullmatch(r'session-[0-9a-f]{16}-[0-9a-f]{2}', name) for name in names)):
        raise ValueError('expected a sorted, distinct USB session baseline')
    return names


def script(release, sessions):
    validate_sessions(sessions)
    # Count alone would accept a deleted old session and a new session. Require every old name.
    checks = '\n'.join(f'    if [ ! -d "($air71_usb)/srvros-work/Logs/{name}" ]; then set air71_same=no; fi'
                       for name in sessions)
    if not re.fullmatch('[0-9a-f]{16}', release):
        raise ValueError('invalid release')
    # Use the exact title so a subsequent replacement of srvros-current cannot inherit the request.
    return f'''{MARKER}{release}
# Baseline {' '.join(sessions)}
function air71_sessions {{
  if [ "$#" = "{len(sessions)}" ]; then
    set air71_same=yes
{checks}
  fi
}}
if [ "$default" = "0" -a -z "$boot_once" -a -z "$recordfail" -a -z "$initrdfail" ]; then
  set {KEY}=absent
  if load_env -f "$prefix/{NAME}" {KEY}; then
    if [ "${KEY}" = "armed-{release}" ]; then
      set {KEY}=used-{release}
      if save_env -f "$prefix/{NAME}" {KEY}; then
        set {KEY}=unverified
        if load_env -f "$prefix/{NAME}" {KEY}; then
          if [ "${KEY}" = "used-{release}" ]; then
            set default="0"
            set air71_same=no
            unset air71_usb
            insmod exfat
            insmod regexp
            if search --no-floppy --fs-uuid --set=air71_usb 6ADA-85BB; then
              if [ -f "($air71_usb)/srvros-work/.workspace" ]; then
                air71_sessions ($air71_usb)/srvros-work/Logs/session-*
              fi
            fi
            if [ "$air71_same" = "yes" ]; then
              set boot_once=true
              set default="SrvrOS (current, RAM filesystem) - {release}"
              echo "SrvrOS trial requested once"
            else
              echo "SrvrOS workspace changed or unavailable. Returning to Ubuntu."
            fi
            unset air71_usb
            unset air71_same
          fi
        fi
      fi
    fi
  fi
  unset {KEY}
fi
'''


def sync_dir():
    fd = os.open(GRUB, os.O_DIRECTORY | os.O_RDONLY)
    try:
        os.fsync(fd)
    finally:
        os.close(fd)


def managed():
    cfg = GRUB / 'custom.cfg'
    if not os.path.lexists(cfg):
        return None
    if cfg.is_symlink() or not cfg.is_file() or cfg.stat().st_size > HOOK_BYTES:
        raise ValueError('foreign GRUB custom.cfg')
    text = cfg.read_text()
    release = text.splitlines()[0].removeprefix(MARKER) if text else ''
    names = text.splitlines()[1].removeprefix('# Baseline ').split() if len(text.splitlines()) > 1 else []
    if text != script(release, names):
        raise ValueError('foreign GRUB custom.cfg')
    return release


def value(path):
    if path.is_symlink() or not path.is_file() or path.stat().st_size != 1024:
        raise ValueError('invalid private GRUB environment')
    return subprocess.check_output(['grub-editenv', path, 'list'], text=True, timeout=10)


def state(current):
    release = managed()
    ticket = GRUB / NAME
    if release is None and not os.path.lexists(ticket):
        return 'none'
    if release != current:
        raise ValueError('stale or incomplete GRUB request')
    data = value(ticket)
    for status in ('armed', 'used'):
        if data == f'{KEY}={status}-{release}\n':
            return status
    raise ValueError('unrecognized GRUB request')


def cancel():
    # Remove the hook first. Even a damaged ticket can then no longer select a trial.
    release = managed()
    ticket = GRUB / NAME
    if release:
        (GRUB / 'custom.cfg').unlink()
        sync_dir()
    if os.path.lexists(ticket):
        if not release and not re.fullmatch(f'{KEY}=(armed|used)-[a-f0-9]{{16}}\n', value(ticket)):
            raise ValueError('foreign private GRUB file')
        ticket.unlink()
        sync_dir()


def arm(release, cfg, sessions):
    text = script(release, sessions)
    if state(release) != 'none':
        raise ValueError('an existing request must be cleared first')
    if cfg.count(HOOK) != 1 or cfg.find(HOOK) > cfg.find('--id srvros-current'):
        raise ValueError('missing Ubuntu custom.cfg hook before SrvrOS')
    if cfg.count(f"menuentry 'SrvrOS (current, RAM filesystem) - {release}' --id srvros-current {{") != 1:
        raise ValueError('current title mismatch')
    with tempfile.TemporaryDirectory(dir=GRUB, prefix='.air71-') as folder:
        tmp = Path(folder)
        env = tmp / NAME
        hook = tmp / 'custom.cfg'
        hook.write_text(text)
        subprocess.run(['grub-script-check', hook], check=True, timeout=10)
        subprocess.run(['grub-editenv', env, 'create'], check=True, timeout=10)
        subprocess.run(['grub-editenv', env, 'set', f'{KEY}=armed-{release}'], check=True, timeout=10)
        if value(env) != f'{KEY}=armed-{release}\n':
            raise ValueError('bad GRUB request')
        for path in (env, hook):
            path.chmod(0o600)
            with path.open('rb') as fd:
                os.fsync(fd.fileno())
        # link() refuses to replace files. Publish the request before activating the hook.
        os.link(env, GRUB / NAME)
        try:
            sync_dir()
            os.link(hook, GRUB / 'custom.cfg')
        except BaseException:
            (GRUB / NAME).unlink()
            raise
        try:
            sync_dir()
            if state(release) != 'armed':
                raise ValueError('GRUB request readback failed')
        except BaseException:
            cancel()
            raise
