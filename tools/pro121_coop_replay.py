"""Replay old launches through the bounded C worker using synthetic yield costs."""
from pathlib import Path
import json
import subprocess
import sys
import tempfile

from pro121_coop import END, TIMED_END, measure


def replay(text):
    previous = measure(text)
    if previous['yield_cap'] != 32 or previous['controls']:
        raise ValueError('expected native 32-yield baseline')
    logs = text.splitlines()
    launches = [list(map(int, line.split()[1:])) for line in logs if line.startswith('pro121-glide: ')]
    requests = [list(map(int, line.split()[1:])) for line in logs if line.startswith('pro121-coop: ')]
    trials = {}
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp)/'worker'
        subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror',
                        Path(__file__).with_name('test_pro121_coop.c'),'-o',exe],check=True)
        for cost in (0, 2, 3, 4, 5, 10, 1500, 3000):
            cases = []
            for i, due, entered, _, _, start, pos, end, *_ in requests:
                query, origin, returned = launches[i][6:9]
                if pos < 0 or not 0 <= end-start <= 50:
                    raise ValueError('requires actual valid scanline samples')
                cases.append(f'{i} {query} {returned} {origin} {due-query} {entered} {end-start} {cost}')
            output = subprocess.run([exe, 'replay'], text=True, input='\n'.join(cases)+'\n',
                                    capture_output=True, timeout=5, check=True)
            rows = iter(output.stdout.splitlines())
            replayed = '\n'.join(next(rows) if s.startswith('pro121-coop: ') else s for s in logs)
            if next(rows, None) is not None:
                raise ValueError('extra observations')
            scored = measure(replayed.replace(END, TIMED_END))
            trials[cost] = {key:scored[key] for key in ('requests','fits','followups','exhausted','late','yields')}
    return dict(simulated=True, nominal_scan=True, fixed_entry=True, live_allowed=False,
                constant_yield_us=trials)


if __name__ == '__main__':
    print(json.dumps(replay(Path(sys.argv[1]).read_text()),indent=2))
