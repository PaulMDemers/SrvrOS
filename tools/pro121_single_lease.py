"""Fresh process per simulated Pro display lease, including retained failures."""
import re
import subprocess
import sys


def exercise(binary):
    def run(case, *args):
        p = subprocess.run([binary, case, *args], stdout=subprocess.PIPE, text=True, timeout=30)
        if p.returncode:
            raise RuntimeError(f'single-lease case {case} exited with {p.returncode}')
        return p.stdout.strip()

    cases = run('--cases').splitlines()
    if not cases or cases[0] != 'clean' or len(set(cases)) != len(cases):
        raise ValueError('invalid lease scenario list')
    report = run('clean')
    match = re.fullmatch(r'single lease PASS pages=4160 checks=(\d+) posts=2 restored=4000 '
                         r'fault_cases=(\d+) native=0', report)
    if not match or int(match[1]) < 400 or int(match[2]) != len(cases)-1:
        raise ValueError(f'incomplete round trip: {report}')
    if run('clean', '--routed') != report:
        raise ValueError('routed clean trace mismatch')
    print(report, flush=True)
    for case in cases[1:]:
        run(case)
    irq_cases = [case for case in cases if case.startswith('irq-')]
    if len(irq_cases) < 16:
        raise ValueError('missing IRQ cases')
    for case in irq_cases:
        run(case, '--routed')
    print(f'PASS {len(cases)-1} retained faults including {len(irq_cases)} IRQ cases in both modes', flush=True)
    for case in ('live-firmware', 'live-dma', 'live-psr'):
        if case not in cases or run(case, '--silent-provider') != (
                f'undetected {case} checks={match[1]} native=0'):
            raise ValueError(f'missing polling counterexample for {case}')
    print('Confirmed transient PSR activity and both silent writes escape snapshot detection', flush=True)
    for check in range(1, int(match[1])+1):
        run(str(check))
    print(f'PASS generation revoked separately at all {match[1]} checks', flush=True)


if __name__ == '__main__':
    exercise(sys.argv[1])
