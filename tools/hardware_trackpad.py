#!/usr/bin/env python3
"""Prepare, boot and collect a physical trackpad capture; the guest always halts."""
import argparse
import binascii
import hashlib
import json
import os
from pathlib import Path
import re
import secrets
import subprocess

import hardware_boot as boot
import hardware_test as host
from desktop_io_result import validate as validate_io, validate_timing, timing_gate, validate_text, text_gate, validate_timeline

RUNS = boot.ROOT/'build/trackpad-tests'
NUMBERS = ('found','ready','slot','reports','contact_reports','button_reports','lifts','max_contacts',
           'malformed','errors','request_bytes','last_bytes','last_completion',
           'keyboard_reports_before','keyboard_reports_after','keyboard_dropped','elapsed_us')
SAMPLES = ('sample_first','sample_touch','sample_multi','sample_button','sample_malformed')


def folder_for(volume):
    folder = host.volume_mount(volume)/'srvros-work'
    marker = folder/'.workspace'
    if folder.is_symlink() or not folder.is_dir() or marker.is_symlink() or not marker.is_file() or \
            marker.read_bytes() != f'SRVROS-WORKSPACE-V1 {volume}\n'.encode():
        raise ValueError('A prepared USB workspace is required; its existing files were not changed')
    return folder


AIR62_IDENTITY = dict(usb_vendor=0x05ac, usb_product=0x0291, usb_revision=0x0171, report_type=3)


def prepare(uuid,pointer=False,gestures=False,desktop_io=False,tap_typing=False,*,air62=False,regular=False,brightness=False,power=False,sensors=False,keys=False,full_range=False,audio=False):
    if audio: full_range=True
    if full_range: keys=True
    if keys: sensors=True
    if sensors: power=True
    if power: brightness=True
    if brightness: regular=True
    if regular:
        if not air62: raise ValueError("Regular desktop capture requires --air62")
        tap_typing=True
    if air62:
        if desktop_io:
            raise ValueError("Air6,2 supports raw input, pointer, scrolling or tap/typing")
        dmi = Path('/sys/class/dmi/id')
        if ((dmi/'product_name').read_text().strip() != 'MacBookAir6,2' or
                (dmi/'board_name').read_text().strip() != 'Mac-7DF21CB3ED6977E5'):
            raise ValueError("Air6,2 capture requires the inventoried board")
    if tap_typing and desktop_io: raise ValueError("Tap/typing and desktop I/O are separate trials")
    gestures=gestures or desktop_io or tap_typing
    pointer=pointer or gestures
    volume = host.volume_id(uuid)
    folder = folder_for(volume)
    run = secrets.token_hex(8)
    request = folder/f'trackpad-{run}.req'
    if request.exists() or request.is_symlink() or any((folder/f'trackpad-{run}{suffix}').exists() or
            (folder/f'trackpad-{run}{suffix}').is_symlink() for suffix in ('.txt','.done')):
        raise ValueError('Run identity collision')
    release = boot.stage(workspace_volume=volume, trackpad_run=run,compact_trackpad=air62,regular_trackpad=regular,air62_light=brightness,air62_power=power,air62_sensors=sensors,air62_keys=keys,air62_range=full_range,air62_audio=audio,pointer=pointer,gestures=gestures,desktop_io=desktop_io,tap_typing=tap_typing)
    manifest = boot.verify(boot.STAGE/release)
    host.sync_file(request,f'SRVROS-TRACKPAD-V1 {run}\n'.encode(),exclusive=True)
    target = RUNS/run; target.mkdir(parents=True)
    metadata = {'run':run,'volume':volume,'release':release,'boot_manifest':manifest,'tap_typing':tap_typing,'pointer':pointer,'gestures':gestures,'desktop_io':desktop_io,'desktop_timing':desktop_io,'desktop_text':desktop_io,'desktop_timeline':desktop_io}
    if air62:
        metadata['model'] = 'MacBookAir6,2'
        if tap_typing: metadata['vertical_study']=True
        if regular: metadata['regular_desktop']=True
        if audio: metadata['audio']=True
        if full_range: metadata['full_range']=True
        if keys: metadata['keyboard_light']=True
        if sensors: metadata['sensors']=True
        if power: metadata['power']=True
        if brightness: metadata['brightness']=True
    host.sync_file(target/'manifest.json',(json.dumps(metadata,indent=2)+'\n').encode())
    host.sync_file(RUNS/'latest',(run+'\n').encode())
    os.sync()
    print(f'Prepared trackpad capture {run}, release {release}')
    if desktop_io: print('Desktop waits for Space before starting USB work; follow the on-screen checklist.')
    elif audio: print('Start without headphones. F8 Test, F10 mute, F11/F12 volume, F9 finish.')
    elif full_range: print('Start dark. F5 first, then F6 to maximum. Try the Devices slider and return to off.')
    elif keys: print('Only with the keyboard dark, press F5, F6, F6, F5, F5 two seconds apart. Finish via F12 or the menu.')
    elif brightness: print('Use F1 and F2, then F12 to finish and save automatically.')
    elif regular: print('Follow the checklist in Text. Choose SrvrOS > Return to console for the save checks.')
    elif air62 and tap_typing: print('Test one- and two-finger taps, two-finger press, typing suppression, scrolling and dragging.')
    elif air62 and gestures: print('Scroll both ways over the numbered lines, click Text size, then drag the title bar. Escape opens save checks.')
    elif pointer: print('Desktop trial opens first: move, physical click/drag, type; Escape returns to save checks.')
    if not brightness: print('The guest waits for gestures and AaZz09 + Enter, saves the report, then halts.')
    return metadata


