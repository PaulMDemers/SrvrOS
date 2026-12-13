"""Manifest-driven trial orchestration. Host caches never grant native acceptance."""
import datetime
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

from hardware_boot import AIR_PEER, EDP_CONFIGS, verify, RELEASE_RE
from hardware_test import check_ubuntu_default
from intel_source_audit import audit_recipe, native_audit_result, verify_audit_checkpoint
import air_efi_trace
from workflow.store import Cache, atomic, encoded, files, sha, fsync_dir

PHASES = ('NEW', 'VALIDATED', 'STAGED', 'QUALIFIED', 'INSTALLED', 'ARMED', 'BOOT_REQUESTED', 'COLLECTED')
TERMINAL = ('ACCEPTED', 'REJECTED', 'CANCELLED', 'IMPORTED', 'DIAGNOSED')
INPUTS = ['Makefile', 'tools/**/*.py', 'tools/**/*.c', 'tools/**/*.h', 'tools/**/*.inc', 'tools/fixtures/**/*.json',
          'boot/**/*.zig', 'tools/fixtures/**/*.zig', 'kernel/**/*.c', 'kernel/**/*.h', 'kernel/**/*.inc', 'shared/**/*.h',
          'kernel/**/*.S', 'kernel/**/*.ld', 'build/limine-protocol/include/*.h']
# Resolve the actual protocol location below; no reliance on a sibling host layout.


def now():
    return datetime.datetime.now(datetime.timezone.utc).isoformat()


def command(argv, cwd=None):
    return subprocess.check_output(argv, cwd=cwd, text=True).strip()


def boot_id():
    return Path('/proc/sys/kernel/random/boot_id').read_text().strip()


def code_inputs(repo):
    # Git tracked code plus initialized submodule contents are included. Local
    # untracked code is refused by frozen(), and glob membership is hashed too.
    import glob
    return [pattern for pattern in INPUTS if glob.glob(str(Path(repo) / pattern), recursive=True)]


SCANOUT_APERTURE = 'intel-scanout-aperture-v1'
SUBMISSION_GUARD = 'intel-submission-guard-v1'
FIRMWARE_IMPORT = 'intel-firmware-import-v1'
PRIVATE_RANGE = 'intel-private-range-v1'
STOLEN_WIRES = {
    SUBMISSION_GUARD: 15,
    FIRMWARE_IMPORT: 14,
    PRIVATE_RANGE: 13,
    'intel-stolen-v47': 1, 'intel-stolen-v48': 2, 'intel-stolen-v49': 3,
    'intel-stolen-v50': 4, 'intel-stolen-v51': 4, 'intel-stolen-v52': 5,
    'intel-stolen-v53': 6, 'intel-stolen-v54': 7, 'intel-stolen-v55': 8,
    SCANOUT_APERTURE: 12,
}
STOLEN_PREINIT = set(STOLEN_WIRES) - {'intel-stolen-v47', 'intel-stolen-v48', 'intel-stolen-v49', 'intel-stolen-v50'}
STOLEN_PROGRESS = set(STOLEN_WIRES) - {'intel-stolen-v47'}
GT_PARK_UPPER = 'intel-gt-park-upper-v1'
GT_PARK_DRAIN = 'intel-gt-park-drain-v1'
GT_PARK_PROFILES = {GT_PARK_UPPER: (13, 'rc6-ggtt'), GT_PARK_DRAIN: (14, 'rc6-drain')}
GT_FLUSH_PROFILES = ('intel-gt-flush-v59', *GT_PARK_PROFILES)
GT_DISPLAY_WIRES = {'intel-gt-range-v56': 9, 'intel-gt-primary-v57': 10, 'intel-gt-aux-v58': 11, 'intel-gt-flush-v59': 12, **dict.fromkeys(GT_PARK_PROFILES, 12)}
from intel_edp_baseline import PROFILE as EDP_BASELINE, CYCLE_PROFILE as EDP_CYCLE
from intel_edp_baseline import DARK_WELL_PROFILE as EDP_DARK_WELL, FLR_PREFLIGHT_PROFILE as EDP_FLR
from intel_edp_baseline import PCI_HOLD_PROFILE as EDP_PCI_HOLD
from intel_edp_baseline import DARK_PWM_PROFILE as EDP_DARK_PWM
from intel_edp_baseline import DARK_PPS_PROFILE as EDP_DARK_PPS
from intel_edp_baseline import SPAN_HANDOFF_PROFILE as EDP_SPAN_HANDOFF
from intel_edp_baseline import SPAN_DRAIN_PROFILE as EDP_SPAN_DRAIN
from intel_edp_alias_flip import CURRENT_VERSION as ALIAS_FLIP_VERSION, PROFILE as EDP_ALIAS_FLIP
from intel_edp_peer_dma import VERSION as PEER_DMA_BOOT_VERSION, PROFILE as EDP_PEER_DMA
from intel_edp_peer_dma import PREFLIGHT_PROFILE as EDP_PEER_PREFLIGHT
from intel_edp_peer_dma import IDENTITY_PROFILE as EDP_PEER_IDENTITY
from intel_edp_peer_dma import SCANOUT_PROFILE as EDP_PEER_SCANOUT
from intel_edp_peer_dma import GRAPHICS_DRAIN_PROFILE as EDP_PEER_GRAPHICS
from intel_edp_peer_dma import RC6_PROFILE as EDP_PEER_RC6
from intel_edp_peer_dma import DISPLAY_BARS_PROFILE as EDP_PEER_DISPLAY_BARS
from intel_edp_peer_dma import BARS_DRAIN_PROFILE as EDP_PEER_BARS_DRAIN
from intel_edp_peer_dma import IO_DECODE_PROFILE as EDP_PEER_IO_DECODE
from intel_edp_peer_dma import COLOR_PROFILE as EDP_PEER_COLOR
from intel_edp_peer_dma import ORDER_PROFILE as EDP_PEER_ORDER
from intel_edp_peer_dma import MASK_PROFILE as EDP_PEER_MASK
from intel_edp_peer_dma import SIGNALS_PROFILE as EDP_PEER_SIGNALS
from intel_edp_peer_dma import TRACE_PROFILE as EDP_PEER_TRACE
from intel_edp_peer_dma import WATCH_PROFILE as EDP_PEER_WATCH
from intel_edp_peer_dma import OWNER_PROFILE as EDP_PEER_OWNER
from intel_edp_peer_dma import BAR_PROFILE as EDP_PEER_BAR
from intel_edp_peer_dma import PLAN_PROFILE as EDP_PEER_PLAN
from intel_edp_peer_dma import SHADOW_PROFILE as EDP_PEER_SHADOW
from intel_edp_peer_dma import ROUTE_PROFILE as EDP_PEER_ROUTE
from intel_edp_peer_dma import RETIRE_PROFILE as EDP_PEER_RETIRE
from intel_edp_peer_dma import ISOLATE_PROFILE as EDP_PEER_ISOLATE
from intel_edp_peer_dma import SPLIT_PROFILE as EDP_PEER_SPLIT
from intel_edp_peer_dma import MAILBOX_PROFILE as EDP_PEER_MAILBOX
from intel_edp_peer_dma import PROXY_PROFILE as EDP_PEER_PROXY
from intel_edp_peer_dma import SURFACE_PROFILE as EDP_PEER_SURFACE
from intel_edp_peer_dma import FENCED_PROFILE as EDP_PEER_FENCED
from intel_edp_peer_dma import FRAME_PROFILE as EDP_PEER_FRAME
from intel_edp_peer_dma import FRESH_RANGE_PROFILE as EDP_PEER_FRESH_RANGE
from intel_edp_peer_dma import UPPER_DRAIN_PROFILE as EDP_PEER_UPPER_DRAIN

EDP_SPAN_PROFILES = (EDP_SPAN_HANDOFF, EDP_SPAN_DRAIN)
EDP_PEER_PROFILES = (EDP_PEER_DMA, EDP_PEER_PREFLIGHT, EDP_PEER_IDENTITY, EDP_PEER_SCANOUT, EDP_PEER_GRAPHICS,
                     EDP_PEER_RC6, EDP_PEER_DISPLAY_BARS, EDP_PEER_BARS_DRAIN, EDP_PEER_IO_DECODE,
                     EDP_PEER_FRESH_RANGE, EDP_PEER_FRAME, EDP_PEER_COLOR, EDP_PEER_ORDER, EDP_PEER_MASK, EDP_PEER_SIGNALS, EDP_PEER_TRACE, EDP_PEER_WATCH, EDP_PEER_OWNER, EDP_PEER_BAR, EDP_PEER_PLAN, EDP_PEER_SHADOW, EDP_PEER_ROUTE, EDP_PEER_RETIRE, EDP_PEER_ISOLATE, EDP_PEER_SPLIT, EDP_PEER_MAILBOX, EDP_PEER_PROXY, EDP_PEER_SURFACE, EDP_PEER_FENCED, EDP_PEER_UPPER_DRAIN)

EDP_PROFILES = (EDP_BASELINE, EDP_CYCLE, EDP_FLR, EDP_DARK_WELL, EDP_PCI_HOLD, EDP_DARK_PWM, EDP_DARK_PPS,
                EDP_ALIAS_FLIP, *EDP_PEER_PROFILES, *EDP_SPAN_PROFILES)

from workflow.prepare_gam import PROFILE as PREPARE_GAM

PROFILES = {PREPARE_GAM:'--intel-engine-prepare', SUBMISSION_GUARD:'--intel-submission-guard', FIRMWARE_IMPORT:'--intel-firmware-import', PRIVATE_RANGE:'--intel-private-range', SCANOUT_APERTURE:'--intel-scanout-range', EDP_BASELINE:'--intel-edp-baseline', EDP_CYCLE:'--intel-edp-cycle', EDP_FLR:'--intel-edp-flr-preflight',
            EDP_DARK_WELL:'--intel-edp-dark-well', EDP_PCI_HOLD:'--intel-edp-pci-hold', EDP_DARK_PWM:'--intel-edp-dark-pwm', EDP_DARK_PPS:'--intel-edp-dark-pps','intel-gt-flush-v59':'--intel-gt-flush','intel-gt-aux-v58':'--intel-gt-aux','intel-gt-primary-v57':'--intel-gt-primary','intel-gt-range-v56':'--intel-gt-range','intel-stolen-v55':'--intel-stolen-capture','intel-stolen-v54':'--intel-stolen-capture','intel-stolen-v53':'--intel-stolen-capture','intel-stolen-v52':'--intel-stolen-capture','intel-stolen-v51':'--intel-stolen-capture','intel-stolen-v50':'--intel-stolen-capture','intel-stolen-v49':'--intel-stolen-capture','intel-stolen-v48':'--intel-stolen-capture','intel-stolen-v47':'--intel-stolen-capture','intel-bcs-context-v46':'--intel-bcs-context','intel-gt-arena-v45':'--intel-gt-arena','intel-gt-memory-v44':'--intel-gt-memory','intel-gt-practical-v43':'--intel-gt-bootstrap-practical','intel-gt-seconds-v42':'--intel-gt-bootstrap-seconds','intel-gt-bootstrap-v41':'--intel-gt-bootstrap','intel-gt-bootstrap-v40':'--intel-gt-bootstrap','intel-gt-bootstrap-v39':'--intel-gt-bootstrap','intel-source-audit-v35': '--intel-source-audit', 'intel-vtd-drain-v36': '--intel-vtd-drain', 'intel-ggtt-invalidate-v36':'--intel-ggtt-invalidate','intel-command-memory-v37':'--intel-command-memory','intel-command-ownership-v38':'--intel-command-ownership'}
