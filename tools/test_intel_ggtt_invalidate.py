"""Actual System Agent protocol: faults, endpoint policies and real compiled controls."""
import os
from pathlib import Path
import resource
import subprocess
import sys
import tempfile
import unittest

from fixture_compile import recipe

ROOT = Path(__file__).resolve().parents[1]
CORE = 'kernel/diagnostics/intel_ggtt_invalidate.c'
TARGETS = ('build/tests/intel-ggtt-invalidate', 'build/tests/intel-ggtt-invalidate-policy')


def execute(binary, env=None):
    def no_core():
        resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    return subprocess.run([str(binary)], capture_output=True, text=True, timeout=60,
                          env=env, preexec_fn=no_core)


class Invalidation(unittest.TestCase):
    def test_actual_protocol_and_both_policy_boundaries(self):
        for target, budget in zip(TARGETS, (100000, 150000)):
            with self.subTest(target=target):
                result = execute(ROOT / target)
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertIn('PASS cases=1248 events=18 clocks=11', result.stdout)
                self.assertIn(f'prepare_us={budget}', result.stdout)
                self.assertIn('synthetic only, no native provider or GPU grant', result.stdout)

    def test_fatal_sanitizers_under_both_policies(self):
        with tempfile.TemporaryDirectory(prefix='ggtt-invalidate-san-') as folder:
            for index, target in enumerate(TARGETS):
                compiler, flags, sources = recipe(target)
                binary = Path(folder) / str(index)
                subprocess.run([compiler, *flags, '-O1', '-g', '-fsanitize=address,undefined',
                    '-fno-sanitize-recover=all', '-fno-omit-frame-pointer', *sources,
                    '-o', str(binary)], cwd=ROOT, check=True, timeout=120)
                leaks = '0' if sys.platform == 'darwin' else '1'
                result = execute(binary, dict(os.environ,
                    ASAN_OPTIONS=f'detect_leaks={leaks}:abort_on_error=1',
                    UBSAN_OPTIONS='halt_on_error=1:print_stacktrace=1'))
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertIn('PASS cases=1248', result.stdout)

    def test_compiled_weakening_controls_are_detected(self):
        text = (ROOT / CORE).read_text()
        mutations = {
            'wrong-register': [('INTEL_GGTT_INVALIDATE_REGISTER,', '(INTEL_GGTT_INVALIDATE_REGISTER+4),')],
            'wrong-write-value': [('INTEL_GGTT_INVALIDATE_REGISTER,1)', 'INTEL_GGTT_INVALIDATE_REGISTER,0)')],
            'zero-without-write': [('enum intel_gt_write w=r->io.write(', 'enum intel_gt_write w=r->io.write?GT_WRITE_DONE:r->io.write(')],
            'missing-posting-read': [('if(!read_word(r,&r->p.posted))', 'if((++r->p.reads,false))')],
            'uncertain-is-issued': [('w==GT_WRITE_DONE', 'w!=GT_WRITE_NONE'), ('w!=GT_WRITE_DONE', 'w==GT_WRITE_NONE')],
            'lost-registration': [('r->source->consumer==r', '(r->source->consumer==r || true)')],
            'changed-mmio-resource': [('a->mmio==b->mmio', '(a->mmio==b->mmio || true)')],
            'changed-original-root': [('a->root==b->root', '(a->root==b->root || true)')],
            'changed-generation': [('a->epoch==b->epoch', '(a->epoch==b->epoch || true)')],
            'reserved-reads': [('return !value?true:fail(r,GGTT_INVALIDATE_PROFILE);', 'return true;'),
                               ('r->p.initial || r->p.posted ||', '')],
            'progress-read-count': [('a->reads==b->reads', '(a->reads==b->reads || true)'),
                                    ('r->p.reads!=2 ||', '')],
            'frozen-clock': [('if(r->p.last<=r->p.begin)', 'if(false)')],
        }
        for clock in ('PREPARE', 'GT', 'HDA', 'OUTER'):
            name = 'INTEL_GGTT_INVALIDATE_' + clock + '_US'
            mutations['extended-' + clock.lower()] = [('>' + name, '>(' + name + '+1)')]
        compiler, flags, sources = recipe(TARGETS[0])
        with tempfile.TemporaryDirectory(prefix='ggtt-invalidate-controls-') as folder:
            for name, edits in mutations.items():
                with self.subTest(name=name):
                    mutated = text
                    for old, new in edits:
                        self.assertIn(old, mutated)
                        mutated = mutated.replace(old, new)
                    path = Path(folder) / (name + '.c')
                    path.write_text(mutated)
                    binary = Path(folder) / name
                    units = [str(path) if unit == CORE else unit for unit in sources]
                    subprocess.run([compiler, *flags, *units, '-o', str(binary)],
                                   cwd=ROOT, check=True, timeout=120)
                    result = execute(binary)
                    self.assertNotEqual(result.returncode, 0, 'Undetected weakening: ' + name)

    def test_air71_translation_objects_match_parent_clocks(self):
        # Host adapters compile the sources together, hiding mismatched native objects.
        image = 'build/intel-gt-air71-scanout/'
        plan = subprocess.check_output(['make', '-Bn', '--', image + 'srvros.elf'],
                                       cwd=ROOT, text=True, timeout=120).splitlines()
        link, = [line.split() for line in plan if line.endswith('-o ' + image + 'srvros.elf')]
        self.assertNotIn('build/kernel/src/memory/vmm.c.o', link)
        self.assertEqual(link.count(image + 'vmm.o'), 1)
        vmm, = [line.split() for line in plan if line.endswith('-o ' + image + 'vmm.o')]
        self.assertIn('-DSRVROS_AIR71_SCANOUT', vmm)
        self.assertNotIn('build/intel-hda-owner/owner.o', link)
        self.assertNotIn('build/intel-gt-seconds/hda-owner.o', link)
        for obj in ('vtd.o', 'ggtt.o', 'hda-owner.o'):
            self.assertEqual(link.count(image + obj), 1)
            self.assertNotIn('build/intel-gt-memory/' + obj, link)
            command, = [line.split() for line in plan if line.endswith('-o ' + image + obj)]
            self.assertIn('-DSRVROS_INTEL_GT_SECONDS', command)
            self.assertIn('-DSRVROS_AIR71_SCANOUT', command)
            if obj == 'hda-owner.o':
                self.assertIn('-DSRVROS_AIR71_HDA_OWNER', command)
            self.assertNotIn('-DSRVROS_INTEL_GT_PRACTICAL', command)

    def test_bounded_driver_callers_and_image_isolation(self):
        lines = [line for line in (ROOT / 'Makefile').read_text().splitlines() if CORE in line]
        self.assertTrue(lines)
        # Match only the named host adapters. The order in the shared
        # Make rule carries no device authority.
        adapters = {'build/tests/intel-gt-' + name + '-adapter$(HOST_EXE)' for name in (
            'page', 'primary', 'aux', 'flush', 'seed', 'early', 'air71-scanout',
            'scanout', 'ring-check', 'entry-check', 'wake-check', 'wake-check-vcs1',
            'wake-check-vcs1-pch', 'wake-check-vcs1-c7s', 'wake-check-vcs1-depth',
            'wake-check-vcs1-rtc', 'wake-check-rc6-idle', 'wake-check-vcs1-c3')}
        adapters.update(('build/tests/air72-home-rc6-adapter$(HOST_EXE)',
                         'build/tests/air72-rc6-adapter$(HOST_EXE)'))
        self.assertTrue(all(set(line.partition(':')[0].split()) == adapters or 'build/tests/intel-ggtt-invalidate' in line or 'build/intel-ggtt-native/invalidate.o:' in line or 'build/intel-gt-memory/ggtt.o:' in line or 'build/intel-gt-arena/ggtt.o:' in line or 'build/intel-bcs-context/ggtt.o:' in line or line.startswith(('build/tests/intel-ggtt-native','build/tests/intel-command-native','build/tests/intel-command-ownership','build/tests/intel-gt-memory-adapter','build/tests/intel-gt-arena-adapter','build/tests/intel-bcs-context-adapter')) or '$(HOST_CC)' in line
                            or line.startswith(("build/tests/pro121-private-desktop$(HOST_EXE):",
                                                "build/intel-gt-air71-scanout/ggtt.o:", "BDW_BLITTER_SOURCES :=", "build/tests/intel-gt-range-adapter$(HOST_EXE):",
                                                "build/tests/intel-gt-primary-adapter$(HOST_EXE) build/tests/intel-gt-aux-adapter$(HOST_EXE) build/tests/intel-gt-flush-adapter$(HOST_EXE):")) for line in lines))
        for path in (ROOT / 'kernel/src').rglob('*'):
            if path.suffix in ('.c', '.inc'):
                if path != ROOT / 'kernel/src/drivers/intel_bdw_blitter.c' and path.name not in ('intel_ggtt_invalidate_trial.inc','intel_source_engines_trial.inc','intel_gt_memory_trial.inc'):
                    source = path.read_text()
                    if path == ROOT / 'kernel/src/drivers/intel_gt_page_window.inc':
                        # The page window includes the header but must never invoke the core.
                        source = source.replace('#include <srvros/intel_ggtt_invalidate.h>', '', 1)
                    self.assertNotIn('intel_ggtt_invalidate', source, str(path))
        plan = subprocess.check_output(['make', '-Bn', '--', 'build/kernel/srvros.elf',
            'build/intel-source-audit/srvros.elf', 'build/intel-vtd-drain/srvros.elf'],
            cwd=ROOT, text=True, timeout=120)
        self.assertNotIn(CORE, plan)
        native=subprocess.check_output(['make','-Bn','--','build/intel-ggtt-native/srvros.elf'],cwd=ROOT,text=True,timeout=120)
        self.assertIn(CORE,native)
        included=(ROOT/'kernel/src/drivers/intel_source_engines_trial.inc').read_text()
        self.assertIn('#ifdef SRVROS_INTEL_GGTT_NATIVE\n#include \"intel_ggtt_invalidate_trial.inc\"\n#endif',included)


if __name__ == '__main__':
    unittest.main()