def load(run):
    run = run or (RUNS/'latest').read_text().strip()
    if not host.RUN_RE.fullmatch(run): raise ValueError('Invalid run ID')
    metadata = json.loads((RUNS/run/'manifest.json').read_text())
    if metadata['run'] != run or not boot.RELEASE_RE.fullmatch(metadata['release']):
        raise ValueError('Invalid run metadata')
    host.volume_id(metadata['volume'])
    return metadata


def launch(run, keep_previous=False):
    if os.geteuid() != 0: raise RuntimeError('Run this action with sudo')
    metadata = load(run)
    release = metadata['release']; run = metadata['run']
    manifest = boot.verify(boot.STAGE/release)
    if manifest != metadata['boot_manifest'] or manifest['config_version'] != \
            f"ram-usb-v{156 if metadata.get('audio') else 155 if metadata.get('full_range') else 154 if metadata.get('keyboard_light') else 153 if metadata.get('sensors') else 152 if metadata.get('power') else 151 if metadata.get('brightness') else 150 if metadata.get('regular_desktop') else 50 if metadata.get('tap_typing') else 16 if metadata.get('desktop_timeline') else 15 if metadata.get('desktop_text') else 14 if metadata.get('desktop_timing') else 13 if metadata.get('desktop_io') else 12 if metadata.get('gestures') else 11 if metadata.get('pointer') else 10}-trackpad-{metadata['volume']}-{run}":
        raise ValueError('Staged payload does not match the capture request')
    folder = folder_for(metadata['volume'])
    request = folder/f'trackpad-{run}.req'
    result = folder/f'trackpad-{run}.txt'
    done = folder/f'trackpad-{run}.done'
    if request.is_symlink() or request.read_bytes()!=f'SRVROS-TRACKPAD-V1 {run}\n'.encode() or result.exists() or result.is_symlink() or done.exists() or done.is_symlink():
        raise ValueError('Request absent/consumed or result already exists')
    defaults = Path('/etc/default/grub').read_text()
    host.check_ubuntu_default(defaults,boot.GRUB_CFG.read_text())
    boot.install(release, keep_previous=keep_previous)
    host.check_ubuntu_default(defaults,boot.GRUB_CFG.read_text())
    state = {'boot_id_before':Path('/proc/sys/kernel/random/boot_id').read_text().strip()}
    host.sync_file(RUNS/run/'launch.json',(json.dumps(state)+'\n').encode())
    os.sync()
    subprocess.run(['umount',str(folder.parent)],check=True)
    try:
        subprocess.run(['grub-reboot','srvros-current'],check=True)
        os.sync()
        print('One-shot trial armed. Press Space to start USB work; follow the checklist, then save. Guest will HALT.' if metadata.get('desktop_timeline') else 'One-shot capture armed. Swipe, physically click, type AaZz09 and Enter. Guest will HALT.',flush=True)
        subprocess.run(['systemctl','reboot','-i'],check=True)
    except BaseException:
        subprocess.run(['grub-editenv','/boot/grub/grubenv','unset','next_entry'],check=False)
        raise