VTD_FIXTURE = 'build/device-fixtures/macbookair7-2-dmar.bin'
PROFILES.update({name: '--intel-gt-flush=' + mode for name, (_, mode) in GT_PARK_PROFILES.items()})
PROFILES[EDP_SPAN_HANDOFF] = '--intel-edp-span-handoff'
PROFILES[EDP_SPAN_DRAIN] = '--intel-edp-span-handoff=drain'
PROFILES[EDP_ALIAS_FLIP] = '--intel-edp-span-handoff=flip'
PROFILES[EDP_PEER_DMA] = '--intel-edp-span-handoff=peer-dma'
PROFILES[EDP_PEER_PREFLIGHT] = '--intel-edp-span-handoff=peer-preflight'
PROFILES[EDP_PEER_IDENTITY] = '--intel-edp-span-handoff=peer-identity'
PROFILES[EDP_PEER_SCANOUT] = '--intel-edp-span-handoff=peer-scanout'
PROFILES[EDP_PEER_GRAPHICS] = '--intel-edp-span-handoff=peer-gfx-drain'
PROFILES[EDP_PEER_RC6] = '--intel-edp-span-handoff=peer-rc6'
PROFILES[EDP_PEER_DISPLAY_BARS] = '--intel-edp-span-handoff=peer-display-bars'
PROFILES[EDP_PEER_BARS_DRAIN] = '--intel-edp-span-handoff=peer-bars-drain'
PROFILES[EDP_PEER_IO_DECODE] = '--intel-edp-span-handoff=peer-io-decode'
PROFILES[EDP_PEER_COLOR] = '--intel-edp-span-handoff=peer-color'
PROFILES[EDP_PEER_ORDER] = '--intel-edp-span-handoff=peer-order'
PROFILES[EDP_PEER_MASK] = '--intel-edp-span-handoff=peer-mask'
PROFILES[EDP_PEER_SIGNALS] = '--intel-edp-span-handoff=peer-signals'
PROFILES[EDP_PEER_TRACE] = '--intel-edp-span-handoff=peer-trace'
PROFILES[EDP_PEER_WATCH] = '--intel-edp-span-handoff=peer-watch'
PROFILES[EDP_PEER_OWNER] = '--intel-edp-span-handoff=peer-owner'
PROFILES[EDP_PEER_BAR] = '--intel-edp-span-handoff=peer-bar'
PROFILES[EDP_PEER_PLAN] = '--intel-edp-span-handoff=peer-plan'
PROFILES[EDP_PEER_SHADOW] = '--intel-edp-span-handoff=peer-shadow'
PROFILES[EDP_PEER_ROUTE] = '--intel-edp-span-handoff=peer-route'
PROFILES[EDP_PEER_RETIRE] = '--intel-edp-span-handoff=peer-retire'
PROFILES[EDP_PEER_ISOLATE] = '--intel-edp-span-handoff=peer-isolate'
PROFILES[EDP_PEER_SPLIT] = '--intel-edp-span-handoff=peer-split'
PROFILES[EDP_PEER_MAILBOX] = '--intel-edp-span-handoff=peer-mailbox'
PROFILES[EDP_PEER_PROXY] = '--intel-edp-span-handoff=peer-proxy'
PROFILES[EDP_PEER_SURFACE] = '--intel-edp-span-handoff=peer-surface'
PROFILES[EDP_PEER_FENCED] = '--intel-edp-span-handoff=peer-fenced-drain'
PROFILES[EDP_PEER_FRAME] = '--intel-edp-span-handoff=peer-frame'
PROFILES[EDP_PEER_FRESH_RANGE] = '--intel-edp-span-handoff=peer-fresh-range'
PROFILES[EDP_PEER_UPPER_DRAIN] = '--intel-edp-span-handoff=peer-upper-drain'


def trial_parsers(name):
    if name in EDP_PEER_PROFILES:
        from functools import partial
        from intel_edp_peer_dma import recipe, result, checkpoint
        return tuple(partial(parser, preflight=name == EDP_PEER_PREFLIGHT,
                             identity_live=name == EDP_PEER_IDENTITY, scanout=name == EDP_PEER_SCANOUT,
                             graphics=name in (EDP_PEER_GRAPHICS, EDP_PEER_BARS_DRAIN), rc6=name == EDP_PEER_RC6,
                             display_bars=name in (EDP_PEER_DISPLAY_BARS, EDP_PEER_BARS_DRAIN),
                             close_io=name == EDP_PEER_IO_DECODE, fresh_range=name == EDP_PEER_FRESH_RANGE,
                             upper_drain=name == EDP_PEER_UPPER_DRAIN, private_frame=name == EDP_PEER_FRAME,
                             fenced_drain=name == EDP_PEER_FENCED, surface=name == EDP_PEER_SURFACE, proxy=name == EDP_PEER_PROXY,
                             mailbox=name == EDP_PEER_MAILBOX, split=name == EDP_PEER_SPLIT, isolate=name == EDP_PEER_ISOLATE, retire=name == EDP_PEER_RETIRE, route=name == EDP_PEER_ROUTE, shadow=name == EDP_PEER_SHADOW, plan=name == EDP_PEER_PLAN, bar=name == EDP_PEER_BAR, owner=name == EDP_PEER_OWNER, watch=name == EDP_PEER_WATCH, trace=name == EDP_PEER_TRACE, signals=name == EDP_PEER_SIGNALS, mask=name == EDP_PEER_MASK, order=name == EDP_PEER_ORDER, color=name == EDP_PEER_COLOR)
                     for parser in (recipe, result, checkpoint))
    if name == EDP_ALIAS_FLIP:
        from intel_edp_alias_flip import recipe, result, checkpoint
        return recipe, result, checkpoint
    if name == PREPARE_GAM:
        from workflow.prepare_gam import recipe, result
        from intel_gt_wake import verify_wake_checkpoint
        return recipe, result, verify_wake_checkpoint
    if name in EDP_PROFILES:
        from functools import partial
        from intel_edp_baseline import recipe, result, checkpoint
        return tuple(partial(parser, cycle=name not in (EDP_BASELINE, *EDP_SPAN_PROFILES), flr=name == EDP_FLR, dark_well=name == EDP_DARK_WELL,
                             pci_hold=name == EDP_PCI_HOLD, dark_pwm=name == EDP_DARK_PWM,
                             dark_pps=name == EDP_DARK_PPS, handoff=name in EDP_SPAN_PROFILES,
                             drain=name == EDP_SPAN_DRAIN)
                     for parser in (recipe, result, checkpoint))
    def exact_bootstrap(text,version):
        from intel_gt_bootstrap import bootstrap_result
        result=bootstrap_result(text,native=True)
        if not result or result['version']!=version:raise ValueError('Full-GT profile requires exact wire'+str(version))
        return result
    if name in STOLEN_WIRES:
        from intel_stolen_scanout import stolen_recipe,stolen_result,verify_stolen_checkpoint
        wire=STOLEN_WIRES[name]
        def result(text):
            if name in STOLEN_PREINIT:
                from intel_stolen_scanout import verify_stolen_preinit
                verify_stolen_preinit(text)
            return stolen_result(text,native=True,required_version=wire)
        def checkpoint(pre,text,**kw):
            if name in STOLEN_PREINIT:
                from intel_stolen_scanout import verify_stolen_preinit
                verify_stolen_preinit(pre);verify_stolen_preinit(text)
            return verify_stolen_checkpoint(pre,text,required_version=wire,**kw)
        return stolen_recipe,result,checkpoint
    if name in GT_DISPLAY_WIRES:
        wire=GT_DISPLAY_WIRES[name]
        from intel_gt_bootstrap import bootstrap_recipe,verify_bootstrap_checkpoint
        return lambda cmd:bootstrap_recipe(cmd,practical=True,memory=True,range_check=True,primary=wire>=10,aux=wire>=11,flush=wire==12,park_mode=GT_PARK_PROFILES.get(name, (0, ''))[1]),lambda text:exact_bootstrap(text,wire),verify_bootstrap_checkpoint
    if name=='intel-bcs-context-v46':
        from intel_gt_bootstrap import bootstrap_recipe,verify_bootstrap_checkpoint
        return lambda cmd:bootstrap_recipe(cmd,practical=True,memory=True,arena=True,context=True),lambda text:exact_bootstrap(text,8),verify_bootstrap_checkpoint
    if name=='intel-gt-arena-v45':
        from intel_gt_bootstrap import bootstrap_recipe,bootstrap_result,verify_bootstrap_checkpoint
        return lambda cmd:bootstrap_recipe(cmd,practical=True,memory=True,arena=True),lambda text:exact_bootstrap(text,7),verify_bootstrap_checkpoint
    if name=='intel-gt-memory-v44':
        from intel_gt_bootstrap import bootstrap_recipe,bootstrap_result,verify_bootstrap_checkpoint
        return lambda cmd:bootstrap_recipe(cmd,practical=True,memory=True),lambda text:exact_bootstrap(text,6),verify_bootstrap_checkpoint
    if name=='intel-gt-practical-v43':
        from intel_gt_bootstrap import bootstrap_recipe,bootstrap_result,verify_bootstrap_checkpoint
        return lambda cmd:bootstrap_recipe(cmd,practical=True),lambda text:bootstrap_result(text,native=True),verify_bootstrap_checkpoint
    if name=='intel-gt-seconds-v42':
        from intel_gt_bootstrap import bootstrap_recipe,bootstrap_result,verify_bootstrap_checkpoint
        return lambda cmd:bootstrap_recipe(cmd,seconds=True),lambda text:bootstrap_result(text,native=True),verify_bootstrap_checkpoint
    if name in ('intel-gt-bootstrap-v39','intel-gt-bootstrap-v40','intel-gt-bootstrap-v41'):
        from intel_gt_bootstrap import bootstrap_recipe,bootstrap_result,verify_bootstrap_checkpoint
        return bootstrap_recipe,lambda text:bootstrap_result(text,native=True),verify_bootstrap_checkpoint
    if name == 'intel-source-audit-v35':
        return audit_recipe, native_audit_result, verify_audit_checkpoint
    if name in ('intel-vtd-drain-v36','intel-ggtt-invalidate-v36','intel-command-memory-v37','intel-command-ownership-v38'):
        from intel_vtd_native import drain_recipe, drain_result, verify_drain_checkpoint
        return drain_recipe, lambda text: drain_result(text, native=True), verify_drain_checkpoint
    raise ValueError('Unsupported exact trial profile: ' + str(name))


