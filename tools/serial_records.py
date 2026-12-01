"""Match serial diagnostics only after their final line terminator arrives."""

if not __debug__:
    raise RuntimeError('evidence validation requires Python assertions; disable optimization')

import re


def complete_lines(data):
    return data[:data.rfind(b'\n')+1]


def search_complete(pattern, data):
    # A read can end after the first digit of a counter. Regex \d+ alone would
    # accept that prefix and turn e.g. 207000 us into a spurious 2 us failure.
    # Multi-line records also wait for the terminator of the final line.
    return re.search(pattern, complete_lines(data))


COMPOSITOR_TRACE=rb'(?:deskd: |desktop-launch: )[^\n]*\n'
APP_STARTUP_TRACE=rb'(?:app-timing: |app-phase-sched: |desktools: (?:starting|window-request) role=)[^\n]*\n'


def desktop_progress_end(data, marker, start=0, *, app_startup=False):
    """Wait-position helper, not a completion-proof parser.

    Preserve marker bytes while allowing complete compositor trace lines
    between application bytes. Bundle startup checks can also opt in to
    known app diagnostics between bytes. Keep raw evidence and validate
    saved files and records separately.
    """
    if not marker:
        raise ValueError('empty progress marker')
    at=data.find(marker,start)
    if at>=0:
        return at+len(marker)
    compositor = marker.startswith((b'deskd:', b'desktop-launch:'))
    if compositor and not app_startup:
        return None
    traces = APP_STARTUP_TRACE if compositor else COMPOSITOR_TRACE
    if app_startup and not compositor:
        traces += b'|' + APP_STARTUP_TRACE
    pattern=(b'(?:'+traces+b')*').join(re.escape(bytes([value])) for value in marker)
    found=re.search(pattern,data[start:])
    return start+found.end() if found else None