def audio_result(fields):
    names="state error codec subsystem volume output pending caps present started completed speaker headphone muted inserted removed changes mutes".split()
    if any(not re.fullmatch('[0-9]{1,10}',fields.get('audio_'+k,'')) for k in names):
        raise ValueError('Missing or malformed audio counters')
    a={k:int(fields['audio_'+k]) for k in names}
    if (a['volume']>25 or a['state']>4 or max(a['present'],a['output'])>1 or
        a['completed']!=a['speaker']+a['headphone']+a['muted'] or a['completed']>a['started'] or
        a['mutes']>a['changes'] or abs(a['inserted']-a['removed'])>1):
        raise ValueError('Inconsistent audio counters')
    return (a['state']==2 and not a['error'] and not a['pending'] and
            a['codec']==0x10134208 and a['subsystem']==0x106b7200 and
            a['caps']==11 and a['output']==a['present']==0 and
            a['started']==a['completed'] and a['changes']>=3 and
            all(a[k] for k in ('inserted','removed','mutes','muted','speaker','headphone')) and
            fields.get('desktop_exit')=='PASS')


def validate_result(metadata,data,completion):
    if not data or len(data)>8192: raise ValueError('Missing/oversized report')
    if completion!=f"COMPLETE {metadata['run']} {binascii.crc32(data)&0xffffffff:08x}\n".encode():
        raise ValueError('Missing/invalid durable completion marker')
    fields = {}
    for line in data.decode('ascii').splitlines():
        key,value = line.split('=',1)
        if key in fields: raise ValueError('Duplicate field')
        fields[key] = value
    for key,expected in {'format':'srvros-trackpad-v1','run':metadata['run'],
                         'release':metadata['release'],'complete':metadata['run']}.items():
        if fields.get(key)!=expected: raise ValueError(f'Capture identity mismatch: {key}')
    tail = f"crc32={fields.get('crc32','')}\ncomplete={metadata['run']}\n".encode()
    if not data.endswith(tail) or not re.fullmatch(r'[0-9]{1,10}',fields.get('crc32','')) or \
            binascii.crc32(data[:-len(tail)])&0xffffffff != int(fields['crc32']):
        raise ValueError('Missing/invalid report checksum')
    if metadata.get('audio'):
        audio_result(fields)
    for key in NUMBERS:
        if not re.fullmatch(r'[0-9]{1,20}',fields.get(key,'')): raise ValueError(f'Invalid measurement: {key}')
    n = {key:int(fields[key]) for key in NUMBERS}
    if metadata.get('model') == 'MacBookAir6,2' and n['found']:
        for key, expected in AIR62_IDENTITY.items():
            if fields.get(key) != str(expected):
                raise ValueError(f'Air6,2 trackpad identity mismatch: {key}')
    if 'report_type' in fields and fields['report_type'] not in ('2','3','4'):
        raise ValueError('Unknown report type')
    limit = 526 if fields.get('report_type') == '4' else 486
    if any(n[key]>1 for key in ('found','ready')) or n['max_contacts']>16 or n['request_bytes']!=limit or n['last_bytes']>limit:
        raise ValueError('Measurement out of range')
    for key in SAMPLES:
        value = fields.get(key)
        if value is None or len(value)>2*limit or len(value)%2 or not re.fullmatch('[0-9a-f]*',value):
            raise ValueError('Malformed packet sample')
    keyboard = n['keyboard_reports_after']>n['keyboard_reports_before'] and not n['keyboard_dropped']
    if metadata.get('power'):
        if not metadata.get('brightness'): raise ValueError('Unexpected battery profile')
        names=('started','stopped','state','error','fault_key','fault_code','attempts','rejected',
               'fresh','ac','ac_samples','dc_samples','phase','soc','mv','remaining_mah','full_mah')
        if any(not re.fullmatch('[0-9]{1,10}',fields.get('power_'+k,'')) for k in names):
            raise ValueError('Missing power diagnostics')
        p={k:int(fields['power_'+k]) for k in names}
        ac,dc=p['ac_samples'],p['dc_samples']
        if (max(p[k] for k in ('started','stopped','fresh','ac'))>1 or p['phase']>3 or
                p['state']>6 or p['soc']>100 or p['stopped']>p['started'] or
                p['attempts']!=ac+dc+p['rejected'] or (p['phase']>=2 and not dc) or
                (p['phase']==3 and ac<2) or bool(ac)!=bool(p['phase'])):
            raise ValueError('Invalid power measurements')
        if ac+dc and not (p['started'] and 6000<=p['mv']<=16000 and
                          0<p['full_mah']<65535 and p['remaining_mah']<=p['full_mah']):
            raise ValueError('Invalid battery reading')
        if p['fresh'] and (p['state']!=2 or p['fault_code'] or p['error'] or not (ac if p['ac'] else dc)):
            raise ValueError('Invalid freshness')
        cycle=p['stopped'] and p['fresh'] and p['ac'] and p['phase']==3 and fields.get('desktop_exit')=='PASS'
        if fields.get('power_trial')!=('EXERCISED' if cycle else 'INCOMPLETE'):
            raise ValueError('Inconsistent AC cycle')
    if metadata.get('sensors'):
        if not metadata.get('power'): raise ValueError('Missing sensor power profile')
        names=('cpu_state','cpu_model','cpu_flags','cpu_samples','cpu_fresh','core_mc','core_negative',
               'package_mc','package_negative','target_mc','fan_state','fan_count','fan_samples',
               'fan_fresh','fan_millirpm','fan_error','lksb_checked','lksb_match','lksb_attributes','key_f5','key_f6')
        if any(not re.fullmatch('[0-9]{1,10}',fields.get(k,'')) for k in names):
            raise ValueError('Missing sensor evidence')
        s={k:int(fields[k]) for k in names}
        if (max(s[k] for k in ('cpu_fresh','core_negative','package_negative','fan_fresh','lksb_checked','lksb_match'))>1
                or s['fan_count']>1 or s['lksb_attributes']>255 or s['cpu_state']>2 or s['fan_state']>4
                or s['fan_millirpm']>16383750 or s['fan_millirpm']%250
                or (s['cpu_fresh'] and (s['cpu_samples']<2 or s['cpu_state']!=2))
                or (s['fan_fresh'] and (s['fan_samples']<2 or s['fan_state']!=3 or s['fan_error']))
                or (s['lksb_match'] and (not s['lksb_checked'] or s['lksb_attributes']&192!=64))):
            raise ValueError('Invalid sensor evidence')
        for sensor in ('core','package'):
            value=s[sensor+'_mc']*(-1 if s[sensor+'_negative'] else 1)
            if s['cpu_flags']&19==19 and not (0<s['target_mc']<=255000 and
                    0<=s['target_mc']-value<=127000 and value%1000==s['target_mc']%1000==0):
                raise ValueError('Invalid CPU temperature')
        complete=(s['cpu_fresh'] and s['cpu_model']==69 and s['cpu_flags']&19==19 and s['fan_fresh']
                  and s['fan_count']==1 and p['stopped'] and p['fresh'] and s['lksb_match']
                  and s['key_f5'] and s['key_f6'] and fields.get('desktop_exit')=='PASS')
        if fields.get('sensor_trial')!=('EXERCISED' if complete else 'INCOMPLETE'):
            raise ValueError('Inconsistent sensor evidence')
    wide=metadata.get('full_range',False)
    if wide and not metadata.get('keyboard_light'): raise ValueError('Missing keyboard illumination profile')
    if metadata.get('keyboard_light'):
        if not metadata.get('sensors'): raise ValueError('Missing keyboard sensor profile')
        items=('baseline','up','down','level','peak','errors','refused','auto_off','off')
        if wide: items+=('slider','limits','merged','unready','busy','first')
        if any(not re.fullmatch('[0-9]{1,10}',fields.get('kbd_'+k,'')) for k in items):
            raise ValueError('Missing keyboard light counters')
        kbd={k:int(fields['kbd_'+k]) for k in items}
        slider=kbd.get('slider',0)
        levels=range(256) if wide else (0,32,64)
        if wide and (sum(kbd[k] for k in ('limits','unready','busy','first'))>kbd['refused'] or
                     kbd['merged']>s['key_f5']+s['key_f6']+slider or
                     (slider and not kbd['baseline'])):
            raise ValueError('Invalid full range counters')
        if (max(kbd[k] for k in ('baseline','auto_off','off','errors'))>1 or
                kbd['peak'] not in levels or kbd['level'] not in levels or
                kbd['level']>kbd['peak'] or kbd['up']>s['key_f6']+slider or
                kbd['down']+kbd['baseline']>s['key_f5']+slider or
                (kbd['baseline'] and (not s['lksb_match'] or s['lksb_attributes']!=80)) or
                (not kbd['baseline'] and any(kbd[k] for k in ('up','down','peak','auto_off'))) or
                (kbd['off'] and kbd['level']) or (not wide and kbd['peak']==64 and kbd['up']<2) or
                (not wide and not kbd['auto_off'] and not kbd['errors'] and
                 (kbd['up']-kbd['down'])*32!=kbd['level'])):
            raise ValueError('Invalid keyboard light counters')
        done=(complete and kbd['baseline'] and (kbd['peak']==255 and slider if wide else kbd['peak']==64) and kbd['up']>=2 and kbd['down']>=2
              and not kbd['errors'] and not kbd['level'] and kbd['off'] and not kbd['auto_off'])
        if fields.get('keyboard_light_trial')!=('EXERCISED' if done else 'INCOMPLETE'):
            raise ValueError('Inconsistent keyboard light result')
    if metadata.get('brightness'):
        names=('pwm_sampled','pwm_bound','pwm_cpu','pwm_cpu_duty','pwm_pch','pwm_pch_duty',
               'brightness_initial','brightness_final','brightness_writes','brightness_restored','pwm_released',
               'key_dim','key_raise','key_lowered','key_raised')
        if fields.get('typed')!='' or any(not re.fullmatch(r'[0-9]{1,10}',fields.get(k,'')) for k in names):
            raise ValueError('Missing brightness diagnostics')
        v={k:int(fields[k]) for k in names}
        if max(v.values())>0xffffffff or any(v[k]>1 for k in ('pwm_sampled','pwm_bound','pwm_released','brightness_restored')):
            raise ValueError('Invalid PWM measurements')
        if v['key_lowered']>v['key_dim'] or v['key_raised']>v['key_raise'] or v['key_lowered']+v['key_raised']>v['brightness_writes']:
            raise ValueError('Inconsistent key counts')
        duty=v['pwm_pch_duty']&65535
        if v['pwm_bound']:
            if not (v['pwm_sampled'] and v['pwm_cpu']==0 and v['pwm_pch']==0xc0000000 and
                    v['pwm_pch_duty']>>16==2777 and 139<=duty<=2777 and v['brightness_initial']==duty):
                raise ValueError('Unexpected brightness route')
            if v['brightness_restored'] and not 139<=v['brightness_final']<=2777:
                raise ValueError('Invalid final brightness duty')
        elif any(v[k] for k in ('brightness_writes','brightness_initial','brightness_final','brightness_restored')):
            raise ValueError('Unexpected brightness activity')
        keyboard=keyboard and v['key_dim']>0 and v['key_raise']>0
        adjusted=keyboard and fields.get('desktop_exit')=='PASS' and v['pwm_bound'] and v['pwm_released'] and v['brightness_restored'] and v['key_lowered'] and v['key_raised']
        if fields.get('brightness_trial')!=('EXERCISED' if adjusted else 'INCOMPLETE'):
            raise ValueError('Inconsistent brightness trial')
    else:
        keyboard=keyboard and fields.get('typed')=='AaZz09'
    covered = keyboard and all(n[k] for k in ('found','ready','reports','contact_reports','button_reports','lifts')) and \
        n['max_contacts']>=2 and not n['errors'] and not n['malformed']
    if fields.get('keyboard')!=('PASS' if keyboard else 'INCOMPLETE') or \
            fields.get('status')!=('CAPTURED' if covered else 'INCOMPLETE'):
        raise ValueError('Inconsistent capture coverage')
    if covered and any(not fields[k] for k in SAMPLES[:4]): raise ValueError('Missing coverage samples')
    if metadata.get('regular_desktop') and fields.get('desktop_session')!='apps':
        raise ValueError('Missing regular desktop session')
    if metadata.get('pointer') or 'pointer_trial' in fields:
        for key in ('pointer_motion','pointer_buttons','pointer_cancels','pointer_queue_overflows'):
            if not re.fullmatch(r'[0-9]{1,20}',fields.get(key,'')): raise ValueError('Invalid pointer measurement')
        if fields.get('desktop_exit') not in ('PASS','FAIL'): raise ValueError('Missing desktop result')
        exercised=covered and fields['desktop_exit']=='PASS' and int(fields['pointer_motion'])>0 and \
            int(fields['pointer_buttons'])>=2 and fields['pointer_cancels']=='0' and fields['pointer_queue_overflows']=='0'
        if 'desktop_held_motion' in fields or metadata.get('model') == 'MacBookAir6,2':
            held = fields.get('desktop_held_motion','')
            if not re.fullmatch(r'[0-9]{1,20}',held) or int(held)>int(fields['pointer_motion']):
                raise ValueError('Invalid desktop drag measurement')
            edges = int(fields['pointer_buttons'])
            exercised = exercised and int(held)>0 and edges>=4 and edges%2==0
        if fields.get('pointer_trial')!=('EXERCISED' if exercised else 'INCOMPLETE'):
            raise ValueError('Inconsistent pointer trial')
    if metadata.get('gestures') or 'gesture_trial' in fields:
        for key in ('gesture_scroll_events','gesture_typing_suppressed','gesture_palm_suppressed',
                    'gesture_max_touch_major','gesture_max_touch_minor'):
            if not re.fullmatch(r'[0-9]{1,20}',fields.get(key,'')): raise ValueError('Invalid gesture measurement')
        exercised=fields.get('pointer_trial')=='EXERCISED' and int(fields['gesture_scroll_events'])>0
        if metadata.get('model')=='MacBookAir6,2' or 'desktop_scroll_positive' in fields or 'desktop_scroll_negative' in fields:
            if fields.get('desktop_start_speed')!='4' or fields.get('desktop_start_options')!=('15' if metadata.get('tap_typing') else '1'):
                raise ValueError('Expected speed 4 with acceleration')
            directions = [fields.get('desktop_scroll_'+key,'') for key in ('positive','negative')]
            if any(not re.fullmatch(r'[0-9]{1,20}',v) for v in directions):
                raise ValueError('Invalid desktop scroll direction count')
            positive,negative=map(int,directions)
            if positive+negative>int(fields['gesture_scroll_events']):
                raise ValueError('Vertical events exceed total scroll count')
            exercised=exercised and positive>0 and negative>0
        if fields.get('gesture_trial')!=('EXERCISED' if exercised else 'INCOMPLETE'):
            raise ValueError('Inconsistent gesture trial')
    if metadata.get('tap_typing') or 'tap_typing_trial' in fields:
        for key in ('tap_primary','tap_secondary','input_policy_options'):
            if not re.fullmatch(r'[0-9]{1,20}',fields.get(key,'')): raise ValueError('Invalid tap/typing measurement')
        exercised=fields.get('gesture_trial')=='EXERCISED' and int(fields['tap_primary'])>0 and int(fields['gesture_typing_suppressed'])>0
        if metadata.get('model')=='MacBookAir6,2' or 'desktop_scroll_positive' in fields:
            if metadata.get('vertical_study') or 'desktop_vertical_commits' in fields:
                limits={'desktop_vertical_commits':positive+negative,
                        'desktop_tap_pending_frames':int(fields['contact_reports']),
                        'desktop_typing_two_frames':int(fields['gesture_typing_suppressed'])}
                for key,limit in limits.items():
                    if not re.fullmatch(r'[0-9]{1,20}',fields.get(key,'')) or int(fields[key])>limit:
                        raise ValueError('Invalid scroll diagnostics: '+key)
            presses=fields.get('desktop_secondary_presses','')
            if not re.fullmatch(r'[0-9]{1,20}',presses) or 2*int(presses)>int(fields['pointer_buttons']):
                raise ValueError('Invalid physical secondary press count')
            exercised=exercised and fields['input_policy_options']=='15' and int(fields['tap_secondary'])>0 and int(presses)>0
        else:
            exercised=exercised and fields['input_policy_options']=='14'
        if fields.get('tap_typing_trial')!=('EXERCISED' if exercised else 'INCOMPLETE'):
            raise ValueError('Inconsistent tap/typing trial')
    return fields


