"""Check fault identities, epoch consumption and pending edge delivery."""
import json
from pathlib import Path
import sys

from pro121_deadline_result import parse as deliveries


def parse(text):
    rows = text.splitlines()
    epoch, last, edges = 2, 0, 0
    # PAST, PM_LATE, three MISSED, DISABLED, and two successful arms.
    for i, expected in enumerate((3, 9, 8, 8, 8, 7, 0, 0), 1):
        if len(rows) <= 3 or not rows[3].startswith('recover '):
            raise ValueError('missing recovery')
        n, start, stop, issued, reason, pending, token, due, irq, stale = map(
            int, rows.pop(3).split()[1:])
        if (n != i or reason != expected or issued != epoch + (i != 1)
                or token != issued + 1 or pending != (i in (5, 8)) or stale != pending
                or not last <= start <= stop <= due - 4000 < due <= irq
                or (i in (1, 2, 3, 4, 5, 8) and stop - start < 2500)
                or (i == 7 and stop - start >= 1500)):
            raise ValueError(f'invalid recovery {i}')
        epoch, last = token, irq
        edges += stale
    result = deliveries('\n'.join(rows), first_generation=epoch+1, earliest=last)
    result.update(recovered=8, stale_edges=edges)
    return result


if __name__ == '__main__':
    print(json.dumps(parse(Path(sys.argv[1]).read_text()), indent=2))
