"""Unattended GPU trial on disposable disks. Q35 must refuse physical probes."""
from pathlib import Path
import sys,subprocess as sp,time,json,tempfile,re
here=Path(__file__).resolve().parent
root=here.parent
sys.path.insert(0,str(root/'tools'))
import hardware_boot as b
from hardware_boot_smoke import make_disk,wait_for,default_ovmf_path,has_fatal_exception
from trackpad_capture_smoke import workspace_disk
from exfat_test_image import ExfatFixture,check_clean_image
from pro121_cycle import verify_exit
if not __debug__: raise RuntimeError('Assertions required')
r=sys.argv[1]
fixture=sys.argv[2:]==['--ram-owner']
shapes=sys.argv[2:]==['--shapes']
damage=sys.argv[2:]==['--damage']
hybrid=sys.argv[2:]==['--hybrid']
paths=sys.argv[2:]==['--paths']
balanced=sys.argv[2:]==['--balance']
selective=shapes or damage or hybrid or paths or balanced or sys.argv[2:]==['--select']
publish=selective or sys.argv[2:]==['--publish']
cache=publish or sys.argv[2:]==['--cache']
pat=sys.argv[2:]==['--pat']
held=pat or sys.argv[2:]==['--held']
controls=held or cache or sys.argv[2:]==['--controls']
launch=sys.argv[2:]==['--launch']
wide=launch or sys.argv[2:]==['--wide']
coop=wide or sys.argv[2:]==['--coop']
dispatch=coop or sys.argv[2:]==['--dispatch']
glide=dispatch or sys.argv[2:]==['--glide']
burst=glide or sys.argv[2:]==['--burst']
assert fixture or controls or burst or len(sys.argv)==2
sweep_vm=r=='--sweep-vm'
phase_vm=sweep_vm or r=='--phase-vm'
motion=phase_vm or r=='--motion-vm'
scan_vm=motion or r=='--scan-vm'
if scan_vm:
 import shutil
 scratch=tempfile.TemporaryDirectory()
 stage=Path(scratch.name)/'payload'
 (stage/'loader').mkdir(parents=True)
 version='ram-usb-v1-pro121-auto-desktop-8adf57e0'
 shutil.copyfile(root/'build/limine-binary/BOOTX64.EFI',stage/'loader/BOOTX64.EFI')
 for name in ('srvros.elf','initramfs.tar'):
  folder='build/pro121-motion' if motion and name=='initramfs.tar' else 'build/pro121-scan'
  if phase_vm: folder="build/pro121-phase"
  if sweep_vm and name=="initramfs.tar": folder="build/pro121-sweep"
  shutil.copyfile(root/folder/name,stage/name)
 assert b'pro121-scan-check:' in (stage/'srvros.elf').read_bytes()
 hashes={name:b.digest(stage/name) for name in b.FILES if not name.endswith('limine.conf')}
 r=b.release_id(hashes,version)
 for name in ('limine.conf','loader/limine.conf'):
  (stage/name).write_text(b.limine_config(r,version))
  hashes[name]=b.digest(stage/name)
 (stage/'manifest.json').write_text(json.dumps(dict(release=r,sha256=hashes,config_version=version)))
else:
 stage=b.STAGE/r
manifest=b.verify(stage,r)
if controls or burst:
 assert not scan_vm and not manifest['git_dirty']
 token=b'pro121-pat: views=' if pat else b'pro121-held: result=' if held else b'pro121-cache: result=' if cache else b'pro121-scan-check:' if burst else b'pro121-controls: batches='
 assert token in (stage/'srvros.elf').read_bytes()
