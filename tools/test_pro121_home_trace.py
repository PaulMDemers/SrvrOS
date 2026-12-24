"""Round-trip the actual C fixture logs through the offline collector."""
import subprocess
import sys
from pro121_home_trace import decode


def main(exe):
    output = subprocess.check_output([exe, '--trace'], text=True)
    samples = output.split('pro121-home-scan: v2 active=')[1:]
    assert len(samples) == 7
    expected = [[], ['no_clock'], [], ['unpaired_clock'], ['pending'], ['other_writer']]
    for sample, faults in zip(samples, expected):
        result = decode(sample)
        assert result['charge']['charged_us'] == 10708
        assert result['retry']['reasons'] == faults
        assert result['retry']['elapsed_us'] == 10705 and result['retry']['excess_us'] == 1061
        assert ('loop_us' not in result['retry']) == bool(faults)
        assert len(result['incomplete']) == bool(faults)
    assert decode(samples[2])['events']['siblings'] == 2
    fallbacks = decode(samples[-1])['fallback']
    assert fallbacks['updates'] == 1 and fallbacks['rectangles'] == 5
    for name in ('height', 'area', 'both', 'full', 'long'):
        assert fallbacks['reasons'][name]['count'] == 1
    for bad in (samples[1] + samples[1], samples[1].replace('unknown_us=10705', 'unknown_us=0'),
                samples[2].replace('return_tid=11', 'return_tid=13'),
                samples[1].replace('kept=1', 'kept=0'),
                samples[-1].replace('kind=area', 'kind=both'),
                samples[-1].replace('size=4', 'size=3'), samples[0].replace('6273024', '12')):
        try:
            decode(bad)
        except ValueError:
            continue
        raise AssertionError('Accepted inconsistent trace')
    print('PASS Pro Home thread identity, partial trace, disposition and byte reconciliation')


if __name__ == '__main__':
    main(sys.argv[1])
