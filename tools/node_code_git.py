"""Cross-build the pinned native Git client with the matched TinyCC SDK."""
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def build_git(output):
    ports = Path('ports/srvros').resolve()
    tiny = Path('build/ports/tinycc').resolve()
    tcc = tiny / 'tcc-0.9.27'
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output.parent) as work:
        root = Path(work).resolve()
        sdk = root / 'sdk'
        cc = root / 'workcc'
        ar = root / 'ar/ar'

        def run(*args, cwd=root):
            subprocess.run(args, cwd=cwd, check=True)

        # Mirror the host cross-link in ports/srvros/git/test_host.py.
        shutil.copytree(tiny / 'sdk/include', sdk / 'include')
        run('cc', '-I', tcc, f'-DSDK="{sdk}"', ports / 'tinycc/cc.c',
            tcc / 'libtcc.c', '-lm', '-o', cc)
        run(cc, '-r', '-o', sdk / 'runtime.o', tiny / 'sdk/runtime.o', tcc / 'lib/libtcc1.c')
        run(sys.executable, ports / 'ar/stage.py', root / 'ar')
        run('cc', '-o', ar, root / 'ar/ar.c')
        commands = {'$cc': cc, '$ar': ar, '/devkit/sdk/bin/cc': cc, '/fat/bin/ar': ar}
        for name in ('mbedtls', 'curl', 'git'):
            dest = root / name
            if name == 'git':
                # Divergent merges invoke git stash create to protect local edits.
                sys.path.insert(0, str(ports / 'git'))
                import stage
                stage.COMMANDS = [*stage.COMMANDS, 'stash', 'revert', 'rebase']
                stage.stage(dest, https=True)
                # Limit create-only publication to the editor's generated client.
                run('patch', '-p0', '-i', Path('userspace/code/publish.patch').resolve(), cwd=dest)
                # cherry-pick shares its translation unit with revert.
                from modern import replace
                replace(dest / 'git.c', '{ "revert", cmd_revert,',
                        '{ "cherry-pick", cmd_cherry_pick, RUN_SETUP | NEED_WORK_TREE },\n'
                        '\t{ "revert", cmd_revert,')
            else:
                run(sys.executable, ports / name / 'stage.py', dest)
            for line in (dest / 'build.sh').read_text().splitlines():
                words = line.split()
                if words and words[0] in commands:
                    run(commands[words[0]], *words[1:], cwd=dest)
        with output.with_suffix('.licenses').open('wb') as notices:
            for path in ('git/COPYING', 'git/sha1dc/LICENSE.txt', 'git/zlib/LICENSE',
                         'curl/COPYING', 'mbedtls/LICENSE'):
                notices.write(f'\n--- {path} ---\n'.encode())
                notices.write((root / path).read_bytes())
        (root / 'git/git').replace(output)


if __name__ == '__main__':
    build_git(Path(sys.argv[1]))