assert manifest['config_version']==(b.PRO121_SHAPES_VERSION if shapes else b.PRO121_DAMAGE_VERSION if damage else b.PRO121_HYBRID_VERSION if hybrid else b.PRO121_PATHS_VERSION if paths else b.PRO121_BALANCE_VERSION if balanced else b.PRO121_SELECT_VERSION if selective else b.PRO121_PUBLISH_VERSION if publish else b.PRO121_PAT_VERSION if pat else b.PRO121_HELD_VERSION if held else b.PRO121_CACHE_VERSION if cache else 'ram-usb-v1-pro121-auto-desktop-8adf57e0')
logs=root/'build/review'/('auto-121-'+str(time.time_ns()))
logs.mkdir(parents=True)
print(logs,flush=True)
with tempfile.TemporaryDirectory() as tmp:
 t=Path(tmp); volume=t/'volume'; stick=t/'usb'; esp=t/'esp'; loader=t/'boot.efi'; cfg=t/'grub.cfg'
 cfg.write_text(b.grub_config('5352-5652',r))
 sp.run(['grub-script-check',str(cfg)],check=True)
 sp.run(['grub-mkstandalone','-O','x86_64-efi','--locales=','--fonts=','--modules=part_gpt fat chain search search_fs_uuid normal serial terminal','-o',str(loader),f'boot/grub/grub.cfg={cfg}'],check=True)
 # Keep the exact release untouched. Fixture evidence cannot authorize installation.
 payload=stage
 if fixture:
  import shutil
  payload=t/'fixture'
  shutil.copytree(stage,payload)
  shutil.copyfile(root/'build/pro121-vm/srvros.elf',payload/'srvros.elf')
 elf=payload/'srvros.elf'
 assert (b'vm-blit-owner' in elf.read_bytes())==fixture
 assert b'vm-blit-owner' not in (stage/'srvros.elf').read_bytes()
 make_disk(esp,loader,payload,r)
 with volume.open('wb') as f: f.truncate(128*1024*1024)
 sp.run(['mkfs.exfat','-c','128K',str(volume)],check=True,stdout=sp.DEVNULL)
 sp.run(['tune.exfat','-I','0x8adf57e0',str(volume)],check=True,stdout=sp.DEVNULL)
 ex=ExfatFixture(volume.read_bytes())
 files={'.workspace':b'SRVROS-WORKSPACE-V1 8adf57e0\n','welcome.sh':b'X'*47,'README.txt':b'R'*417}
 for i,size in enumerate((1174,1302,1608)):
  for ext,count in [('req',25),('done',35),('txt',size)]:
   files[f'trackpad-{i:016x}.{ext}']=bytes([65+i])*count
 ex.add_directory_files('srvros-work',files)
 workspace_disk(stick,bytes(ex.data),'gpt')
 sessions=[]
 for i in (1,):
  serial=logs/f'boot{i}.log'; qmp=t/f'qmp{i}'
  cmd=['qemu-system-x86_64','-accel','kvm','-cpu','host','-M','q35','-m','2G','-drive',f'if=pflash,format=raw,readonly=on,file={default_ovmf_path()}','-drive',f'format=raw,file={esp}','-serial',f'file:{serial}','-qmp',f'unix:{qmp},server=on,wait=off','-monitor','none','-display','none','-no-reboot','-device','qemu-xhci,id=xhci','-device','usb-kbd,bus=xhci.0','-drive',f'if=none,id=stick,format=raw,file={stick}','-device','usb-storage,drive=stick,bus=xhci.0','-vga','none','-device','VGA,vgamem_mb=64,xres=2560,yres=1600','-smbios','type=1,manufacturer=Apple Inc.,product=MacBookPro12,,1']
  p=sp.Popen(cmd)
  try:
   def wait(key,seconds=60):
    text=wait_for(serial,lambda s:key in s,p,seconds)
    print(i,key,flush=True);return text
   if motion or wide:
    import socket
    from uefi_usb_smoke import qmp_command
    label='pro121-wide-manual: x=' if wide else 'pro121-cycle: interactive Help x='
    startup=wait(label,180)
    x,y,width=map(int,re.search(re.escape(label)+r'(\d+) y=(\d+) width=(\d+)',startup).groups())
    with socket.socket(socket.AF_UNIX,socket.SOCK_STREAM) as sock:
     sock.settimeout(5)
     sock.connect(str(qmp))
     sock.recv(4096)
     qmp_command(sock,{"execute":"qmp_capabilities"})
     def pointer(kind,**data):
      qmp_command(sock,{"execute":"input-send-event","arguments":{"events":[{"type":kind,"data":data}]}})
      time.sleep(.08)
     if sweep_vm or wide:
      for axis,distance in (('x',x+width//2-24),('y',y+18-56)):
       while distance:
        delta=max(-60,min(60,distance))
        pointer('rel',axis=axis,value=delta)
        distance-=delta
      if wide:
       if launch:
        # Return to the same grab point. Cover each copy tier on
        # independent presses and reversals, with two third-tier geometries.
        for dx,dy in ((64,16),(96,24),(126,68),(120,88)):
         pointer('btn',button='left',down=True)
         for direction in ([1]*3+[-1]*3+[1,-1])*2:
          events=[dict(type='rel',data=dict(axis=axis,value=direction*delta))
                  for axis,delta in (('x',dx),('y',dy))]
          qmp_command(sock,{"execute":"input-send-event","arguments":{"events":events}})
          time.sleep(.06)
         pointer('btn',button='left',down=False)
       else:
        pointer('btn',button='left',down=True)
        for delta in [36]*10+[-36]*10:
         pointer('rel',axis='x',value=delta)
        pointer('btn',button='left',down=False)
      for slot in range(1,1 if wide else 5):
       wait(f'pro121-sweep-start: {slot}',60)
       if slot%2: pointer('btn',button='left',down=True)
       step=5 if slot%2 else 15
       for delta in [step]*12+[-step]*12:
        pointer('rel',axis='x',value=delta)
       if not slot%2: pointer('btn',button='left',down=False)
     else:
      for phase in range(1,5):
       wait(f'pro121-motion-phase: {phase} ',60)
       if phase==3:
        for axis,distance in (('x',x+width//2-24),('y',y+18-56)):
         while distance:
          delta=max(-60,min(60,distance))
          pointer('rel',axis=axis,value=delta)
          distance-=delta
        pointer('btn',button='left',down=True)
       for delta in [8]*12+[-8]*12:
        pointer('rel',axis='x',value=delta)
      pointer('btn',button='left',down=False)
   else:
    wait('deskhelp: page=laptop-trial',180)
   assert p.wait(timeout=180)==0
   text=serial.read_text(errors='replace')
   assert 'pro121-cycle: USB clean, returning to Ubuntu' in text
   assert 'reboot: ACPI reset' in text
   assert 'desktop-trial: desktop returned=yes USB unmounted=yes' in text
   assert 'srvros.sensors=cpu srvros.smc=read-only srvros.pro121-power=read-only srvros.pro121-brightness=trial srvros.audio=pro121' in text
   assert 'pro121-backlight: provider=unavailable identity mismatch' in text
   assert 'srvros.bcm43602=inventory srvros.bcm43602-dma=engines' in text
   option='srvros.pro121-cache=inventory' if cache else 'srvros.pro121-wake=cooperative-efi'
   if publish:
    option+=' srvros.pro121-publish=cpu'
    if shapes: option+=' srvros.pro121-select=shapes'
    elif damage: option+=' srvros.pro121-select=damage'
    elif hybrid: option+=' srvros.pro121-select=hybrid'
    elif paths: option+=' srvros.pro121-select=paths'
    elif balanced: option+=' srvros.pro121-select=balanced'
    elif selective: option+=' srvros.pro121-select=lines'
    assert not re.search(r'^(?:p121d|pro121-(?:shapes|damage|hybrid|paths|balance|select|publish|private|gt|wake|retire|pat|controls)):',text,re.M)
   if held:
    option+=' srvros.pro121-held=readers'
    if pat: option+=' srvros.pro121-pat=observe'
    assert not re.search(r'^pro121-(pat|held|cache|private|gt|wake|retire):',text,re.M)
   assert 'srvros.pro121-display=observe srvros.pro121-ggtt=read-only srvros.pro121-fences=read-only srvros.pro121-private=ram '+option in text
   if cache:
    assert 'srvros.pro121-wake=' not in text and 'pro121-cache:' not in text
   assert 'pro121-traffic:' not in text
   assert "pro121-dsl:" not in text
   assert "pro121-blit:" not in text
   assert "pro121-upload-check:" not in text
   assert 'pro121-time:' not in text
   assert 'pro121-guard:' not in text
   assert 'pro121-bcs:' not in text
   assert 'pro121-init:' not in text
   assert 'pro121-port:' not in text
   assert 'pro121-retire:' not in text
   assert 'pro121-route:' not in text and 'pro121-hdau:' not in text and 'pro121-peer:' not in text
   assert 'pro121-wake:' not in text and 'pro121-queue:' not in text
   assert 'pro121-ggtt:' not in text and 'pro121-fences:' not in text and 'pro121-psr:' not in text and 'pro121-cpu:' not in text and 'pro121-private:' not in text and 'pro121-page:' not in text and 'pro121-class:' not in text and 'pro121-shared:' not in text and 'pro121-gt:' not in text
   assert 'pro121-display: refused prerequisites' in text
   assert 'pro121-scan-end:' not in text and 'pro121-pair:' not in text and 'pro121-private:' not in text
   assert 'intel-display-observe: v=1' not in text
   assert 'bcm43602: refused identity' in text
   assert 'WIFI DMA 01  Checking PCI requester and fencing card' in text
   assert 'bcm43602-ssd:' not in text and 'bcm43602-pin:' not in text
   assert 'bcm43602-engine' not in text and 'bcm43602-owners:' not in text and 'WIFI DMA 04' not in text
   assert 'bcm43602-peer' not in text
   assert 'WIFI DMA 02' not in text and 'bcm43602-dma:' not in text and 'bcm43602-fw=' not in text
   assert 'bcm43602-fw:' not in text and 'bcm43602-copy:' not in text
   assert 'WIFI 02  Checking PCI' not in text
   assert 'bcm43602-cr4:' not in text
   assert 'bcm43602-msg:' not in text and 'bcm43602-queue:' not in text and 'WIFI 11A' not in text
   assert 'bcm43602-control:' not in text and 'WIFI 11B' not in text
   assert 'bcm43602-layout:' not in text and 'bcm43602-bank:' not in text
   assert 'bcm43602-rom:' not in text and 'bcm43602: captured=' not in text
   assert 'pro121-audio: provider=unavailable firmware mismatch' in text
   assert 'audio: state=1 ' in text and 'audio: controller=' not in text
   assert 'pro121-power: quiesced=1' in text and 'pro121-power: generation=' not in text
   assert 'workspace-devices: smc_state=1 flags=0x0000000000000000 fan_millirpm=0 sample_us=0 samples=0' in text
   assert 'pro121-backlight: initial_duty=0 last_duty=0 writes=0 low=0 high=0 restored=0' in text
   assert 'tests_started=0 tests_completed=0' in text and 'audio: controller=' not in text
   assert 'diagnostics saved=yes' in text and not has_fatal_exception(text)
   sessions.append(re.search('workspace-log: directory=/work/([^ ]+) ',text)[1])
  finally:
   if p.poll() is None: p.terminate();p.wait(timeout=10)
  with stick.open('rb') as f:
   f.seek(2048*512);volume.write_bytes(f.read(128*1024*1024))
  print(check_clean_image(volume),flush=True)
  saved=ExfatFixture(volume.read_bytes())
  for session in sessions:
   assert b'bcm43602: refused identity' in saved.read(session+'/boot.log')
   assert r.encode() in saved.read(session+'/boot.log')
   verify_exit(saved.read(session+'/exit.log').decode(errors='replace'),motion=motion)
   if controls or burst:
    assert 'pro121-controls:' not in text and 'pro121-timer:' not in text
    assert 'pro121-scan:' not in text and 'pro121-scan-check:' not in text
    assert b.verify(stage,r)==manifest
    end=logs/'vm-exit.log'
    end.write_bytes(saved.read(session+'/exit.log'))
    proof=dict(status='PASS',release=r,workspace_table='gpt',manifest_sha256=b.digest(stage/'manifest.json'),
               exit_sha256=b.digest(end),serial_sha256=b.digest(serial),pro121_refused=True,
               saved=True,unmounted=True,automatic_reset=True)
    if held:
     assert not re.search(rb'^pro121-(pat|held|cache|private|gt|wake|retire|controls):',end.read_bytes(),re.M)
     proof['held_refused']=True
     if pat: proof['pat_refused']=True
    if cache:
     assert b'pro121-cache:' not in end.read_bytes()
     proof['cache_refused']=True
     if publish:
      assert not re.search(rb'^(?:p121d|pro121-(?:shapes|damage|hybrid|paths|balance|select|publish|private|gt|wake|retire|pat|controls)):',end.read_bytes(),re.M)
      proof['publish_refused']=True
      if selective: proof['select_refused']=True
      if balanced: proof['balance_refused']=True
      if paths: proof['paths_refused']=True
      if damage or shapes:
       if shapes: from pro121_shapes_trial import verify_early
       else: from pro121_damage_trial import verify_early
       for name in ('boot.log','session-a.log','exit.log'):
        verify_early(saved.read(session+'/'+name))
       proof['shapes_refused' if shapes else 'damage_refused']=True
       proof['early_log_verified']=True
      if hybrid: proof['hybrid_refused']=True
    if wide:
     from pro121_wide import measure
     proof['wide']=measure(end.read_text(errors='replace'),vm=True)
     assert proof['wide']['manual']==16
     if launch:
      turn=proof['wide']['turn']
      # Q35 exercises synthetic retries only. Confirm that both fourth-tier
      # unions pass through desktop_present in both directions.
      assert '3000' in turn['tiers']
      jumps=proof['wide']['frames'][92:96]
      assert [(f['dx'],f['dy']) for f in jumps]==[(742,262),(-742,-262),(652,274),(-652,-274)]
      assert all(f['status']==['control'] and f['budgets_us']==[3000] for f in jumps)
      shared=turn['shared']
      assert shared['multi'] and shared['max_requested_us']==6000
      assert all(u['requested_us']==(6000 if u['count']>1 else 100) for u in shared['updates'])
      assert turn['tiers']['2400']['rectangles']>=24
      assert len(turn['release_us'])==4
      assert turn['starts']==turn['releases']==4
      for kind in ('first','reverse'):
       budgets={r['budget_us'] for batch in turn['batches'] if batch['kind']==kind
                for r in batch['rectangles']}
       assert {1650,1800,2400}<=budgets
      guard=proof['wide']['guard']
      assert guard['moves']>=32 and guard['span_us']>=1500000 and guard['released_after_motion']
      assert guard['phases']['sustained']['controls']>=guard['moves']
      assert proof['wide']['diagonal']['manual']==16
      assert {f['dx']>0 for f in proof['wide']['frames'][96:]}=={True,False}
      assert proof['wide']['launch']['exercised']==proof['wide']['launch']['rectangles']
      assert not proof['wide']['launch']['admitted']
    elif coop:
     from pro121_coop import measure
     proof['coop']=measure(end.read_text(errors='replace'),vm=True)
    elif dispatch:
     from pro121_dispatch import measure
     proof['dispatch']=measure(end.read_text(errors='replace'),vm=True)
    elif glide:
     from pro121_glide import measure
     proof['glide']=measure(end.read_text(errors='replace'),vm=True)
    elif burst:
     from pro121_burst_trace import measure
     proof['burst']=measure(end.read_text(errors='replace'),vm=True)
    (logs/'hardware-grub-result.json').write_text(json.dumps(proof,indent=2))
    print('PASS Q35 automatic control observation refusal and clean reset',r,flush=True)
    sys.exit(0)
   if motion:
    from pro121_retry import retry_report
    if phase_vm:
     from pro121_phase import phase_report as retry_report
    if sweep_vm:
     from pro121_sweep import sweep_report as retry_report
    result=retry_report(saved.read(session+'/exit.log').decode(),vm=True)
    if phase_vm: (logs/"phase-exit.log").write_bytes(saved.read(session+"/exit.log"))
    assert 'pro121-scan-check:' not in text and b.verify(stage,r)==manifest
    print('PASS Q35 motion',result['counts'],r,flush=True)
    scratch.cleanup()
    sys.exit(0)
   if scan_vm:
    end=saved.read(session+'/exit.log').decode(errors='replace')
    match=re.findall(r'pro121-scan: probes=96 fits=0 deferred=0 fallback=(\d+) invalid=(\d+) late=0 pending=0 recovered=0 missed=0',end)
    assert len(match)==1 and match[0][0]==match[0][1] and int(match[0][0])>=96, end[-2000:]
    assert 'pro121-scan-check:' not in text
    assert b.verify(stage,r)==manifest
    print('PASS Q35 fallback',match[0],r,flush=True)
    scratch.cleanup()
    sys.exit(0)
   from pro121_timer import measure
   report=measure(saved.read(session+"/exit.log").decode())
   assert report["wait_samples_with_dispatch"]
   end=saved.read(session+'/exit.log')
   from pro121_service import check_receipts
   receipts=check_receipts(end,lambda name:saved.read(session+'/'+name))
   print('Verified cumulative receipts',receipts,flush=True)
   from pro121_repeat import replay,image_sites
   report["repeated"]=replay(saved.read(session+"/exit.log").decode(),image_sites(elf))
   from pro121_paired import replay as paired_replay
   paired=paired_replay(end.decode(),report["repeated"]["cost"])
   if 'policy=fb250' in end.decode() or b'pro121-service:' in elf.read_bytes():
    assert paired['policy_changed'] and paired['service']['budget_us']==250
    from pro121_service import check_repeats
    paired['service']['repeats']=check_repeats(end.decode(),report['repeated']['repeat']['copies'],paired['trials'])
    print('Framebuffer service',paired['service'],flush=True)
   if b'pro121-surface:' in elf.read_bytes():
    from pro121_service import surface_service
    surface=surface_service(end.decode(),report['repeated']['cost'])
    paired['service']['surface_copy']=surface
    (logs/'surface.json').write_text(json.dumps(surface,indent=2))
    print('Surface service',surface,flush=True)
   if b'pro121-usb-gap:' in elf.read_bytes():
    from pro121_usb_gap import replay as usb_replay
    usb=usb_replay(end.decode(),report['repeated']['cost'])
    (logs/'usb-gap.json').write_text(json.dumps(usb,indent=2))
    paired['service']['usb_gap']={k:usb[k] for k in ('transfers','yields','waits')}
    if b'pro121-usb-flags:' in elf.read_bytes():
     paired['service']['usb_gap']['if_enabled']=usb['if_enabled']
    if b"pro121-usb-chain:" in elf.read_bytes():
     chain=usb["chain"]
     assert len(chain)==usb["transfers"] and any(not a["services"] and not b["services"] for a,b in zip(chain,chain[1:]))
     paired["service"]["usb_gap"]["intervals"]=len(chain)-1
    print('USB coverage',paired['service']['usb_gap'],flush=True)
   print('Combined',paired['attempts'],paired['usb_overlap'],flush=True)
   (logs/'paired.json').write_text(json.dumps(paired,indent=2))
   from pro121_order import replay as order_replay
   order=order_replay(end.decode())
   print('Order',order['first_workspace'],len(order['transfers']),order['loop_us_range'],flush=True)
   (logs/'order.json').write_text(json.dumps(order,indent=2))
   from pro121_handoff import replay as handoff_replay
   turns=handoff_replay(end.decode())
   print('Handoff opportunities',turns['opportunities'],flush=True)
   (logs/'handoff.json').write_text(json.dumps(turns,indent=2))
   from pro121_startup import replay as startup_replay
   startup=startup_replay(end.decode())
   from pro121_defer import replay as defer_replay
   admission=defer_replay(end.decode())
   print('Admission', admission,flush=True)
   assert admission['checkpoints']==267
   if fixture:
    assert admission['deferred'] and admission['depth']==6 and not startup['edges'][0]['owner_syscall']
   (logs/'admission.json').write_text(json.dumps(admission,indent=2))
   print("Startup observation", startup["initial_owner"],startup["outer_releases"],flush=True)
   (logs/"startup.json").write_text(json.dumps(startup,indent=2))
   (logs/"copy121.json").write_text(json.dumps(report,indent=2))
 assert len(set(sessions))==1 and b.verify(stage,r)==manifest
 proof=dict(status='FIXTURE_PASS' if fixture else 'PASS',fixture=fixture,service=paired['service'],kernel_sha256=b.digest(elf),admission=admission,startup=True,handoff=True,order=True,paired=True,release=r,desktop=True,workspace_table='gpt',manifest_sha256=b.digest(stage/'manifest.json'),sessions=sessions,scope='Input-free Help, timed exit, saved logs, clean unmount and guest reset. Q35 refused hardware probes.')
 (logs/'result.json').write_text(json.dumps(proof,indent=2))
 print(proof)