def profile(repo, name='intel-source-audit-v35'):
    trial_parsers(name)
    dependencies = code_inputs(repo)
    if name == PREPARE_GAM:
        from workflow.prepare_gam import jobs
        return jobs(dependencies)
    if name in EDP_PROFILES:
        from workflow.edp_baseline import jobs
        peer_graphics = name in (EDP_PEER_GRAPHICS, EDP_PEER_RC6, EDP_PEER_BARS_DRAIN, EDP_PEER_IO_DECODE,
                                 EDP_PEER_COLOR, EDP_PEER_ORDER, EDP_PEER_MASK, EDP_PEER_SIGNALS, EDP_PEER_TRACE, EDP_PEER_WATCH, EDP_PEER_OWNER, EDP_PEER_BAR, EDP_PEER_PLAN, EDP_PEER_SHADOW, EDP_PEER_ROUTE, EDP_PEER_RETIRE, EDP_PEER_ISOLATE, EDP_PEER_SPLIT, EDP_PEER_MAILBOX, EDP_PEER_PROXY, EDP_PEER_SURFACE, EDP_PEER_FENCED, EDP_PEER_UPPER_DRAIN)
        return jobs(dependencies, guarded=peer_graphics or name in (EDP_BASELINE, EDP_ALIAS_FLIP, *EDP_SPAN_PROFILES),
                    drain=name == EDP_SPAN_DRAIN, alias_flip=name == EDP_ALIAS_FLIP, peer_dma=name in EDP_PEER_PROFILES,
                    peer_graphics=peer_graphics, fresh_range=name in (EDP_PEER_FRESH_RANGE, EDP_PEER_FRAME, EDP_PEER_COLOR, EDP_PEER_ORDER, EDP_PEER_MASK, EDP_PEER_SIGNALS, EDP_PEER_TRACE, EDP_PEER_WATCH, EDP_PEER_OWNER, EDP_PEER_BAR, EDP_PEER_PLAN, EDP_PEER_SHADOW, EDP_PEER_ROUTE, EDP_PEER_RETIRE, EDP_PEER_ISOLATE, EDP_PEER_SPLIT, EDP_PEER_MAILBOX, EDP_PEER_PROXY, EDP_PEER_SURFACE, EDP_PEER_FENCED, EDP_PEER_UPPER_DRAIN))
    if name in STOLEN_WIRES:
        from workflow.stolen_scanout import jobs
        return jobs(dependencies, aperture=(name in (SCANOUT_APERTURE,PRIVATE_RANGE,FIRMWARE_IMPORT,SUBMISSION_GUARD)))
    if name in GT_DISPLAY_WIRES:
        from workflow.gt_range import jobs
        return jobs(dependencies, primary=GT_DISPLAY_WIRES[name]>=10, aux=GT_DISPLAY_WIRES[name]>=11, flush=GT_DISPLAY_WIRES[name]==12)
    if name=='intel-bcs-context-v46':
        from workflow.bcs_context import jobs
        return jobs(dependencies)
    if name=='intel-gt-arena-v45':
        from workflow.gt_arena import jobs
        return jobs(code_inputs(repo))
    if name=='intel-gt-memory-v44':
        from workflow.gt_memory import jobs
        return jobs(dependencies)
    if name=='intel-gt-practical-v43':
        from workflow.gt_practical import jobs
        return jobs(dependencies)
    if name=='intel-gt-seconds-v42':
        from workflow.gt_seconds import jobs
        return jobs(dependencies)
    if name in ('intel-gt-bootstrap-v39','intel-gt-bootstrap-v40','intel-gt-bootstrap-v41'):
        from workflow.gt_bootstrap import jobs
        return jobs(dependencies)
    # All support fixtures are built once. Full qualification still runs every
    # fault case; development runs only two useful methods and is never launchable.
    build = dict(name='fixtures', argv=[sys.executable, 'tools/fixture_compile.py',
                 '--under-workflow-lock', 'build/tests/intel-source-audit-adapter',
                 'build/tests/boot-source-audit', 'build/tests/intel-cache-probe',
                 'build/tests/intel-handoff-probe', 'build/tests/exfat-driver'], cache=False,
                 inputs=dependencies, outputs=['build/tests/intel-source-audit-adapter',
                 'build/tests/boot-source-audit', 'build/tests/intel-cache-probe',
                 'build/tests/intel-handoff-probe', 'build/tests/exfat-driver'], timeout=1200)
    test_dependencies = dependencies + build['outputs']
    fast = dict(name='audit-development', argv=[sys.executable, '-m', 'unittest',
                'test_intel_source_audit.Audit.test_two_original_routes_live_owner_and_exact_raw_vectors',
                'test_intel_source_audit.Audit.test_final_parent_restore_requires_original_completed_audit'],
                env={'PYTHONPATH': 'tools', 'SRVROS_FIXTURE_BATCH': '1'}, inputs=test_dependencies,
                outputs=[], timeout=300)
    full = dict(name='audit-full', argv=[sys.executable, '-m', 'unittest', '-v',
                'test_intel_source_audit'], env={'PYTHONPATH': 'tools', 'SRVROS_FIXTURE_BATCH': '1'},
                inputs=test_dependencies, outputs=[], timeout=1800)
    boot = dict(name='boot-recipe', argv=['build/tests/boot-source-audit'],
                inputs=test_dependencies, outputs=[], timeout=60)
    jobs = dict(development=[build, fast], qualification=[build, full, boot])
    if name in ('intel-vtd-drain-v36','intel-ggtt-invalidate-v36','intel-command-memory-v37','intel-command-ownership-v38'):
        build['argv'].extend(['build/tests/intel-vtd-native', 'build/tests/boot-vtd-drain'])
        build['outputs'].extend(['build/tests/intel-vtd-native', 'build/tests/boot-vtd-drain'])
        extra_inputs = test_dependencies + build['outputs'] + [VTD_FIXTURE]
        native = dict(name='vtd-native', argv=[sys.executable, '-m', 'unittest', '-v', 'test_intel_vtd_native'],
                      env={'PYTHONPATH': 'tools', 'SRVROS_FIXTURE_BATCH': '1', 'SRVROS_VTD_DMAR': VTD_FIXTURE},
                      inputs=extra_inputs, outputs=[], timeout=1800)
        quick_native = dict(native, name='vtd-development', timeout=300,
            argv=[sys.executable, '-m', 'unittest', '-v', 'test_intel_vtd_native.Recipe',
                  'test_intel_vtd_native.Native.test_original_routes_and_pending_operation',
                  'test_intel_vtd_native.Native.test_native_receiver_and_checkpoint_original_binding'])
        jobs['development'].append(quick_native)
        jobs['qualification'].extend([native, dict(name='vtd-core', argv=['make', 'test-intel-vtd-drain'],
             inputs=dependencies, outputs=[], timeout=300),
             dict(name='vtd-boot', argv=['build/tests/boot-vtd-drain'], inputs=extra_inputs, outputs=[], timeout=60),
             ])
        image = dict(name='vtd-image', argv=['make', 'build/intel-vtd-drain/srvros.elf', 'build/initramfs.tar'],
                     inputs=dependencies, outputs=['build/intel-vtd-drain/srvros.elf', 'build/initramfs.tar'],
                     cache=False, timeout=1800)
        jobs['development'].append(image)
        jobs['qualification'].append(image)
        if name in ('intel-ggtt-invalidate-v36','intel-command-memory-v37','intel-command-ownership-v38'):
            build['argv'].extend(['build/tests/intel-ggtt-native','build/tests/intel-ggtt-invalidate','build/tests/intel-ggtt-invalidate-policy'])
            build['outputs'].extend(['build/tests/intel-ggtt-native','build/tests/intel-ggtt-invalidate','build/tests/intel-ggtt-invalidate-policy'])
            image['argv'][1]='build/intel-ggtt-native/srvros.elf'
            image['outputs'][0]='build/intel-ggtt-native/srvros.elf'
            image['argv'].append('build/intel-vtd-drain/srvros.elf')
            image['outputs'].append('build/intel-vtd-drain/srvros.elf')
            ggtt=dict(name='ggtt-native',argv=[sys.executable,'-m','unittest','-v','test_intel_ggtt_native'],
                env={'PYTHONPATH':'tools','SRVROS_FIXTURE_BATCH':'1','SRVROS_VTD_DMAR':VTD_FIXTURE},
                inputs=extra_inputs+build['outputs'],outputs=[],timeout=1800)
            jobs['development'].insert(-1,dict(ggtt,name='ggtt-development',argv=[sys.executable,'-m','unittest','-v','test_intel_ggtt_native.Native.test_complete_original_routes_and_checkpoint']))
            jobs['qualification'].extend([ggtt,dict(name='ggtt-core',argv=['make','test-intel-ggtt-invalidate'],inputs=dependencies,outputs=[],timeout=300)])
        if name in ('intel-command-memory-v37','intel-command-ownership-v38'):
            build['argv'].append('build/tests/intel-command-native')
            build['outputs'].append('build/tests/intel-command-native')
            image['argv'][1]='build/intel-command-memory/srvros.elf'
            image['outputs'][0]='build/intel-command-memory/srvros.elf'
            image['argv'].append('build/intel-ggtt-native/srvros.elf')
            image['outputs'].append('build/intel-ggtt-native/srvros.elf')
            command=dict(name='command-native',argv=[sys.executable,'-m','unittest','-v','test_intel_command_native'],
                env={'PYTHONPATH':'tools','SRVROS_FIXTURE_BATCH':'1','SRVROS_VTD_DMAR':VTD_FIXTURE},
                inputs=extra_inputs+build['outputs'],outputs=[],timeout=1800)
            jobs['development'].insert(-1,dict(command,name='command-development',argv=[sys.executable,'-m','unittest','-v',
                'test_intel_command_native.Native.test_original_routes_and_checkpoint',
                'test_intel_command_native.Native.test_stage_and_image_isolation']))
            jobs['qualification'].append(command)
        if name=='intel-command-ownership-v38':
            build['argv'].extend(['build/tests/intel-command-ownership','build/tests/bootlog-ownership','build/tests/workspace-log-ownership'])
            build['outputs'].extend(['build/tests/intel-command-ownership','build/tests/bootlog-ownership','build/tests/workspace-log-ownership'])
            image['argv'].append('build/intel-command-memory/srvros.elf')
            image['outputs'].append('build/intel-command-memory/srvros.elf')
            image['argv'][1]='build/intel-command-ownership/srvros.elf'
            image['outputs'][0]='build/intel-command-ownership/srvros.elf'
            ownership=dict(name='command-ownership',argv=[sys.executable,'-m','unittest','-v','test_intel_command_ownership'],
                env={'PYTHONPATH':'tools','SRVROS_FIXTURE_BATCH':'1','SRVROS_VTD_DMAR':VTD_FIXTURE},
                inputs=extra_inputs+build['outputs'],outputs=[],timeout=1800)
            jobs['development'].insert(-1,dict(ownership,name='ownership-development',argv=[sys.executable,'-m','unittest','-v',
                'test_intel_command_ownership.Ownership.test_original_routes_and_checkpoint',
                'test_intel_command_ownership.Ownership.test_stage_and_profile_isolation']))
            jobs['qualification'].append(ownership)
            regression=dict(name='ownership-workflow',argv=[sys.executable,'-m','unittest','-v','test_device_workflow','test_hardware_desktop'],
                env={'PYTHONPATH':'tools'},inputs=dependencies,outputs=[],timeout=300)
            jobs['development'].insert(-1,regression)
            jobs['qualification'].extend([regression,dict(name='default-workspace-log',argv=['make','test-workspace-log'],
                inputs=dependencies,outputs=[],timeout=300)])
        # Cheap structural failures must stop before lengthy fault matrices.
        # Full qualification still repeats them; no prior gate is removed.
        structure=dict(native,name='image-structure',timeout=300,
            argv=[sys.executable,'-m','unittest','-v',
                  'test_intel_vtd_drain.Drain.test_native_image_is_explicit_and_old_images_stay_isolated',
                  'test_intel_vtd_native.Recipe','test_hardware_boot'])
        if name in ('intel-ggtt-invalidate-v36','intel-command-memory-v37','intel-command-ownership-v38'):
            structure['inputs']=extra_inputs+build['outputs']
            structure['argv'].extend([
                'test_intel_ggtt_invalidate.Invalidation.test_only_dedicated_combined_image_caller',
                'test_intel_ggtt_native.Native.test_collector_preserves_raw_and_legacy_profile_isolation'])
        if name in ('intel-command-memory-v37','intel-command-ownership-v38'):
            structure['argv'].extend([
                'test_intel_command_native.Native.test_unstarted_owner_is_untouched_by_cleanup',
                'test_intel_command_native.Native.test_mapping_observation_masks_and_restores_incoming_irq_state',
                'test_intel_command_native.Native.test_stage_and_image_isolation',
                'test_intel_command_native.Native.test_collector_keeps_original_raw_and_cpu_only_scope'])
        jobs['development'].insert(1,structure)
        jobs['qualification'].insert(1,structure)
    return jobs


def check_config(config, repo):
    if config.get('schema') != 1 or Path(config['repo']).resolve() != Path(repo).resolve():
        raise ValueError('Wrong unit configuration schema/checkout')
    if not re.fullmatch(r'[A-Za-z0-9,._-]+', config['model']):
        raise ValueError('Invalid model')
    if not re.fullmatch(r'[0-9a-f]{8}', config['volume']):
        raise ValueError('Expected the local compact exFAT UUID')
    for release in [config['recovery'], *config['protected_releases']]:
        if not RELEASE_RE.fullmatch(release):
            raise ValueError('Invalid protected release')
    if config['volume_percent'] != 1:
        raise ValueError('Automated trials require the requested 1% volume')
    if not isinstance(config['privilege'], list) or not config['privilege']:
        raise ValueError('Explicit local privilege command required')