def collect(run):
    metadata = load(run); folder = folder_for(metadata['volume'])
    run = metadata['run']; path = folder/f'trackpad-{run}.txt'
    if path.is_symlink() or not path.is_file() or path.stat().st_size>8192: raise ValueError('No complete capture report')
    done=folder/f'trackpad-{run}.done'
    if done.is_symlink() or not done.is_file() or done.stat().st_size>128: raise ValueError('Missing completion marker')
    data = path.read_bytes(); completion = done.read_bytes(); fields = validate_result(metadata,data,completion)
    launch_file = RUNS/run/'launch.json'
    if not launch_file.exists() or json.loads(launch_file.read_text())['boot_id_before']==Path('/proc/sys/kernel/random/boot_id').read_text().strip():
        raise ValueError('No recorded host reboot for this capture')
    host.sync_file(RUNS/run/'report.txt',data)
    host.sync_file(RUNS/run/'report.done',completion)
    result = {'sha256':hashlib.sha256(data).hexdigest(),'fields':fields,'reboot_observed':True}
    if metadata.get('desktop_io'):
        directory=folder/f'desktop-{run}'
        if directory.is_symlink() or not directory.is_dir(): raise ValueError('Missing desktop I/O results')
        blobs=[]
        for name,limit in (('result.txt',2048),('ui.txt',2048),('payload.bin',256*1024)):
            item=directory/name
            if item.is_symlink() or not item.is_file() or item.stat().st_size>limit:
                raise ValueError(f'Missing/oversized desktop I/O {name}')
            blob=item.read_bytes(); blobs.append(blob)
            host.sync_file(RUNS/run/f'desktop-{name}',blob)
        result['desktop_io']=validate_io(run,*blobs)
        if metadata.get('desktop_timing'):
            item=directory/'timing.txt'
            if item.is_symlink() or not item.is_file() or item.stat().st_size>2048:
                raise ValueError('Missing/oversized desktop timing')
            timing=item.read_bytes(); host.sync_file(RUNS/run/'desktop-timing.txt',timing)
            result['desktop_timing']=validate_timing(run,timing)
            for key in ('io_clock','io_owner_count','io_owner_max_us','io_owner_p95_us','io_gate_count',
                        'io_gate_max_us','io_gate_p95_us','io_gate_syscall','io_usb_commands','io_usb_bytes','io_usb_flushes'):
                if not re.fullmatch(r'[0-9]{1,20}',fields.get(key,'')):
                    raise ValueError(f'Missing/invalid timing field: {key}')
            if fields['io_clock']!='1': raise ValueError('Missing kernel reference clock')
            t=result['desktop_timing']
            result['desktop_timing_gate']='MET' if timing_gate(t) else 'NEEDS_WORK'
            print(f"Desktop timing: {result['desktop_timing_gate']}; {t}")
        if metadata.get('desktop_text'):
            item=directory/'text.txt'
            if item.is_symlink() or not item.is_file() or item.stat().st_size>2048:
                raise ValueError('Missing/oversized desktop text timing')
            text=item.read_bytes(); host.sync_file(RUNS/run/'desktop-text.txt',text)
            t=validate_text(run,text); result['desktop_text']=t
            result['desktop_text_gate']='MET' if text_gate(t) else 'NEEDS_WORK'
            print(f"Desktop text: {result['desktop_text_gate']}; {t}")
        if metadata.get('desktop_timeline'):
            blobs=[]
            for name in ('work-clock.txt','input-clock.txt'):
                item=directory/name
                if item.is_symlink() or not item.is_file() or item.stat().st_size>2048:
                    raise ValueError(f'Missing/oversized desktop {name}')
                blob=item.read_bytes(); blobs.append(blob)
                host.sync_file(RUNS/run/f'desktop-{name}',blob)
            timeline=validate_timeline(run,*blobs); result['desktop_timeline']=timeline
            print(f"Workload duration: {timeline['workload_seconds']:.3f}s; first key: {timeline['first_key_phase']} workload; first pointer: {timeline['first_pointer_phase']} workload")
        print(f"Desktop + file work: {result['desktop_io']['status']}; {result['desktop_io']['worker']}; {result['desktop_io']['input_during_workload']}")
    host.sync_file(RUNS/run/'result.json',(json.dumps(result,indent=2)+'\n').encode())
    print(f"Trackpad capture {run}: {fields['status']}; keyboard={fields['keyboard']}")
    print(' '.join(f'{key}={fields[key]}' for key in ('reports','max_contacts','button_reports','lifts','malformed','errors')))
    print(f'Evidence: {RUNS/run}')
    if 'desktop_held_motion' in fields:
        print(f"Desktop motion={fields['pointer_motion']} held={fields['desktop_held_motion']} button edges={fields['pointer_buttons']}")
    if metadata.get('pointer'): print(f"Pointer trial: {fields['pointer_trial']} (physical feel still needs user feedback)")
    if 'desktop_scroll_positive' in fields:
        print(f"Desktop vertical scroll events: positive={fields['desktop_scroll_positive']} negative={fields['desktop_scroll_negative']}")
    if metadata.get('gestures'): print(f"Gesture trial: {fields['gesture_trial']}; scroll events={fields['gesture_scroll_events']}; typing suppressed={fields['gesture_typing_suppressed']}; broad-contact suppressed={fields['gesture_palm_suppressed']}")
    if metadata.get('audio'):
        print(' '.join(k+'='+v for k,v in fields.items() if k.startswith('audio_')))
        exercised=audio_result(fields)
        print('Audio controls and routing:', 'EXERCISED' if exercised else 'INCOMPLETE', '(confirm audible output separately)')
        return exercised
    if metadata.get('brightness'):
        print(f"Brightness {fields['brightness_trial']} F1={fields['key_dim']} F2={fields['key_raise']} writes={fields['brightness_writes']} restored={fields['brightness_restored']}")
        if metadata.get('power'):
            print(f"Power {fields['power_trial']} AC samples={fields['power_ac_samples']} battery samples={fields['power_dc_samples']} fresh={fields['power_fresh']} SOC={fields['power_soc']}")
            if metadata.get('sensors'):
                print(f"Sensors {fields['sensor_trial']} fan_millirpm={fields['fan_millirpm']} LKSB={fields['lksb_match']} F5={fields['key_f5']} F6={fields['key_f6']}")
                if metadata.get('keyboard_light'):
                    print(f"Keyboard light {fields['keyboard_light_trial']} peak={fields['kbd_peak']} off command={fields['kbd_off']} errors={fields['kbd_errors']}")
                    return fields['brightness_trial']==fields['keyboard_light_trial']=='EXERCISED'
                return fields['brightness_trial']==fields['sensor_trial']=='EXERCISED'
            return fields['brightness_trial']==fields['power_trial']=='EXERCISED'
        return fields['brightness_trial']=='EXERCISED'
    if metadata.get('vertical_study'):
        print(f"Vertical starts from taps={fields['desktop_vertical_commits']}, pending frames={fields['desktop_tap_pending_frames']}, typing-filtered pairs={fields['desktop_typing_two_frames']}")
    if metadata.get('tap_typing'): print(f"Tap/typing trial: {fields['tap_typing_trial']}; primary taps={fields['tap_primary']}; secondary taps={fields['tap_secondary']}")
    return (not metadata.get('tap_typing') or fields['tap_typing_trial']=='EXERCISED') and fields['status']=='CAPTURED' and (not metadata.get('pointer') or fields['pointer_trial']=='EXERCISED') and (not metadata.get('gestures') or fields['gesture_trial']=='EXERCISED') and (not metadata.get('desktop_io') or result['desktop_io']['status']=='EXERCISED') and (not metadata.get('desktop_timing') or result['desktop_timing_gate']=='MET') and (not metadata.get('desktop_text') or result['desktop_text_gate']=='MET')


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action',choices=('prepare','run','collect'))
    parser.add_argument('--air62',action='store_true',help='Prepare compact MacBookAir6,2 raw, pointer, scrolling or tap/typing capture with USB identity checks')
    parser.add_argument('--desktop-io',action='store_true',help='Run desktop input with bounded USB file work')
    parser.add_argument('--audio',action='store_true',help='Air6,2 attended speaker, jack and volume-key trial')
    parser.add_argument('--full-range',action='store_true',help='Attended Air6,2 F5/F6 and Settings trial')
    parser.add_argument('--keys',action='store_true',help='Attended Air6,2 keyboard illumination from off')
    parser.add_argument('--sensors',action='store_true',help='Air6,2 CPU, fan and keyboard illumination discovery')
    parser.add_argument('--power',action='store_true',help='Air6,2 read-only battery and AC cycle')
    parser.add_argument('--brightness',action='store_true',help='Air6,2 guarded backlight and physical keys with automatic report')
    parser.add_argument('--regular-desktop',action='store_true',help='Run the regular Air6,2 desktop and open the checklist in Text')
    parser.add_argument('--tap-typing',action='store_true',help='Explicit desktop tap-to-click and typing suppression trial')
    parser.add_argument('--gestures',action='store_true',help='Prepare scrolling and accidental-touch trial')
    parser.add_argument('--pointer',action='store_true',help='Prepare an interactive desktop pointer trial')
    parser.add_argument('--keep-previous',action='store_true',help='Retain the previous installed recovery release during launch')
    parser.add_argument('--uuid'); parser.add_argument('--run')
    args=parser.parse_args()
    try:
        if (args.air62 or args.regular_desktop or args.brightness or args.power or args.sensors or args.keys or args.full_range or args.audio) and args.action != 'prepare':
            parser.error('--air62, --audio, --full-range, --keys, --sensors, --power, --brightness and --regular-desktop are only valid with prepare')
        if args.action=='prepare':
            if not args.uuid: parser.error('prepare requires --uuid')
            prepare(args.uuid,args.pointer,args.gestures,args.desktop_io,args.tap_typing,air62=args.air62,regular=args.regular_desktop,brightness=args.brightness,power=args.power,sensors=args.sensors,keys=args.keys,full_range=args.full_range,audio=args.audio)
        elif args.action=='run': launch(args.run,keep_previous=args.keep_previous)
        elif not collect(args.run): raise SystemExit(2)
    except (OSError,ValueError,RuntimeError,KeyError,subprocess.CalledProcessError) as error:
        parser.exit(1,f'trackpad-test: {error}\n')
