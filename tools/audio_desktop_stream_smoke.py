#!/usr/bin/env python3
"""Exercise the Sound controls against the real HDA worker in a disposable VM."""
import os
import argparse
from pathlib import Path
import re
import shutil
import socket
import struct
import subprocess
import tempfile
import time
import json
from audio_smoke import open_qemu_wave
from audio_stream_smoke import fixture, input_provenance
from array import array
import displayd_resolution_smoke as boot
from desktop_foundation_smoke import QMP
from displayd_frame_smoke import stop_process


USB_LOAD = b'''for chunk in 1 2 3 4 5 6 7 8; do
    dd if=/dev/zero bs=16384 count=64 status=none || exit 1
    sleep 1
done
'''


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--codec-timer',choices=['on','off'],default='off')

    args=parser.parse_args();args.usb_io=True
    properties=subprocess.check_output(['qemu-system-x86_64','-device','hda-duplex,help'],text=True)
    codec='hda-duplex,audiodev=capture'
    codec_timer=args.codec_timer
    if 'use-timer=' in properties:
        codec+=f',use-timer={codec_timer}'
    elif codec_timer=='on':
        parser.error('the installed QEMU hda-duplex device does not support use-timer')
    else:
        codec_timer='default'
    root=Path(__file__).resolve().parents[1];out=root/'build/review/audio-desktop-stream';out.mkdir(parents=True,exist_ok=True)
    (out/'result.json').unlink(missing_ok=True)
    original=boot.make_limine_conf
    boot.make_limine_conf=lambda w,h:original(w,h)+'    cmdline: srvros.audio=hda'+(' srvros.usb-storage=rw' if args.usb_io else '')+'\n'
    output=b'';consumed=0
    with tempfile.TemporaryDirectory(prefix='srvros-audio-settings-') as directory:
        tmp=Path(directory)
        from exfat_test_image import ExfatFixture
        payload,expected=fixture(60)
        disk=ExfatFixture((root/'build/srvros.exfat').read_bytes())
        disk.add_directory_files('audio-test',{'stereo.wav':payload,'usb-load.sh':USB_LOAD})
        (tmp/'disk.exfat').write_bytes(disk.data)
        iso=boot.build_iso(str(root),str(tmp),1280,800,os.environ.copy());port=boot.choose_port(30001,38000)
        command=['qemu-system-x86_64','-M','q35','-m','512M','-icount','shift=auto','-cdrom',iso,'-boot','d',
            '-drive',f'if=none,id=disk,file={tmp}/disk.exfat,format=raw','-device','ich9-ahci,id=ahci','-device','ide-hd,drive=disk,bus=ahci.0',
            '-device','qemu-xhci,id=xhci',
            '-device','ich9-intel-hda','-device',codec,'-trace','enable=hda_audio_overrun',
            '-audiodev',f'wav,id=capture,path={out}/tone.wav,out.frequency=48000,timer-period=1000',
            '-serial',f'tcp:127.0.0.1:{port},server=on,wait=off','-qmp',f'unix:{tmp}/qmp,server=on,wait=off',
            '-display','none','-monitor','none','-no-reboot']
        if args.usb_io:
            usb_disk=tmp/'usb.img';source=tmp/'usb-volume.img'
            with source.open('wb') as target:target.truncate(128*8*1024*1024)
            subprocess.run(['/usr/sbin/mkfs.exfat','-c','128K',str(source)],check=True,stdout=subprocess.DEVNULL)
            mbr=bytearray(512);mbr[450]=7;struct.pack_into('<II',mbr,454,2048,source.stat().st_size//512);mbr[510:]=b'\x55\xaa'
            with usb_disk.open('wb') as target,source.open('rb') as content:
                target.write(mbr);target.seek(2048*512);shutil.copyfileobj(content,target)
            command+=['-drive',f'if=none,id=stick,file={usb_disk},format=raw','-device','usb-storage,drive=stick,bus=xhci.0']
        (out/'provenance.json').write_text(json.dumps(input_provenance(root,iso,tmp/'disk.exfat',codec_timer),indent=2)+'\n')
        with (out/'qemu.txt').open('w') as errors:
            process=subprocess.Popen(command,stdout=errors,stderr=errors)
            qmp=None
            try:
                serial=boot.connect_serial(port,20);serial.settimeout(.2);qmp=QMP(tmp/'qmp')
                def wait(marker,timeout=45):
                    nonlocal output,consumed
                    end=time.monotonic()+timeout
                    while marker not in output[consumed:]:
                        if not consumed:qmp.boot_if_menu_stalled(output,time.monotonic()-(end-timeout))
                        if time.monotonic()>end or process.poll() is not None:
                            qmp.call('screendump',{'filename':str(out/'failure.ppm')})
                            raise RuntimeError(f'Missing {marker!r}; see {out}')
                        try:output+=serial.recv(16384)
                        except socket.timeout:pass
                    consumed=output.index(marker,consumed)+len(marker)
                def shortcut(keys):
                    qmp.call('human-monitor-command',{'command-line':f'sendkey {keys}'});time.sleep(.3)
                pointer=[24,56]
                def click(x,y):
                    qmp.mouse(x-pointer[0],y-pointer[1]);pointer[:]=[x,y];qmp.mouse(0,0,1);qmp.mouse(0,0,0)
                def shot(name):
                    time.sleep(.5);qmp.call('screendump',{'filename':str(out/f'{name}.ppm')})
                def wait_pixel(name,x,y,color,timeout=15):
                    path=out/f'{name}.ppm'
                    end=time.monotonic()+timeout
                    while time.monotonic()<end:
                        qmp.call('screendump',{'filename':str(path)})
                        frame=path.read_bytes()
                        header=re.match(rb'P6\s+(\d+)\s+(\d+)\s+255\s',frame)
                        if not header:
                            raise RuntimeError(f'Invalid screenshot: {path}')
                        at=header.end()+(y*int(header[1])+x)*3
                        if frame[at:at+3]==color:
                            return
                        time.sleep(.2)
                    raise RuntimeError(f'{name} did not render; see {path}')
                def written():
                    return next(s['stats']['wr_bytes'] for s in qmp.call('query-blockstats') if s.get('device')=='stick')
                def throttle(write_rate):
                    qmp.call('block_set_io_throttle',{'device':'stick','bps':0,'bps_rd':0,'bps_wr':write_rate,'iops':0,'iops_rd':0,'iops_wr':0})
                def type_text(text):
                    keys={' ':'spc','/':'slash','.':'dot','=':'equal',';':'semicolon','-':'minus','\n':'ret','$':'4','?':'slash','&':'7','>':'dot'}
                    for char in text:qmp.key(keys.get(char,char.lower()),char.isupper() or char in '$?&>')
                wait(b'srv> ',100);assert b'audio: state=2' in output
                if args.usb_io:
                    serial.sendall(b'mount usb0p1 /usb\n');wait(b'exfat: mounted /usb');wait(b'srv> ')
                serial.sendall(b'run /fat/bin/deskd --apps-trace\n');wait(b'desktools: starting role=text');wait(b'deskd: commit')
                click(890,750);wait(b'deskterm: ready shell=');wait(b'deskd: commit')
                type_text('playwav /fat/audio-test/stereo.wav > /fat/pcm-result.txt 2>&1 &\n')
                deadline=time.monotonic()+30
                while (out/'tone.wav').stat().st_size<192000:
                    assert time.monotonic()<deadline,'PCM stream did not start'
                    output+=boot.read_for(serial,.1)
                # Pace the USB writer in bursts so there is room to load
                # the Settings executable between synchronous writes.
                throttle(256*1024);before=written()
                type_text('sh /fat/audio-test/usb-load.sh > /usb/audio-load.bin &\n')
                deadline=time.monotonic()+60
                while written()-before<65536:
                    assert time.monotonic()<deadline,'USB writer did not start'
                    output+=boot.read_for(serial,.1)
                assert written()-before<8*1024*1024,'Missed USB writer overlap'
                type_text('echo responsive > /fat/pcm-input.txt\n')
                click(790,750);wait(b'desktools: starting role=settings');wait(b'deskd: commit')
                # Under USB load, a pending click can outlast a following key
                # press. Observe the Devices underline and the Stop button's
                # top border before sending input to the next control.
                click(559,188)
                wait_pixel('devices-tab',600,202,b'\x26\x74\xb8')
                shortcut('pgdn')
                wait_pixel('stream-controls-owned',285,388,b'\x8d\x99\xa5')
                assert written()-before<8*1024*1024,'Writer ended before Stop test'
                overlap_capture_frames=((out/'tone.wav').stat().st_size-44)//4
                click(285,404);wait(b'desktools: sound operation=2 accepted=1');time.sleep(1)
                shot('stream-stopped');click(170,404);wait(b'desktools: sound operation=1 accepted=1');time.sleep(1)
                overlap_bytes=written()-before;assert overlap_bytes<8*1024*1024
                throttle(0)
                click(890,750);type_text('wait; exit 0\n');wait(b'deskterm: shell exited status=0',90)
                assert written()-before>overlap_bytes
                shortcut('f10');shortcut('end');shortcut('ret');wait(b'deskd: exited',60);wait(b'srv> ')
                serial.sendall(b'audio\n');wait(b'tests_started=1 tests_completed=1');wait(b'srv> ')
                if args.usb_io:
                    serial.sendall(b'fsck /usb\n');wait(b'errors=0 ok');wait(b'srv> ')
                    serial.sendall(b'unmount /usb\n');wait(b'exfat: unmounted /usb');wait(b'srv> ')
                assert b'exception:' not in output and b'deskd: FAIL' not in output
                assert not any(marker in output for marker in (b'reason=ordered-input-overflow',b'reason=input-timeout',b'reason=client-timeout'))
                qmp.call('quit');process.wait(timeout=10)
            except Exception:
                if qmp is not None and process.poll() is None:
                    qmp.call('screendump',{'filename':str(out/'failure.ppm')})
                raise
            finally:
                stop_process(process);(out/'serial.txt').write_bytes(output);shutil.copyfile(tmp/'disk.exfat',out/'guest.exfat')
        saved=ExfatFixture((tmp/'disk.exfat').read_bytes())
        assert saved.read('pcm-input.txt')==b'responsive\n'
        assert b'playback stopped or failed' in saved.read('pcm-result.txt')
        assert b'audio-pcm: state=5 owner=0' in output
        assert re.search(rb'audio-pcm: state=5 owner=0[^\r\n]*underruns=0',output),'PCM starved during USB writes'
        if args.usb_io:
            from exfat_test_image import ExfatFixture,check_clean_image
            volume=tmp/'usb-volume.img';volume.write_bytes(usb_disk.read_bytes()[2048*512:])
            stored=ExfatFixture(volume.read_bytes())
            assert stored.read('audio-load.bin')==bytes(8*1024*1024),'USB writer output was not preserved'
            check_clean_image(volume)
    with open_qemu_wave(out/'tone.wav') as wav:
        assert (wav.getframerate(),wav.getnchannels(),wav.getsampwidth())==(48000,2,2)
        captured=array('h',wav.readframes(overlap_capture_frames))
    assert len(captured)==overlap_capture_frames*2 and overlap_capture_frames>6*48000
    errors=[abs(captured[i]-int(expected[i]/4)) for i in range(9600*2,len(captured))]
    assert max(errors)<=2,('PCM discontinuity during desktop/USB activity',max(errors))
    report=dict(status='PASS',max_sample_error=max(errors),usb_write_overlap=True,verified_pcm_frames=overlap_capture_frames,underruns=0,codec_timer=codec_timer,input_file_verified=True,stop_canceled_stream=True,test_tone_after_stop=True)
    (out/'result.json').write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report,indent=2))

if __name__=='__main__':main()