class Runner:
    def __init__(self, repo, store):
        self.repo, self.store = Path(repo).resolve(), Path(store).resolve()
        self.store.mkdir(parents=True, exist_ok=True)
        self.cache = Cache(self.store / 'validation-cache')

    def load(self, run):
        if not re.fullmatch(r'[A-Za-z0-9][A-Za-z0-9_.-]{0,79}', run):
            raise ValueError('Invalid run name')
        directory = self.store / 'runs' / run
        manifest = json.loads((directory / 'manifest.json').read_text())
        state = json.loads((directory / 'state.json').read_text())
        if sha(directory / 'manifest.json') != state['manifest_sha256']:
            raise ValueError('Run manifest changed')
        check_config(manifest['unit'], self.repo)
        return directory, manifest, state

    def save(self, directory, state):
        state['updated_utc'] = now()
        atomic(directory / 'state.json', state)
        active = dict(run=directory.name, phase=state['phase'], intent=state.get('intent'),
                      status=state.get('status'), updated_utc=state['updated_utc'])
        atomic(self.store / 'active.json', active)
        summary = (f"{directory.name}: {state['phase']} ({state.get('status', 'pending')})\n"
                   f"Source: {state.get('source', 'unknown')}\n"
                   f"Release: {state.get('release', 'not staged')}\n"
                   f"Intent: {state.get('intent') or 'none'}\n"
                   f"Evidence: {directory}\n"
                   "Host/VM completion does not grant native acceptance.\n")
        atomic(self.store / 'current.md', summary.encode())

    def frozen(self, manifest):
        if command(['git', 'rev-parse', 'HEAD'], self.repo) != manifest['source']:
            raise ValueError('Checkout changed from frozen runtime source')
        if command(['git', 'status', '--porcelain', '--untracked-files=normal'], self.repo):
            raise ValueError('Freeze a clean checkout before staging or launch')
        actual = files(self.repo, manifest['inputs'])
        if actual != manifest['input_hashes']:
            raise ValueError('Frozen source/dependency contents changed')
        submodules = command(['git', 'submodule', 'status', '--recursive'], self.repo)
        if submodules != manifest['submodules']:
            raise ValueError('Submodule state changed')

    def create(self, name, config, question, expected, *, jobs=None, trial_profile='intel-source-audit-v35'):
        active = self.store / 'active.json'
        if active.exists():
            previous = json.loads(active.read_text())
            if previous['phase'] not in TERMINAL:
                raise ValueError('Finish or explicitly cancel outstanding run ' + previous['run'])
        check_config(config, self.repo)
        if not question.strip() or not expected.strip():
            raise ValueError('A hardware question and expected result are required')
        trial_parsers(trial_profile)
        if trial_profile in (*EDP_PROFILES, PREPARE_GAM) and config['model'] != 'MacBookAir7,2':
            raise ValueError('eDP baseline requires the independently captured Air7,2 profile')
        if trial_profile in ('intel-stolen-v47','intel-stolen-v48','intel-stolen-v49','intel-stolen-v50','intel-stolen-v51','intel-stolen-v52','intel-stolen-v53','intel-stolen-v54'):
            raise ValueError('v47–v54 are historical; use intel-stolen-v55 for the held ownership gate')
        if trial_profile in ('intel-gt-bootstrap-v39','intel-gt-bootstrap-v40'):
            raise ValueError('v39/v40 are historical; use intel-gt-bootstrap-v41 for original GT lease maintenance')
        if trial_profile in ('intel-vtd-drain-v36','intel-ggtt-invalidate-v36','intel-command-memory-v37','intel-command-ownership-v38') and (config['model'] != 'MacBookAir7,2' or not (self.repo / VTD_FIXTURE).is_file()):
            raise ValueError('v36 requires this Air7,2 unit and its captured local DMAR fixture')
        if trial_profile in ('intel-vtd-drain-v36','intel-ggtt-invalidate-v36','intel-command-memory-v37','intel-command-ownership-v38',*GT_DISPLAY_WIRES):
            from intel_vtd_native import _table
            _table((self.repo / VTD_FIXTURE).read_bytes())
        if trial_profile in (*STOLEN_WIRES,'intel-gt-bootstrap-v39','intel-gt-bootstrap-v40','intel-gt-bootstrap-v41','intel-gt-seconds-v42','intel-gt-practical-v43','intel-gt-memory-v44','intel-gt-arena-v45','intel-bcs-context-v46',*GT_DISPLAY_WIRES) and config['model'] != 'MacBookAir7,2':
            raise ValueError('Full-GT bootstrap requires this independently captured Air7,2 profile')
        if trial_profile in EDP_SPAN_PROFILES and config['model'] != 'MacBookAir7,2':
            raise ValueError('The single-span handoff requires its captured Air7,2 profile')
        jobs = jobs or profile(self.repo, trial_profile)
        for level in ('development', 'qualification'):
            names = set()
            if not jobs.get(level):
                raise ValueError('Missing validation level: ' + level)
            for job in jobs[level]:
                if (not re.fullmatch(r'[A-Za-z0-9_-]{1,64}', job['name']) or job['name'] in names
                        or not 0 < job['timeout'] <= 3600):
                    raise ValueError('Invalid/duplicate job name or timeout')
                names.add(job['name'])
                if not job['inputs']:
                    raise ValueError('Every validation job needs explicit dependencies')
        inputs = code_inputs(self.repo)
        if trial_profile in ('intel-vtd-drain-v36','intel-ggtt-invalidate-v36','intel-command-memory-v37','intel-command-ownership-v38'):
            inputs.append(VTD_FIXTURE)
        if trial_profile in GT_DISPLAY_WIRES:
            inputs.extend([VTD_FIXTURE, 'build/device-fixtures/macbookair7-2-dsdt.bin'])
        manifest = dict(schema=1, unit=config, profile=trial_profile, wire_version=GT_DISPLAY_WIRES[trial_profile] if trial_profile in GT_DISPLAY_WIRES else STOLEN_WIRES[trial_profile] if trial_profile in STOLEN_WIRES else 8 if trial_profile=='intel-bcs-context-v46' else 7 if trial_profile=='intel-gt-arena-v45' else 6 if trial_profile=='intel-gt-memory-v44' else 5 if trial_profile=='intel-gt-practical-v43' else 4 if trial_profile=='intel-gt-seconds-v42' else 3 if trial_profile=='intel-gt-bootstrap-v41' else 2 if trial_profile=='intel-gt-bootstrap-v40' else 1 if trial_profile=='intel-gt-bootstrap-v39' else 6 if trial_profile=='intel-command-ownership-v38' else 5 if trial_profile=='intel-command-memory-v37' else 4 if trial_profile=='intel-ggtt-invalidate-v36' else 3 if trial_profile=='intel-vtd-drain-v36' else None, question=question,
                        expected=expected, source=command(['git', 'rev-parse', 'HEAD'], self.repo),
                        branch=command(['git', 'branch', '--show-current'], self.repo),
                        submodules=command(['git', 'submodule', 'status', '--recursive'], self.repo),
                        inputs=inputs, input_hashes=files(self.repo, inputs),
                        jobs=jobs, created_utc=now(),
                        hardware_acceptance='Review matching raw native chain, original lifetime retirement and offline integrity; no GPU grant inferred')
        if trial_profile in STOLEN_PREINIT:manifest['stolen_progress_version']=1
        if trial_profile == EDP_BASELINE:
            manifest['live_ggtt_version'] = 4
        if trial_profile in EDP_SPAN_PROFILES:
            manifest['span_handoff_version'] = 3 if trial_profile == EDP_SPAN_DRAIN else 2
        if trial_profile == EDP_ALIAS_FLIP:
            manifest['alias_flip_version'] = ALIAS_FLIP_VERSION
        if trial_profile in EDP_PEER_PROFILES:
            manifest['peer_dma_boot_version'] = PEER_DMA_BOOT_VERSION
        if trial_profile in GT_FLUSH_PROFILES:
            from workflow.gt_range import FLUSH_RECEIPTS
            manifest.update(FLUSH_RECEIPTS)
            if trial_profile in GT_PARK_PROFILES:
                manifest['park_upper_version'] = 1
            if trial_profile == GT_PARK_DRAIN:
                manifest['park_dma_version'] = 4
                manifest['park_report_version'] = 15
        if trial_profile==FIRMWARE_IMPORT:
            manifest.update(owned_page_slot=12291, owned_page_version=4)
        self.frozen(manifest)
        directory = self.store / 'runs' / name
        if not re.fullmatch(r'[A-Za-z0-9][A-Za-z0-9_.-]{0,79}', name):
            raise ValueError('Invalid run name')
        directory.mkdir(parents=True, exist_ok=False)
        atomic(directory / 'manifest.json', manifest)
        self.save(directory, dict(phase='NEW', manifest_sha256=sha(directory / 'manifest.json'),
                                source=manifest['source'], status='pending', events=[]))
        return name

    def begin(self, directory, state, action):
        state['intent'] = action
        state['events'].append(dict(action=action, at=now(), status='STARTED'))
        self.save(directory, state)  # side-effect intent is durable before any operation

    def finish(self, directory, state, phase, **values):
        state.update(values, phase=phase, intent=None, status=values.get('status', 'pending'))
        state['events'].append(dict(phase=phase, at=now(), status='COMPLETE'))
        self.save(directory, state)

    def jobs(self, directory, manifest, state, level):
        receipts = state.setdefault('validation', {})
        for job in manifest['jobs'][level]:
            self.frozen(manifest)
            # Qualification deliberately reruns the complete suite for the frozen
            # candidate. A successful receipt in THIS run makes resume idempotent.
            slot = level + '/' + job['name']
            if slot in receipts:
                saved = receipts[slot]
                log = directory / 'logs' / (level + '-' + job['name'] + '.log')
                if sha(log) != saved['log_sha256'] or (job['outputs'] and files(self.repo, job['outputs']) != saved['outputs']):
                    raise ValueError('Completed validation output changed: ' + slot)
                continue
            result = self.cache.run(job, self.repo, directory / 'logs' / (level + '-' + job['name'] + '.log'),
                                    fresh=level == 'qualification')
            receipts[slot] = result
            self.save(directory, state)

    def privileged(self, manifest, argv, log=None):
        kwargs = dict(cwd=self.repo, check=True, timeout=600)
        if log:
            with Path(log).open('wb') as stream:
                subprocess.run([*manifest['unit']['privilege'], *map(str, argv)], stdout=stream,
                               stderr=subprocess.STDOUT, **kwargs)
        else:
            subprocess.run([*manifest['unit']['privilege'], *map(str, argv)], **kwargs)

    def media(self, directory, manifest, returning=False):
        dest = directory / ('returned' if returning else 'before')
        self.privileged(manifest, [sys.executable, 'tools/device_workflow.py', '--store', self.store,
            '_media', '--run', directory.name, '--returning' if returning else '--before'])
        return json.loads((dest / 'snapshot.json').read_text())

    def grub_text(self, manifest):
        # Ubuntu can protect this one recovery configuration with mode0600.
        # Keep the agent/VM/PipeWire user context; use the approved helper only
        # for the fixed read, then run every original recovery assertion.
        path = Path('/boot/grub/grub.cfg')
        try:
            return path.read_text()
        except PermissionError:
            return subprocess.check_output([*manifest['unit']['privilege'],
                'cat', '--', str(path)], cwd=self.repo, text=True, timeout=30)

    def guard(self, manifest, state, *, installed=False, armed=False):
        unit = manifest['unit']
        if Path('/sys/class/dmi/id/product_name').read_text().strip() != unit['model']:
            raise ValueError('Local hardware model changed')
        if Path('/sys/firmware/efi/fw_platform_size').read_text().strip() != '64':
            raise ValueError('Requires EFI64 Ubuntu recovery')
        if Path(unit['ac_path']).read_text().strip() != '1':
            raise ValueError('Connect AC before an automated trial')
        base = Path('/boot/efi/EFI/srvros')
        boot = json.loads((base / 'state.json').read_text())
        if boot['previous'] != unit['recovery']:
            raise ValueError('Installed recovery changed')
        expected = state.get('release') if installed else state.get('prior_current', boot['current'])
        if boot['current'] != expected:
            raise ValueError('Installed current release changed')
        for release in set([boot['current'], unit['recovery'], *unit['protected_releases']]):
            if verify(base / release, release) != verify(Path(unit['payload_bank']) / release, release):
                raise ValueError('Installed/banked payload mismatch: ' + release)
        text = self.grub_text(manifest)
        check_ubuntu_default(Path('/etc/default/grub').read_text(), text)
        for role, release in (('current', boot['current']), ('previous', unit['recovery'])):
            if 'srvros-' + role not in text or ('/EFI/srvros/' + release + '/loader/BOOTX64.EFI').lower() not in text.lower():
                raise ValueError('GRUB recovery/current target mismatch')
        self.privileged(manifest, ['grub-script-check', '/boot/grub/grub.cfg'])
        output = subprocess.check_output([*unit['privilege'], 'grub-editenv', '/boot/grub/grubenv', 'list'], text=True)
        pending = [line for line in output.splitlines() if line.startswith('next_entry=') and line != 'next_entry=']
        if pending != (['next_entry=srvros-current'] if armed else []):
            raise ValueError('Unexpected GRUB one-shot state')
        return boot

    def stage(self, directory, manifest, state):
        subprocess.run([sys.executable, 'tools/hardware_boot.py', 'stage', '--laptop-probe-volume',
                        manifest['unit']['volume'], PROFILES[manifest['profile']]], cwd=self.repo, check=True)
        release = (self.repo / 'build/hardware-boot/latest').read_text().strip()
        self.adopt_stage(directory, manifest, state, release)

    def candidate(self, state):
        stage = Path(state['stage'])
        if (sha(stage / 'manifest.json') != state['manifest_digest'] or
                verify(stage, state['release']) != verify(Path(state['payload_bank']), state['release'])):
            raise ValueError('Frozen staged/banked payload changed')

    def quiet(self, state):
        subprocess.run(['wpctl', 'set-volume', '@DEFAULT_AUDIO_SINK@', '1%'], check=True)
        if command(['wpctl', 'get-volume', '@DEFAULT_AUDIO_SINK@']) != 'Volume: 0.01':
            raise ValueError('Cannot verify 1% host volume')
        # This profile is silent and its exact recipe forbids enabling HDA.
        if 'srvros.audio=hda' in state['recipe'].split():
            raise ValueError('This automated profile must be silent')

    def adopt_stage(self, directory, manifest, state, release):
        if not RELEASE_RE.fullmatch(release):
            raise ValueError('Invalid exact release')
        stage = self.repo / 'build/hardware-boot' / release
        payload = verify(stage, release)
        if payload['git_head'] != manifest['source'] or payload['git_dirty']:
            raise ValueError('Staged payload is not the frozen source')
        if manifest['profile']==SUBMISSION_GUARD and not payload['config_version'].startswith('ram-usb-v16-intel-stolen-'):
            raise ValueError('Unexpected submission guard payload')
        if manifest['profile']==FIRMWARE_IMPORT and not payload['config_version'].startswith('ram-usb-v15-intel-stolen-'):
            raise ValueError('Expected the firmware interval import payload')
        if manifest['profile']==PRIVATE_RANGE and not payload['config_version'].startswith('ram-usb-v14-intel-stolen-'):
            raise ValueError('Expected the independent GGTT range payload')
        if manifest['profile']==SCANOUT_APERTURE and not payload['config_version'].startswith('ram-usb-v13-intel-stolen-'):
            raise ValueError('Expected the aperture exclusion payload')
        if (manifest['profile'] in GT_DISPLAY_WIRES or manifest['profile'] in EDP_PROFILES or manifest['profile'] in (PREPARE_GAM,SCANOUT_APERTURE,PRIVATE_RANGE,FIRMWARE_IMPORT,SUBMISSION_GUARD)) and payload.get('source_bound') is not True:
            raise ValueError('Range payload release does not bind the frozen source')
        if payload.get('stolen_progress_version')!=manifest.get('stolen_progress_version'):
            raise ValueError('Staged progress contract differs from frozen manifest')
        if payload.get('span_handoff_version') != manifest.get('span_handoff_version'):
            raise ValueError('Staged span handoff contract differs from frozen manifest')
        if payload.get('alias_flip_version') != manifest.get('alias_flip_version'):
            raise ValueError('Staged alias flip contract differs from frozen manifest')
        if payload.get('peer_dma_boot_version') != manifest.get('peer_dma_boot_version'):
            raise ValueError('Staged pre-driver peer DMA contract differs from frozen manifest')
        park_contract = GT_PARK_PROFILES.get(manifest['profile'])
        if park_contract and payload.get('software_park_version') != manifest.get('park_report_version', park_contract[0]):
            raise ValueError('Staged software park contract differs from frozen manifest')
        if manifest['profile'] == GT_PARK_DRAIN and payload.get('park_dma_version', 1) != manifest['park_dma_version']:
            raise ValueError('Staged remapper receipt differs from frozen manifest')
        recipe = next(line.split('cmdline:', 1)[1].strip() for line in (stage / 'limine.conf').read_text().splitlines() if 'cmdline:' in line)
        recipe_parser, _, _ = trial_parsers(manifest['profile'])
        if recipe_parser(recipe) != dict(release=release, volume=manifest['unit']['volume']):
            raise ValueError('Staged recipe does not match the exact run/USB')
        bank = Path(manifest['unit']['payload_bank']) / release
        if not bank.exists():
            from workflow.media import durable_copy
            bank.parent.mkdir(parents=True, exist_ok=True)
            durable_copy(stage, bank, sparse_initramfs=True)
        if verify(bank, release) != payload:
            raise ValueError('Payload bank mismatch')
        if payload.get('efi_trace_version') == 1:
            state['efi_trace_version'] = 1
            if payload.get('efi_eg2_clients') == 1:
                state['efi_eg2_clients'] = True
            if payload.get('efi_eg2_panel') == 1:
                state['efi_eg2_panel'] = True
            if payload.get('efi_gop_routes') == 1:
                state['efi_gop_routes'] = True
            if payload.get('efi_display_branch') == 1:
                state['efi_display_branch'] = True
            if payload.get('efi_protocol_inventory') == 1:
                state['efi_protocol_inventory'] = True
            if payload.get('efi_plane_layout') == 1:
                state['efi_plane_layout'] = True
            if payload.get('efi_scanout_span') == 1:
                state['efi_scanout_span'] = True
            if payload.get('peer_dma_version') in (1, 2):
                state['peer_dma_version'] = payload['peer_dma_version']
            if payload.get('bcs_stop_version') == 1:
                state['bcs_stop_version'] = 1
            if payload.get('peer_stop_version') == 1:
                state['peer_stop_version'] = 1
            if payload.get('gt_arbiter_version') == 1:
                state['gt_arbiter_version'] = 1
            if payload.get('software_park_version') in range(1, 16):
                state['software_park_version'] = payload['software_park_version']
            if payload.get('park_timing_file_version') == 1:
                state['park_timing_file_version'] = 1
            if payload.get('pipe_writer_version') == 1:
                state['pipe_writer_version'] = 1
            if payload.get('scanout_backing_guard_version') in (1, 2):
                state['scanout_backing_guard_version'] = payload['scanout_backing_guard_version']
            if payload.get('boot_surface_owner_version') in (1, 2):
                state['boot_surface_owner_version'] = payload['boot_surface_owner_version']
            if payload.get('idle_policy_version') == 1:
                state['idle_policy_version'] = 1
            if payload.get('cold_rc6_version') in (1, 2, 3):
                state['cold_rc6_version'] = payload['cold_rc6_version']
        if AIR_PEER in payload['sha256']:
            state['air_peer_preparation'] = True
            if payload.get('air_peer_transition_version') == 1:
                state['air_peer_transition_version'] = 1
            if payload.get('air_peer_audit_version') in (1, 2, 3):
                state['air_peer_audit_version'] = payload['air_peer_audit_version']
            if payload.get('air_peer_route_version') == 1:
                state['air_peer_route_version'] = 1
            if payload.get('air_peer_lifetime_version') == 1:
                state['air_peer_lifetime_version'] = 1
            if payload.get('air_peer_clone_version') == 1:
                state['air_peer_clone_version'] = 1
            if payload.get('air_peer_graphics_transition_version') == 1:
                state['air_peer_graphics_transition_version'] = 1
        state.update(release=release, stage=str(stage), manifest_digest=sha(stage / 'manifest.json'), recipe=recipe,
                     payload_bank=str(bank))

    def vm(self, directory, state):
        staged_manifest = json.loads((Path(state['stage']) / 'manifest.json').read_text())
        display_args = ['--probe-no-framebuffer'] if staged_manifest['config_version'].startswith(EDP_CONFIGS) else []
        if 'loader/AIRBOOT.EFI' in staged_manifest['sha256'] or AIR_PEER in staged_manifest['sha256']:
            display_args += ['--ubuntu-efi', '/boot/efi/EFI/ubuntu']
        cases = [('save-return', []), ('missing-workspace', ['--probe-missing-workspace'])]
        if state.get('air_peer_preparation') and state.get('efi_trace_version') == 1:
            cases.append(('missing-peer-helper', ['--probe-missing-workspace', '--efi-probe-fault', 'missing-helper']))
        if staged_manifest.get('efi_config_handoff') == 1:
            for fault in ('missing-acpi', 'missing-acpi-vector'):
                cases.append((fault, ['--probe-missing-workspace', '--efi-probe-fault', fault]))
        for name, extra in cases:
            receipt = directory / ('vm-' + name + '.json')
            if receipt.is_file():
                saved = json.loads(receipt.read_text())
                from workflow.media import tree
                if (saved['release'] != state['release'] or sha(Path(saved['log'])) != saved['log_sha256']
                        or tree(Path(saved['output'])) != saved['artifacts']):
                    raise ValueError('Exact-stage VM receipt changed')
                continue
            attempt = len(list(directory.glob('vm-' + name + '-*')))
            output = directory / ('vm-' + name + '-' + str(attempt))
            log = directory / ('vm-' + name + '-' + str(attempt) + '.log')
            with log.open('wb') as stream:
                subprocess.run([sys.executable, 'tools/hardware_boot_smoke.py', '--release', state['release'],
                    '--output-dir', str(output), '--probe-check', '--workspace-table', 'mbr', *display_args, *extra], cwd=self.repo,
                    stdout=stream, stderr=subprocess.STDOUT, check=True, timeout=360)
            from workflow.artifacts import archive_image
            from workflow.media import tree
            for image in output.glob('*.exfat'):
                archive_image(image)
            atomic(receipt, dict(release=state['release'], log=str(log), log_sha256=sha(log),
                                output=str(output), artifacts=tree(output),
                                manifest_sha256=state['manifest_digest'], native_acceptance=False))
        atomic(directory / 'vm.json', dict(status='PASS', release=state['release'],
               manifest_sha256=state['manifest_digest'], native_acceptance=False))

    def advance(self, run, through='QUALIFIED'):
        directory, manifest, state = self.load(run)
        if through not in PHASES[1:7]:
            raise ValueError('advance target must be VALIDATED through BOOT_REQUESTED')
        if state['phase'] not in PHASES:
            raise ValueError('Run is already closed')
        if state.get('intent') and state['intent'] not in ('validate', 'qualify'):
            raise ValueError('Interrupted side effect needs explicit reconcile: ' + state['intent'])
        while PHASES.index(state['phase']) < PHASES.index(through):
            self.frozen(manifest)
            phase = state['phase']
            if phase not in ('NEW', 'VALIDATED'):
                self.candidate(state)
            action = dict(NEW='validate', VALIDATED='stage', STAGED='qualify', QUALIFIED='install',
                          INSTALLED='arm', ARMED='reboot')[phase]
            self.begin(directory, state, action)
            try:
                if action == 'validate':
                    self.jobs(directory, manifest, state, 'development')
                    self.finish(directory, state, 'VALIDATED')
                elif action == 'stage':
                    self.stage(directory, manifest, state)
                    self.finish(directory, state, 'STAGED')
                elif action == 'qualify':
                    # Fail exact-stage VM/setup errors before long host matrices;
                    # verify the same receipts again before qualification ends.
                    self.vm(directory, state)
                    self.jobs(directory, manifest, state, 'qualification')
                    self.vm(directory, state)
                    self.finish(directory, state, 'QUALIFIED')
                elif action == 'install':
                    boot = self.guard(manifest, state)
                    state.update(host_boot_id=boot_id(), prior_current=boot['current'])
                    self.save(directory, state)
                    self.media(directory, manifest)
                    self.privileged(manifest, [sys.executable, 'tools/hardware_boot.py', 'install',
                                             '--release', state['release'], '--keep-previous'], directory / 'install.log')
                    self.guard(manifest, state, installed=True)
                    self.finish(directory, state, 'INSTALLED')
                elif action == 'arm':
                    self.guard(manifest, state, installed=True)
                    self.privileged(manifest, ['grub-reboot', 'srvros-current'])
                    self.guard(manifest, state, installed=True, armed=True)
                    self.finish(directory, state, 'ARMED')
                else:
                    if boot_id() != state['host_boot_id']:
                        raise ValueError('Host boot changed before reboot request')
                    self.guard(manifest, state, installed=True, armed=True)
                    self.media(directory, manifest)  # fresh offline checks and file/session baseline
                    if state.get('efi_trace_version') == 1:
                        trace = air_efi_trace.read(Path('/boot/efi/EFI/srvros'), state['release'],
                                                   peer=state.get('air_peer_preparation', False))
                        if trace['probe'] or trace['grub'] != 'prepared':
                            raise ValueError('EFI progress seed already used')
                        state['efi_trace_nonce'] = trace['nonce']
                        atomic(directory/'efi-before.json', trace)
                    self.quiet(state)
                    self.finish(directory, state, 'BOOT_REQUESTED', status='awaiting native return')
                    os.sync()
                    self.privileged(manifest, ['systemctl', 'reboot', '-i', '--no-block'])
            except BaseException as error:
                state.update(status='FAILED', error=str(error))
                self.save(directory, state)
                if action in ('arm', 'reboot'):
                    self.privileged(manifest, ['grub-editenv', '/boot/grub/grubenv', 'unset', 'next_entry'])
                    state.update(intent='reconcile', status='FAILED one-shot cleared')
                    self.save(directory, state)
                raise
        return state

    def collect(self, run):
        directory, manifest, state = self.load(run)
        if state['phase'] == 'COLLECTED':
            return state
        if state['phase'] != 'BOOT_REQUESTED' or boot_id() == state['host_boot_id']:
            raise ValueError('No matching physical return to collect')
        # Collection can survive docs-only commits, but code changes need an explicit
        # reviewed migration. Startup must never execute a newly edited collector.
        if files(self.repo, manifest['inputs']) != manifest['input_hashes']:
            raise ValueError('Collector/source changed; archive raw evidence and review migration')
        self.begin(directory, state, 'collect')
        try:
            if state.get('efi_trace_nonce'):
                base = Path('/boot/efi/EFI/srvros')
                try:
                    blobs = []
                    for name in (air_efi_trace.GRUB, air_efi_trace.PROBE):
                        blob = (base/name).read_bytes()
                        atomic(directory/name, blob)
                        blobs.append(blob)
                    trace = air_efi_trace.decode(*blobs, state['release'], state['efi_trace_nonce'],
                                                 peer=state.get('air_peer_preparation', False))
                except (OSError, ValueError) as error:
                    trace = dict(error=str(error), release=state['release'])
                atomic(directory/'efi-returned.json', trace)
            after = self.media(directory, manifest, returning=True)
            if len(after['new_sessions']) != 1:
                raise ValueError('Expected one new session; raw evidence preserved')
            session = after['new_sessions'][0]
            logs = directory / 'returned' / ('raw-' + session)
            progress_name='stolen-progress.log'
            if progress_name in after.get('raw',{}).get(session,{}):
                if manifest['profile'] not in STOLEN_PROGRESS or manifest.get('stolen_progress_version')!=1:
                    raise ValueError('Unexpected progress journal for frozen profile')
                from intel_stolen_scanout import stolen_progress
                progress=stolen_progress((logs/progress_name).read_text(),state['recipe'])
                atomic(directory/'returned/stolen-progress.json',progress)
            parsed = json.loads((directory / 'returned/parsed.json').read_text())
            row, = [row for row in parsed['report']['sessions'] if row['session'] == session]
            if row['releases'] != [state['release']] or not row['exit_snapshot_present']:
                raise ValueError('Missing matching release/exit marker; not a pass')
            logs = directory / 'returned' / ('raw-' + session)
            if state.get('efi_trace_nonce'):
                lines = (logs/'boot.log').read_text().splitlines()
                summary = 'intel-peer-efi-preparation: ' if state.get('air_peer_preparation') else 'intel-efi-import: '
                checkpoints = [line for line in lines if line.startswith(summary)]
                trace['session'] = session
                trace['kernel_import'] = checkpoints[0] if len(checkpoints) == 1 else 'unavailable'
                transport = [line for line in lines if line.startswith('intel-efi-transport: ')]
                if transport:
                    trace['kernel_transport'] = transport[0] if len(transport) == 1 else 'ambiguous'
                    trace['kernel_slots'] = [line for line in lines if line.startswith('intel-efi-imported-slot: ')]
                if state.get('efi_display_branch') and trace.get('gop_routes'):
                    trace['display_branch'] = air_efi_trace.verify_branch(trace['gop_routes'], blobs[1], '\n'.join(lines))
                atomic(directory/'efi-returned.json', trace)
            expected_raw={'boot.log','session-a.log','exit.log'}
            if manifest.get('stolen_progress_version')==1:expected_raw.add('stolen-progress.log')
            if state.get('park_timing_file_version')==1:
                from intel_gt_park import TIMING_FILE, verify_timing_file
                expected_raw.add(TIMING_FILE)
            if set(after['raw'][session]) != expected_raw:
                raise ValueError('Unexpected raw files for the frozen profile')
            before = json.loads((directory / 'before/snapshot.json').read_text())
            added = set(after['files']) - set(before['files'])
            if added != {f'srvros-work/Logs/{session}/{name}' for name in after['raw'][session]}:
                raise ValueError('Unexpected new USB files outside matching session')
            for name in after['raw'][session]:
                options = [line for line in (logs / name).read_text().splitlines()
                           if line.startswith('laptop-capture: boot options=')]
                if options != ['laptop-capture: boot options=' + state['recipe']]:
                    raise ValueError('Raw session recipe differs from the frozen stage')
            if state.get('park_timing_file_version')==1:
                verify_timing_file((logs / TIMING_FILE).read_bytes(), (logs / 'exit.log').read_bytes())
            exit_prefix_bytes = 0
            if manifest['profile'] in GT_FLUSH_PROFILES:
                from workflow.media import gt_exit_transcript
                pre, text, exit_prefix_bytes = gt_exit_transcript(logs)
            else:
                text, pre = (logs / 'exit.log').read_text(), (logs / 'session-a.log').read_text()
            _, native_parser, verify_checkpoint = trial_parsers(manifest['profile'])
            if not verify_checkpoint(pre, text, native=True):
                raise ValueError('Native checkpoint mismatch')
            native = native_parser(text)
            if manifest.get('alias_flip_version') and native.get('version') != manifest['alias_flip_version']:
                raise ValueError('Native alias flip differs from frozen receipt version')
            if manifest.get('peer_dma_boot_version') and native.get('version') != manifest['peer_dma_boot_version']:
                raise ValueError('Native peer DMA boot differs from frozen receipt version')
            if manifest.get('wire_version') is not None and native.get('version') != manifest['wire_version']:
                raise ValueError('Native receipt differs from frozen wire version')
            if 'independent_slot' in manifest and native.get('range',{}).get('independent_slot',{}).get('slot') != manifest['independent_slot']:
                raise ValueError('Missing independent slot requester evidence')
            if 'slot_backing_version' in manifest and native.get('range',{}).get('slot_backing',{}).get('v') != manifest['slot_backing_version']:
                raise ValueError('Missing DMA backing and submission-port receipt')
            if 'slot_widi_version' in manifest and native.get('range',{}).get('widi_guard',{}).get('v') != manifest['slot_widi_version']:
                raise ValueError('Missing slot WiDi programming guard receipt')
            if 'range_version' in manifest and native.get('range',{}).get('summary',{}).get('v') != manifest['range_version']:
                raise ValueError('Native range and WiDi clock observations differ from frozen profile')
            if 'command_slots_version' in manifest and native.get('range',{}).get('command_slots',{}).get('v') != manifest['command_slots_version']:
                raise ValueError('Missing command-page reset handoff receipt')
            if 'slot_reopened_version' in manifest and native.get('range',{}).get('reopened_pte',{}).get('v') != manifest['slot_reopened_version']:
                raise ValueError('Missing requester queue handoff receipt')
            if 'driver_range_version' in manifest:
                driver_range = native.get('flush', {}).get('boot_page_preflight', {}).get('driver_range', {})
                if ((driver_range or native.get('diagnostic_complete')) and
                        driver_range.get('summary', {}).get('v') != manifest['driver_range_version']):
                    raise ValueError('Missing driver range traffic receipt')
                if 'driver_range_reopen_version' in manifest and native.get('diagnostic_complete'):
                    reopened = driver_range.get('reopened', {})
                    if reopened.get('raw', {}).get('v') != manifest['driver_range_reopen_version']:
                        raise ValueError('Missing slot 16385 reopen receipt')
                if 'driver_range_readers_version' in manifest and native.get('diagnostic_complete'):
                    if driver_range.get('readers', {}).get('raw', {}).get('v') != manifest['driver_range_readers_version']:
                        raise ValueError('Missing slot 16385 reader census')
            if 'owned_page_slot' in manifest and native.get('owned_page',{}).get('slot') != manifest['owned_page_slot']:
                raise ValueError('Missing independent page receipt for this stage')
            if 'owned_page_version' in manifest and native.get('owned_page',{}).get('v') != manifest['owned_page_version']:
                raise ValueError('Missing target aperture guard evidence')
            if 'live_ggtt_version' in manifest and native.get('diagnostic_complete'):
                if native.get('live_ggtt', {}).get('survey', {}).get('v') != manifest['live_ggtt_version']:
                    raise ValueError('Missing whole-table live scanout census')
            if 'span_handoff_version' in manifest:
                if native['span_handoff']['raw']['v'] != manifest['span_handoff_version']:
                    raise ValueError('Native span handoff differs from frozen profile')
            native_complete = bool(native['complete'] and native['native_complete'])
            diagnostic_complete = bool(((manifest['profile'] in STOLEN_WIRES and native.get('diagnostic_stolen')) or (manifest['profile']=='intel-bcs-context-v46' and native.get('diagnostic_context')) or (manifest['profile']=='intel-gt-arena-v45' and native.get('diagnostic_arena')) or (manifest['profile']=='intel-gt-memory-v44' and native.get('diagnostic_memory')) or (manifest['profile']=='intel-gt-range-v56' and native.get('diagnostic_range')) or (manifest['profile']=='intel-gt-primary-v57' and native.get('diagnostic_primary')) or (manifest['profile']=='intel-gt-aux-v58' and native.get('diagnostic_aux')) or (manifest['profile'] in GT_FLUSH_PROFILES and native.get('diagnostic_flush')) or (manifest['profile']=='intel-gt-seconds-v42' and native.get('diagnostic_seconds')) or (manifest['profile']=='intel-gt-practical-v43' and native.get('diagnostic_practical'))) and native.get('diagnostic_complete'))
            if manifest['profile'] in (*EDP_PROFILES, PREPARE_GAM):
                diagnostic_complete = native['diagnostic_complete']
            if state.get('air_peer_preparation'):
                preparation = native.get('peer_boot', {}).get('efi_preparation', {})
                diagnostic_complete = diagnostic_complete and preparation.get('matched') == 1
                if state.get('efi_trace_nonce'):
                    diagnostic_complete = (diagnostic_complete and trace.get('grub') == 'returned' and
                                           trace.get('probe') == dict(entered=True, stage='publish', outcome='ok'))
                if diagnostic_complete and state.get('air_peer_transition_version') == 1:
                    samples = trace.get('peer_registers', {})
                    sample = samples.get('initial', {})
                    transition = native['peer_boot'].get('efi_transition', {})
                    diagnostic_complete = bool(transition and sample == samples.get('closing') and
                        sample.get('status') == transition['efi_status'] and
                        sample.get('root') == native['peer_boot']['root'] and
                        sample.get('irta') == transition['efi_irta'])
                if diagnostic_complete and state.get('air_peer_audit_version') in (1, 2, 3):
                    audits = trace.get('peer_audit', {})
                    initial = audits.get('initial', {})
                    diagnostic_complete = (initial.get('state') == 'complete' and initial == audits.get('closing') and
                                           initial.get('version', 1) == state['air_peer_audit_version'])
                if diagnostic_complete and state.get('air_peer_route_version') == 1:
                    routes = trace.get('peer_routes', {})
                    initial = routes.get('initial', {})
                    diagnostic_complete = (initial == routes.get('closing') and
                                           initial.get('state') in ('disabled', 'absent-bus', 'observed') and
                                           initial.get('peer_context') is not None and
                                           initial['pci_ids'][0] == 0x16268086 and None not in initial['pci_ids'])
                if diagnostic_complete and state.get('air_peer_lifetime_version') == 1:
                    samples = trace.get('peer_lifetime', {})
                    initial = samples.get('initial', {})
                    imported = native['peer_boot'].get('efi_lifetime', {})
                    diagnostic_complete = bool(initial and initial == samples.get('closing') and
                                               all(imported.get(key) == value for key, value in initial.items()))
                if diagnostic_complete and state.get('air_peer_clone_version') == 1:
                    clone = trace.get('peer_clone', {})
                    imported = native['peer_boot'].get('efi_clone', {})
                    diagnostic_complete = bool(clone and imported.get('v') == 1 and imported.get('authority') == 0 and
                                               all(imported.get(key) == value for key, value in clone.items()))
                if state.get('air_peer_graphics_transition_version') == 1:
                    graphics = native.get('peer_boot', {}).get('efi_graphics', {})
                    diagnostic_complete = (diagnostic_complete and graphics.get('samples') == 3 and
                                           graphics.get('efi_mmio') == graphics.get('kernel_mmio') == 1)
            if state.get('efi_eg2_clients'):
                eg2 = trace.get('eg2_clients', {}) if state.get('efi_trace_nonce') else {}
                diagnostic_complete = diagnostic_complete and eg2.get('state') == 'observed'
            if state.get('efi_eg2_panel'):
                panel = trace.get('eg2_panel', {}) if state.get('efi_trace_nonce') else {}
                diagnostic_complete = diagnostic_complete and panel.get('state') == 'observed'
            if state.get('efi_gop_routes'):
                routes = trace.get('gop_routes') if state.get('efi_trace_nonce') else None
                diagnostic_complete = diagnostic_complete and routes is not None
            if state.get('efi_display_branch'):
                diagnostic_complete = diagnostic_complete and bool(trace.get('display_branch')) and len(native['flush'].get('prepare_messages', [])) == 5
            if state.get('efi_protocol_inventory'):
                inventory = native.get('range', {}).get('efi_handoff', {}).get('protocol_inventory')
                if inventory is not None:
                    if inventory['branch'] != trace.get('display_branch'):
                        raise ValueError('USB firmware protocol inventory differs from the ESP branch')
                    if (inventory['handles']['eg2_driver'] and
                            trace.get('eg2_clients', {}).get('core_drivers') != 1):
                        raise ValueError('CoreEG2 protocol inventory lacks a uniquely bound driver')
                diagnostic_complete = diagnostic_complete and inventory is not None
            if state.get('efi_plane_layout'):
                layout = native.get('range', {}).get('efi_handoff', {}).get('plane_layout', {})
                diagnostic_complete = diagnostic_complete and layout.get('matched') == 1
            if state.get('efi_scanout_span'):
                span = native.get('range', {}).get('efi_handoff', {}).get('scanout_span', {})
                diagnostic_complete = diagnostic_complete and span.get('checks') == 3
            if state.get('peer_dma_version') in (1, 2):
                observed_range = native.get('range', {})
                peers = observed_range.get('peer_dma', [])
                diagnostic_complete = diagnostic_complete and [(p['v'], p['state']) for p in peers] == [(1, 3), (1, 3)]
                if state['peer_dma_version'] == 2:
                    protection = observed_range.get('peer_protection', [])
                    diagnostic_complete = diagnostic_complete and [(p['v'], p['complete']) for p in protection] == [(1, 1), (1, 1)]
            if state.get('bcs_stop_version'):
                stop = native['flush'].get('bcs_stop', {})
                diagnostic_complete = diagnostic_complete and stop.get('v') == 1 and stop.get('verified') == 1 and bool(native['flush'].get('stop_messages'))
            if state.get('peer_stop_version'):
                peer_stop = native['flush'].get('peer_stop', {})
                diagnostic_complete = diagnostic_complete and peer_stop.get('complete', False)
            if state.get('gt_arbiter_version'):
                diagnostic_complete = diagnostic_complete and len(native['flush'].get('arbiter', [])) == 2
            if state.get('software_park_version'):
                park = native['flush'].get('park', {})
                if manifest.get('park_pin_version') and park.get('frames') and (
                        park.get('pinned_pipe', {}).get('v') != manifest['park_pin_version']):
                    raise ValueError('Missing original framebuffer pin evidence for park packets')
                if manifest.get('park_upper_version'):
                    diagnostic_complete = diagnostic_complete and park.get('upper', {}).get('complete', False)
                if manifest.get('park_dma_version'):
                    dma = park.get('dma', {})
                    if dma.get('summary', {}).get('v') != manifest['park_dma_version']:
                        raise ValueError('Native remapper receipt differs from frozen manifest')
                    diagnostic_complete = diagnostic_complete and dma.get('acknowledged_under_hold', False)
                diagnostic_complete = (diagnostic_complete and park.get('complete', False) and
                                       park['summary']['v'] == state['software_park_version'])
            if state.get('pipe_writer_version'):
                writer = native['flush'].get('pipe_writer', {})
                diagnostic_complete = (diagnostic_complete and writer.get('complete', False) and
                                       writer['summary']['v'] == state['pipe_writer_version'])
            if state.get('scanout_backing_guard_version'):
                backing_guard = native['range'].get('scanout_backing_guard', {})
                diagnostic_complete = (diagnostic_complete and backing_guard.get('closed') == 1 and
                                       backing_guard.get('v') == state['scanout_backing_guard_version'] and
                                       (backing_guard['v'] == 1 or backing_guard.get('driver_exclusions') == 2))
            if state.get('boot_surface_owner_version'):
                surface = native['flush'].get('boot_surface_owner', {})
                diagnostic_complete = (diagnostic_complete and surface.get('v') == state['boot_surface_owner_version'] and
                                       surface['cpu_guard'] == surface['closed'] == surface['returned'] == 1)
            if state.get('idle_policy_version'):
                diagnostic_complete = diagnostic_complete and len(native['flush'].get('idle_policy', [])) == 2
            if state.get('cold_rc6_version'):
                cold = native['flush'].get('cold_rc6', {})
                version = state['cold_rc6_version']
                diagnostic_complete = (diagnostic_complete and cold.get('version') == version
                                       and len(cold.get('samples', [])) == {1: 4, 2: 8, 3: 9}[version])
            self.guard(manifest, state, installed=True, armed=False)
            report = dict(status='COLLECTED_DIAGNOSTIC_REVIEW_REQUIRED' if diagnostic_complete else 'COLLECTED_REVIEW_REQUIRED' if native_complete else 'COLLECTED_INCOMPLETE_REVIEW_REQUIRED', diagnostic_complete=diagnostic_complete,native_complete=native_complete, source=manifest['source'], release=state['release'],
                          session=session, parser_source=command(['git', 'rev-parse', 'HEAD'], self.repo),
                          raw_manifest=after['raw'][session], native=native, offline_integrity='PASS',
                          native_acceptance=False, physical_tearfree=False)
            if exit_prefix_bytes:
                report['exit_prefix_bytes'] = exit_prefix_bytes
                report['parser_input_sha256'] = hashlib.sha256(text.encode()).hexdigest()
            if state.get('efi_eg2_clients'):
                report['efi_eg2_clients'] = eg2 or dict(state='missing')
            if state.get('efi_eg2_panel'):
                report['efi_eg2_panel'] = panel or dict(state='missing')
            if state.get('efi_gop_routes'):
                report['efi_gop_routes'] = routes or dict(state='missing')
            if state.get('efi_display_branch'):
                report['display_branch'] = trace.get('display_branch', 0)
            atomic(directory / 'report.json', report)
            status='review read-only census; native ownership withheld' if manifest['profile'] in STOLEN_WIRES and diagnostic_complete else 'review wide-policy diagnostic; original timing acceptance withheld' if diagnostic_complete else 'review full retirement and scope before acceptance' if native_complete else 'incomplete native chain; review retained failure'
            if manifest['profile'] in STOLEN_WIRES and not diagnostic_complete:
                status='census refused at '+native['failure_stage']+'; incomplete, no ownership acceptance'
                report['failure_stage']=native['failure_stage'];atomic(directory/'report.json',report)
            if manifest['profile'] in EDP_PROFILES and diagnostic_complete:
                status = ('review isolated native display-cycle result' if manifest['profile'] != EDP_BASELINE
                          else 'review inherited PHY/CRC baseline; restoration and takeover pending')
            self.finish(directory, state, 'COLLECTED', status=status, session=session)
        except BaseException as error:
            state.update(status='FAILED_OR_INCOMPLETE', error=str(error))
            self.save(directory, state)
            raise
        return state

    def close(self, run, proof=None, reject=False):
        directory, manifest, state = self.load(run)
        if reject and state['phase'] == 'BOOT_REQUESTED':
            if (state.get('status') != 'FAILED_OR_INCOMPLETE' or state.get('intent') != 'collect'
                    or state.get('host_boot_id') == boot_id()):
                raise ValueError('Collect the physical return before rejecting an unmatched boot')
            before = json.loads((directory / 'before/snapshot.json').read_text())
            after = json.loads((directory / 'returned/snapshot.json').read_text())
            offline = json.loads((directory / 'returned/offline.json').read_text())
            original = set(before['sessions'])
            sessions = set(after['sessions'])
            new = sorted(sessions - original)
            if (offline.get('status') != 'PASS' or offline.get('unmounted') is not True
                    or before['volume'] != manifest['unit']['volume'] or after['volume'] != before['volume']
                    or offline['device'] != after['device'] or not original <= sessions
                    or after['new_sessions'] != new or set(after['raw']) != set(new) or len(new) == 1):
                raise ValueError('Physical return lacks a verified empty or ambiguous session inventory')
            if new:
                from workflow.media import tree
                for session in new:
                    raw = directory/'returned'/('raw-' + session)
                    if raw.is_symlink() or not raw.is_dir() or tree(raw) != after['raw'][session]:
                        raise ValueError('Preserved raw session differs from verified inventory')
            self.guard(manifest, state, installed=True, armed=False)
            status = 'REJECTED_MULTIPLE_SESSIONS' if new else 'REJECTED_NO_SESSION'
            atomic(directory/'report.json', dict(status=status, source=manifest['source'],
                   release=state['release'], offline_integrity='PASS', sessions=new, raw=after['raw'],
                   native_acceptance=False, physical_tearfree=False))
            self.finish(directory, state, 'REJECTED', status='multiple guest sessions preserved' if new
                        else 'returned without a new guest session')
            return
        if state['phase'] != 'COLLECTED':
            raise ValueError('Only a collected run can be closed')
        if reject:
            self.finish(directory, state, 'REJECTED', status='reviewed failure; raw evidence retained')
            return
        report = json.loads((directory / 'report.json').read_text())
        if manifest['profile'] in (PREPARE_GAM,*STOLEN_WIRES,'intel-gt-seconds-v42','intel-gt-practical-v43','intel-gt-memory-v44','intel-gt-arena-v45','intel-bcs-context-v46',*GT_DISPLAY_WIRES):
            raise ValueError('Diagnostic profiles cannot grant native ownership; use diagnose')
        if not report.get('native_complete', report.get('native', {}).get('native_complete', False)):
            raise ValueError('Incomplete native chain cannot be accepted')
        evidence = json.loads(Path(proof).read_text())
        if not evidence.get('native_acceptance') or evidence.get('return_integrity') != 'PASS':
            raise ValueError('A reviewed full native acceptance/integrity proof is required')
        if (evidence.get('release'), evidence.get('runtime_source', evidence.get('source')), evidence.get('session')) != (
                state['release'], manifest['source'], state['session']):
            raise ValueError('Acceptance proof is for another run')
        atomic(directory / 'acceptance.json', evidence)
        report = json.loads((directory / 'report.json').read_text()) if (directory / 'report.json').exists() else {}
        report.update(acceptance_status=evidence['status'], native_acceptance=True,
                      acceptance_sha256=sha(directory / 'acceptance.json'), scope=evidence.get('scope'))
        atomic(directory / 'report.json', report)
        self.finish(directory, state, 'ACCEPTED', status=evidence['status'], proof_sha256=sha(directory / 'acceptance.json'))

    def diagnose(self,run):
        directory,manifest,state=self.load(run)
        if state['phase']!='COLLECTED' or manifest['profile'] not in (PREPARE_GAM,*EDP_PROFILES,*STOLEN_WIRES,'intel-gt-seconds-v42','intel-gt-practical-v43','intel-gt-memory-v44','intel-gt-arena-v45','intel-bcs-context-v46',*GT_DISPLAY_WIRES):
            raise ValueError('Only collected explicit diagnostics may be diagnosed')
        report=json.loads((directory/'report.json').read_text())
        if not report.get('diagnostic_complete') or report.get('native_acceptance') or report.get('offline_integrity')!='PASS':
            raise ValueError('Incomplete or unverified diagnostic cannot be closed successfully')
        logs=directory/'returned'/('raw-'+state['session'])
        for name,item in report['raw_manifest'].items():
            path=logs/name
            if path.stat().st_size!=item['bytes'] or sha(path)!=item['sha256']:raise ValueError('Diagnostic raw changed')
        _,parse,checkpoint=trial_parsers(manifest['profile'])
        if manifest['profile'] in GT_FLUSH_PROFILES:
            from workflow.media import gt_exit_transcript
            pre, text, exit_prefix_bytes = gt_exit_transcript(logs)
            if (report.get('exit_prefix_bytes', 0) != exit_prefix_bytes or
                    (exit_prefix_bytes and report.get('parser_input_sha256') != hashlib.sha256(text.encode()).hexdigest())):
                raise ValueError('Diagnostic snapshot recovery proof changed')
        else:
            text, pre = (logs / 'exit.log').read_text(), (logs / 'session-a.log').read_text()
        if not checkpoint(pre,text,native=True) or parse(text)!=report['native']:raise ValueError('Diagnostic proof changed')
        if (report['source'],report['release'],report['session'])!=(manifest['source'],state['release'],state['session']):raise ValueError('Diagnostic provenance changed')
        self.guard(manifest,state,installed=True,armed=False)
        if manifest['profile'] == PREPARE_GAM:
            record = dict(status='ENGINE_PREPARE_GAM_OBSERVED', source=manifest['source'], release=state['release'],
                          session=state['session'], gam=report['native']['gam'], return_integrity='PASS',
                          native_acceptance=False, hardware_ownership=False, physical_tearfree=False)
            atomic(directory/'diagnostic.json',record)
            report.update(status=record['status'])
            atomic(directory/'report.json',report)
            self.finish(directory,state,'DIAGNOSED',status='prepare/cancel GAM samples collected',
                        diagnostic_sha256=sha(directory/'diagnostic.json'))
            return record
        if manifest['profile'] in STOLEN_WIRES:
            record=dict(status='READ_ONLY_LAYOUT_DIAGNOSTIC_COMPLETE',source=manifest['source'],release=state['release'],session=state['session'],
                        elapsed_us=[f['end']-f['begin'] for f in report['native']['rows']['facts']],
                        native_acceptance=False,hardware_ownership=False,physical_tearfree=False,return_integrity='PASS')
            atomic(directory/'diagnostic.json',record)
            report.update(status=record['status'],native_acceptance=False)
            atomic(directory/'report.json',report)
            self.finish(directory,state,'DIAGNOSED',status='read-only layout census complete; ownership and tear-free remain pending',diagnostic_sha256=sha(directory/'diagnostic.json'))
            return record
        if manifest['profile'] in EDP_PROFILES:
            display_cycle = report['native'].get('display_cycle')
            result_status = {EDP_BASELINE: 'EDP_PHY_CRC_BASELINE_COMPLETE',
                             EDP_ALIAS_FLIP: 'EDP_ALIAS_FLIP_COMPLETE',
                             EDP_PEER_DMA: 'EDP_PEER_DMA_BOOT_COMPLETE',
                             EDP_PEER_PREFLIGHT: 'EDP_PEER_DMA_PREFLIGHT_COMPLETE',
                             EDP_PEER_IDENTITY: 'EDP_PEER_IDENTITY_RESTORED',
                             EDP_PEER_SCANOUT: 'EDP_PEER_SCANOUT_CENSUS_RESTORED',
                             EDP_PEER_GRAPHICS: 'EDP_PEER_AND_GRAPHICS_DRAINS_RESTORED',
                             EDP_PEER_RC6: 'EDP_PEER_RC6_AND_UPPER_GGTT_OBSERVED',
                             EDP_PEER_DISPLAY_BARS: 'EDP_PEER_DISPLAY_BARS_ROOT_RESTORED',
                             EDP_PEER_BARS_DRAIN: 'EDP_PEER_BARS_AND_GRAPHICS_DRAIN_RESTORED',
                             EDP_PEER_IO_DECODE: 'EDP_PEER_GRAPHICS_IO_DECODE_RESTORED',
                             EDP_PEER_COLOR: 'EDP_PEER_COLOR_GUARD_RESTORED',
                             EDP_PEER_ORDER: 'EDP_PEER_ORDER_GUARD_RESTORED',
                             EDP_PEER_MASK: 'EDP_PEER_MASK_GUARD_RESTORED',
                             EDP_PEER_SIGNALS: 'EDP_PEER_SIGNALS_GUARD_RESTORED',
                             EDP_PEER_TRACE: 'EDP_PEER_TRACE_GUARD_RESTORED',
                             EDP_PEER_WATCH: 'EDP_PEER_WATCH_GUARD_RESTORED',
                             EDP_PEER_OWNER: 'EDP_PEER_OWNER_GUARD_RESTORED',
                             EDP_PEER_BAR: 'EDP_PEER_BAR_GUARD_RESTORED',
                             EDP_PEER_PLAN: 'EDP_PEER_PLAN_GUARD_RESTORED',
                             EDP_PEER_SHADOW: 'EDP_PEER_SHADOW_GUARD_RESTORED',
                             EDP_PEER_ROUTE: 'EDP_PEER_ROUTE_GUARD_RESTORED',
                             EDP_PEER_RETIRE: 'EDP_PEER_RETIRE_GUARD_RESTORED',
                             EDP_PEER_ISOLATE: 'EDP_PEER_ISOLATE_GUARD_RESTORED',
                             EDP_PEER_SPLIT: 'EDP_PEER_SPLIT_GUARD_RESTORED',
                             EDP_PEER_MAILBOX: 'EDP_PEER_MAILBOX_GUARD_RESTORED',
                             EDP_PEER_PROXY: 'EDP_PEER_PROXY_GUARD_RESTORED',
                             EDP_PEER_SURFACE: 'EDP_PEER_SURFACE_GUARD_RESTORED',
                             EDP_PEER_FENCED: 'EDP_PEER_FENCED_DRAIN_RESTORED',
                             EDP_PEER_FRAME: 'EDP_PEER_PRIVATE_FRAME_VERIFIED',
                             EDP_PEER_FRESH_RANGE: 'EDP_PEER_FRESH_RANGE_CENSUS_RESTORED',
                             EDP_PEER_UPPER_DRAIN: 'EDP_PEER_UPPER_RANGE_AND_GRAPHICS_DRAIN_RESTORED',
                             EDP_SPAN_HANDOFF: 'EDP_SPAN_SOFTWARE_LOAN_COMPLETE',
                             EDP_SPAN_DRAIN: 'EDP_SPAN_REMAPPER_DRAIN_COMPLETE',
                             EDP_CYCLE: 'EDP_DISPLAY_CYCLE_COMPLETE',
                             EDP_FLR: 'EDP_FLR_PREFLIGHT_COMPLETE',
                             EDP_DARK_WELL: 'EDP_DARK_WELL_COMPLETE',
                             EDP_PCI_HOLD: 'EDP_PCI_HOLD_COMPLETE',
                             EDP_DARK_PWM: 'EDP_DARK_PWM_COMPLETE',
                             EDP_DARK_PPS: 'EDP_DARK_PPS_COMPLETE'}[manifest['profile']]
            record = dict(status=result_status, source=manifest['source'],
                          release=state['release'], session=state['session'], native_acceptance=False,
                          physical_tearfree=False, return_integrity='PASS')
            if report['native'].get('pattern_repeated'):
                rows = report['native']['rows']
                record['reference_crc'] = rows['intel-edp-crc'][2]['value']
                record['alternate_crc'] = rows['intel-edp-crc'][6]['value']
                record['backing_hash'] = rows['intel-edp-window'][0]['hash']
            if report['native'].get('well_cycle'):
                platform = report['native']['rows']['intel-edp-platform'][0]
                record['display_well_cycle_us'] = platform['end'] - platform['begin']
            if report['native'].get('cycle_preflight'):
                record['display_cycle_blockers'] = report['native']['cycle_preflight']['blockers']
            if display_cycle:
                record['display_cycle'] = display_cycle
                if 'panel_off' in report['native']:
                    record['panel_off'] = report['native']['panel_off']
            if 'flr_preflight' in report['native']:
                record['flr_preflight'] = report['native']['flr_preflight']
            if 'alias_flip_series' in report['native']:
                record['alias_flip_series'] = report['native']['alias_flip_series']
            if 'peer_boot' in report['native']:
                record['peer_boot'] = report['native']['peer_boot']
            if 'dark_well' in report['native']:
                record['dark_well'] = report['native']['dark_well']
            if 'pci_hold' in report['native']:
                record['pci_hold'] = report['native']['pci_hold']
            if 'dark_rc6' in report['native']:
                record['dark_rc6'] = report['native']['dark_rc6']
            if 'candidate' in report['native']:
                record['candidate'] = report['native']['candidate']
            if 'dark_census' in report['native']:
                record['dark_census'] = report['native']['dark_census']
            if 'live_ggtt' in report['native']:
                record['live_ggtt'] = report['native']['live_ggtt']
                if record['live_ggtt']['survey']['v'] >= 2:
                    record['status'] = 'EDP_LIVE_SCANOUT_CENSUS_COMPLETE'
            if 'pwm' in report['native']:
                record['pwm'] = report['native']['pwm']
            if 'pps' in report['native']:
                record['pps'] = report['native']['pps']
            if 'span_handoff' in report['native']:
                record['span_handoff'] = report['native']['span_handoff']
            if 'alias_flip' in report['native']:
                record['alias_flip'] = report['native']['alias_flip']
            atomic(directory/'diagnostic.json', record)
            report.update(status=record['status'])
            atomic(directory/'report.json', report)
            status = {EDP_BASELINE: 'inherited PHY/backing/CRC baseline observed',
                      EDP_ALIAS_FLIP: 'native Pipe A alias latch and rollback observed',
                      EDP_PEER_DMA: 'peer remapper activation and original root restoration observed',
                      EDP_PEER_PREFLIGHT: 'read-only xHCI and peer remapper baseline verified',
                      EDP_PEER_IDENTITY: 'peer identity root activated, drained and restored with PCI commands unchanged',
                      EDP_PEER_SCANOUT: 'private scanout census completed with peer isolation active and restored',
                      EDP_PEER_GRAPHICS: 'graphics remapper drained under the live peer root and both controls restored',
                      EDP_PEER_RC6: 'RC6 and upper GGTT sampled within the graphics drain and restored peer lifetime',
                      EDP_PEER_DISPLAY_BARS: 'peer root with graphics BARs omitted activated and restored',
                      EDP_PEER_BARS_DRAIN: 'graphics remapper drained while both BARs were excluded by the peer root',
                      EDP_PEER_IO_DECODE: 'graphics I/O decode and bus mastering held off during remapper drain and restored',
                      EDP_PEER_COLOR: 'Pipe A color calibrated after PCI restoration, no alternate writes',
                      EDP_PEER_ORDER: 'PCIe ordering sampled across rollback, posted writes unresolved',
                      EDP_PEER_MASK: 'both DMA completions rechecked, GPU publication disabled',
                      EDP_PEER_SIGNALS: 'both DMA completions rechecked, GPU publication disabled',
                      EDP_PEER_TRACE: 'both DMA completions rechecked, GPU publication disabled',
                      EDP_PEER_WATCH: 'both DMA completions rechecked, GPU publication disabled',
                      EDP_PEER_OWNER: 'boot frame owner returned, GPU publication disabled',
                      EDP_PEER_BAR: 'CPU register aliases verified, GPU completion pending',
                      EDP_PEER_PLAN: 'upper mapping and rollback verified in RAM, no hardware publication',
                      EDP_PEER_SHADOW: 'private image preserved across both drains, no GPU write permission',
                      EDP_PEER_ROUTE: 'full translation layout checked around both drains, posted completion pending',
                      EDP_PEER_RETIRE: 'system memory drains verified under the graphics hold, GPU completion pending',
                      EDP_PEER_ISOLATE: 'peer DMA exclusion and graphics drain verified under the reversible CPU split',
                      EDP_PEER_SPLIT: 'CPU split verified and original large mapping restored',
                      EDP_PEER_MAILBOX: 'firmware mailbox pages guarded and routing checked through the drain',
                      EDP_PEER_PROXY: 'display audio pages guarded and wireless controls sampled before and after the drain',
                      EDP_PEER_SURFACE: 'alternate CPU ranges guarded and display readers sampled across the drain',
                      EDP_PEER_FENCED: 'fenced translations checked across graphics drain with peer RMRR excluded',
                      EDP_PEER_FRAME: 'private X-tiled image verified in RAM and peer root restored',
                      EDP_PEER_FRESH_RANGE: 'upper fallback range and private RAM checked under the restored peer root',
                      EDP_PEER_UPPER_DRAIN: 'upper fallback checked through the graphics-remapper drain and both remappers restored',
                      EDP_SPAN_HANDOFF: 'one read-only software loan returned; device ownership pending',
                      EDP_SPAN_DRAIN: 'PCI hold and graphics remapper drain observed; device ownership pending',
                      EDP_CYCLE: 'isolated native display cycle observed',
                      EDP_FLR: 'framebuffer copy and PCI state verified across dark handoff',
                      EDP_DARK_WELL: 'display well request reclaimed at the dark handoff',
                      EDP_PCI_HOLD: 'PCI decode cycled with the framebuffer and backing pinned',
                      EDP_DARK_PWM: 'original PWM restored with the panel off',
                      EDP_DARK_PPS: 'original panel timings restored after T12'}[manifest['profile']]
            if record['status'] == 'EDP_LIVE_SCANOUT_CENSUS_COMPLETE':
                status = 'live scanout census complete; native ownership pending'
            self.finish(directory, state, 'DIAGNOSED', status=status, diagnostic_sha256=sha(directory/'diagnostic.json'))
            return record
        native=report['native'];s=native['summary'];b=native['binding'];w=native['entry']['wake']['summary']
        t=native['timing']
        elapsed=dict(prepare=s['end']-s['begin'],gt_phase=native['maintain']['end']-native['maintain']['phase'],gt=t['gt_end']-b['gt'],hda=t['hda_end']-b['hda'],outer=t['outer_end']-b['outer'])
        if native.get('diagnostic_memory'):
            elapsed['gt_phase']=max(elapsed['gt_phase'],*(m['end']-m['phase'] for m in native['memory']['maintain']))
        from intel_gt_bootstrap import ORIGINAL
        record=dict(status='DIAGNOSTIC_COMPLETE',source=manifest['source'],release=state['release'],session=state['session'],
                    policy={k:t[k] for k in ORIGINAL},elapsed_us=elapsed,closing_us=dict(guard=native['retire']['guard_end']-native['retire']['guard_begin'],borrow_return=native['retire']['return_end']-native['retire']['return_begin'],final_guard=native['retire']['final_end']-native['retire']['final_begin']),within_original={k:elapsed[k]<=ORIGINAL[k] for k in elapsed},
                    native_acceptance=False,original_timing_acceptance=False,physical_tearfree=False,return_integrity='PASS')
        if native.get('diagnostic_range'):
            coverage=native['range']['summary']
            if 'slot_backing' in native['range']:
                record['slot_backing'] = native['range']['slot_backing']
            if 'queue_handoff' in native['range']:
                record['queue_handoff'] = native['range']['queue_handoff']
            if 'widi_guard' in native['range']:
                for key in ('widi_guard', 'widi_producers', 'widi_messages', 'reopened_pte'):
                    record[key] = native['range'][key]
            if 'independent_slot' in native['range']:
                record['independent_slot'] = native['range']['independent_slot']
                record['independent_slot_entries'] = [row[129:] for row in native['range']['vectors']]
            record['range_sample_us']=[coverage[f'end{i}']-coverage[f'begin{i}'] for i in range(2)]
        if native.get('diagnostic_primary'):
            observed=native['primary']['summary']
            record['primary_sample_us']=[observed[f'end{i}']-observed[f'begin{i}'] for i in range(2)]
        if native.get('diagnostic_aux'):
            observed=native['aux']
            record['aux_sample_us']=[row['end']-row['begin'] for row in observed['packets']]
            record['aux_inactive']=bool(observed['summary']['inactive'])
            record['aux_blockers']=[row['blockers'] for row in observed['packets']]
        if native.get('diagnostic_flush'):
            observed=native['flush']
            record['flush_sample_us']=[row['end']-row['begin'] for row in observed['samples']]
            record['prepare_engine_ack_rise']=observed['engine_ack_rise']
            record['l3_flush_ack_samples']=observed['l3_flush_ack']
            if 'arbiter' in observed:
                record['arbiter']=observed['arbiter']
            if 'slice_power' in observed:
                record['slice_power']=observed['slice_power']
            if 'l3_banks' in observed:
                record['l3_banks']=observed['l3_banks']
            if 'smi_guard' in observed:
                record['smi_guard']=observed['smi_guard']
            if 'gam' in observed:
                record['gam_samples']=observed['gam']
            if 'power_controls' in observed:
                record['gt_power_control_samples']=observed['power_controls']
            if 'request_trace' in observed:
                record['gt_request_trace']=observed['request_trace']
            if 'prepare_messages' in observed:
                record['prepare_messages']=observed['prepare_messages']
            if 'idle_policy' in observed:
                record['idle_policy'] = observed['idle_policy']
            if 'park' in observed:
                record['software_park'] = observed['park']
            if 'idle_change' in observed:
                record['idle_change'] = observed['idle_change']
            if 'cold_rc6' in observed:
                record['cold_rc6'] = observed['cold_rc6']
            if 'bcs_stop' in observed:
                record['bcs_stop']=observed['bcs_stop']
                record['stop_messages']=observed['stop_messages']
            if 'media_outstanding' in observed:
                record['media_outstanding_samples']=observed['media_outstanding']
            if 'boot_page_preflight' in observed:
                record['boot_page_preflight'] = observed['boot_page_preflight']
        if native.get('diagnostic_arena'):
            c=native['arena']['summary']
            record['cpu_arena_us']=dict(prepare=c['storage_end']-c['storage_begin'],held=c['end']-c['begin'],cleanup=c['close_end']-c['close_begin'])
        atomic(directory/'diagnostic.json',record)
        report.update(status='DIAGNOSTIC_COMPLETE',original_timing_acceptance=False,native_acceptance=False)
        atomic(directory/'report.json',report)
        self.finish(directory,state,'DIAGNOSED',status='wide-policy diagnostic complete; original timing acceptance withheld',diagnostic_sha256=sha(directory/'diagnostic.json'))
        return record

    def reconcile(self, run, action, release=None):
        directory, manifest, state = self.load(run)
        self.frozen(manifest)
        if action == 'stage' and state['phase'] == 'VALIDATED' and state.get('intent') == 'stage':
            self.adopt_stage(directory, manifest, state, release)
            self.finish(directory, state, 'STAGED')
        elif action == 'disarm' and state['phase'] in ('QUALIFIED', 'INSTALLED', 'ARMED', 'BOOT_REQUESTED'):
            if state.get('host_boot_id') and state['host_boot_id'] != boot_id():
                raise ValueError('A reboot occurred; collect before cancelling')
            self.privileged(manifest, ['grub-editenv', '/boot/grub/grubenv', 'unset', 'next_entry'])
            try:
                self.guard(manifest, state, installed=False, armed=False)
                phase = 'QUALIFIED'  # exact prior installation survived; no candidate install occurred
            except ValueError:
                self.guard(manifest, state, installed=True, armed=False)
                phase = 'INSTALLED'
            self.finish(directory, state, phase, status='disarmed; verified installation may be resumed')
        else:
            raise ValueError('No safe automatic reconciliation for this state; inspect durable intent')

    def cancel(self, run):
        directory, manifest, state = self.load(run)
        if state['phase'] not in ('NEW', 'VALIDATED', 'STAGED', 'QUALIFIED') or state.get('intent') in ('install', 'arm', 'reboot'):
            raise ValueError('Installed/possibly booted runs must be reconciled/collected before cancellation')
        self.finish(directory, state, 'CANCELLED', status='cancelled before installation; evidence retained')
