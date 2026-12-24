#!/usr/bin/env python3
"""Compare idle process CPU and concurrent HTTP sessions on Q35."""
import argparse
from contextlib import ExitStack, suppress
import gzip
from http.client import HTTPConnection
import json
import os
from pathlib import Path
import statistics
import subprocess
import sys
import tempfile

from node_linux_apps import App, LOCAL, forward_port, guest

CATALOG = ''.join(f'part-{i},{i * 11}\n' for i in range(256)).encode()


def response(client):
    reply = client.getresponse()
    body = reply.read()
    if reply.status != 200:
        raise RuntimeError(f'HTTP {reply.status}: {body[:100]!r}')
    return reply, body


def exercise(port, count):
    samples = []
    with ExitStack() as stack:
        clients = []
        for i in range(count):
            client = HTTPConnection(LOCAL, port, timeout=30)
            stack.callback(client.close)
            client.request('GET', '/session')
            if int(response(client)[1]) != i + 1:
                raise RuntimeError('unexpected session id')
            clients.append(client)
            if len(clients) == 24:
                client.request('GET', '/warmup')
                if int(response(client)[1]) != 24:
                    raise RuntimeError('lost clients during warm-up')
                for _ in range(5):
                    client.request('GET', '/idle')
                    sample = json.loads(response(client)[1])
                    print('idle', sample, flush=True)
                    if sample['clients'] != 24 or sample['elapsed'] < 2990000:
                        raise RuntimeError('invalid idle window')
                    samples.append(100 * (sample['user'] + sample['system']) / sample['elapsed'])
            if len(clients) % 16 == 0:
                print('sessions', len(clients), flush=True)
        # All requests outstanding before reading any responses. Keep each
        # session open and check its original identity, including the last fd.
        for client in clients:
            client.request('GET', '/catalog')
        for i, client in enumerate(clients):
            reply, body = response(client)
            if int(reply.getheader('X-Session')) != i + 1 or gzip.decompress(body) != CATALOG:
                raise RuntimeError(f'bad catalog for session {i + 1}')
        clients[0].request('GET', '/done')
        if int(response(clients[0])[1]) != count:
            raise RuntimeError('lost concurrent sessions')
    return statistics.median(samples)


def measure(args, root, label, iso, node, count, probe=None):
    disk = root / (label + '.exfat')
    image = [sys.executable, 'tools/mk_exfat_image.py', disk, f'node={node}', f'catalog.js={args.app}']
    if probe:
        image.append(f'events={probe}')
    subprocess.run(image, check=True)
    print(label, count, 'connections', flush=True)
    with guest(argparse.Namespace(**{**vars(args), 'iso': iso}), disk, memory='1024M',
               virtio_disk=True) as (serial, qmp):
        app = App(serial, 'catalog.js')
        try:
            cpu = exercise(forward_port(app, qmp, b'catalog ready'), count)
        except Exception:
            with suppress(RuntimeError):
                app.wait(timeout=2)
            raise
        app.finish(0, f'catalog closed {count}')
        if probe:
            App(serial, '', program='events').finish(0, 'events: ok')
    print(f'{label} verified {count} catalogs, median idle CPU {cpu:.5f}%', flush=True)
    return cpu


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('iso', 'node', 'app'):
        parser.add_argument('--' + name, type=Path, required=True)
    for name in ('baseline-node', 'baseline-iso', 'probe'):
        parser.add_argument('--' + name, type=Path)
    parser.add_argument('--qemu', default=os.environ.get('QEMU', 'qemu-system-x86_64'))
    parser.add_argument('--kvm', action='store_true')
    parser.add_argument('--connections', type=int, default=96)
    args = parser.parse_args()
    if bool(args.baseline_node) != bool(args.baseline_iso) or args.connections < 24:
        parser.error('provide both baseline files or neither and at least 24 connections')
    with tempfile.TemporaryDirectory(dir=args.node.parent) as tmp:
        root = Path(tmp)
        if args.baseline_node:
            before = measure(args, root, 'baseline', args.baseline_iso, args.baseline_node, 32)
        after = measure(args, root, 'current', args.iso, args.node, args.connections, args.probe)
        if args.baseline_node:
            if after >= before or args.connections <= 32:
                raise RuntimeError('expected lower idle CPU and more concurrent sessions')
            print(f'idle CPU reduction {100 * (1 - after / before):.1f}%')
    print('node-events: ok')


if __name__ == '__main__':
    main()
