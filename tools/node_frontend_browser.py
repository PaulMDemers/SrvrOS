"""Optional local Chromium check for Vite's reload and Vue and React hot updates."""
from contextlib import contextmanager
from http.client import HTTPConnection
import json
import re
import shutil
import subprocess
import time


def command(port, path, body=None):
    client = HTTPConnection('127.0.0.1', port, timeout=240)
    try:
        client.request('POST' if body is not None else 'DELETE', path,
                       json.dumps(body) if body is not None else None,
                       {'Content-Type': 'application/json'})
        response = client.getresponse()
        result = json.loads(response.read())['value']
        if response.status != 200:
            raise RuntimeError(f'WebDriver {path}: {result}')
        return result
    finally:
        client.close()


@contextmanager
def chromium_session(binary, *, low_memory=False, visible=False):
    driver = binary.with_name('chromedriver')
    if not driver.is_file():
        driver = shutil.which('chromedriver')
    if not driver:
        raise FileNotFoundError('Install chromedriver matching the selected Chromium')
    # ChromeDriver creates a temporary profile. Both the WebDriver endpoint
    # and QEMU's HTTP forward are local to the development machine.
    with subprocess.Popen([driver, '--port=0'], stdout=subprocess.PIPE, text=True) as proc:
        try:
            for line in proc.stdout:
                match = re.search(r'started successfully on port (\d+)', line)
                if match:
                    driver_port = int(match[1])
                    break
            else:
                raise RuntimeError('ChromeDriver failed to start')
            options = {'binary': str(binary.absolute()), 'args': [
                '--disable-background-networking', '--disable-gpu']}
            if not visible:
                options['args'].append('--headless')
            if low_memory:
                options['args'].extend(['--renderer-process-limit=1', '--disable-extensions'])
            session = command(driver_port, '/session', {
                'capabilities': {'alwaysMatch': {'goog:chromeOptions': options}}})
            path = '/session/' + session['sessionId']

            try:
                yield driver_port, path, session['capabilities']
            finally:
                command(driver_port, path)
        finally:
            proc.terminate()


@contextmanager
def browser(binary, port, vue, *, update=True, title=None, react=False,
            updated_title='Edited on SrvrOS', low_memory=False):
    with chromium_session(binary, low_memory=low_memory) as (driver_port, path, _):
        def evaluate(script):
            return command(driver_port, path + '/execute/sync', {'script': script, 'args': []})

        def heading(expected):
            deadline = time.monotonic() + 180
            while time.monotonic() < deadline:
                if evaluate("return document.querySelector('#app h1, #root h1')?.textContent") == expected:
                    print('Chromium rendered', expected, flush=True)
                    return
                time.sleep(0.5)
            raise RuntimeError(f'Missing heading {expected}: ' +
                               evaluate('return document.body.innerText.slice(0, 500)'))

        command(driver_port, path + '/url', {'url': f'http://127.0.0.1:{port}/'})
        heading(title or ('You did it!' if vue else 'Hello Vite!'))
        if not vue:
            # Let React flush state updates between events.
            button = "document.querySelector('#counter, #root button')"
            for count in (1, 2):
                evaluate(button + '.click()')
                deadline = time.monotonic() + 5
                while evaluate('return ' + button + '.textContent').lower() != f'count is {count}':
                    if time.monotonic() >= deadline:
                        raise RuntimeError('Counter did not handle clicks')
                    time.sleep(0.05)
            print('Chromium verified two counter clicks', flush=True)
        evaluate('window.beforeEdit = true')
        yield
        if not update:
            return
        heading(updated_title)
        if evaluate('return window.beforeEdit === true') != (vue or react):
            raise RuntimeError('Unexpected page lifetime after the edit')
        if react:
            if evaluate('return ' + button + '.textContent').lower() != 'count is 2':
                raise RuntimeError('React state lost during Fast Refresh')
            print('Chromium verified React Fast Refresh with retained state', flush=True)
        else:
            print('Chromium verified', 'Vue hot update' if vue else 'Vanilla reload', flush=True)
