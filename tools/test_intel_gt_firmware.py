from pathlib import Path
import subprocess,unittest
from intel_gt_firmware import firmware_result,native_firmware_result
ROOT=Path(__file__).resolve().parents[1]
class FirmwareTests(unittest.TestCase):
 @classmethod
 def setUpClass(cls):
  cls.text=subprocess.check_output([str(ROOT/'build/tests/intel-display-probe'),'--fw-report'],text=True)
  cls.raw='\n'.join(l for l in cls.text.splitlines() if l.startswith('intel-firmware-'))+'\n'
  cls.cache=subprocess.check_output([str(ROOT/'build/tests/intel-cache-probe'),'fresh-uc'],text=True)
  cls.handoff=subprocess.check_output([str(ROOT/'build/tests/intel-handoff-probe'),'0'],text=True)
  cls.claim='intel-boot-claim: v=1 policy=2 client=2 immutable=1 hardware_ownership=0 managed_pages=0\n'
 def test_air71_firmware(self):
  from hardware_boot import limine_config
  from intel_display_capture import air71_trial_result
  profile='ram-usb-v1-intel-gt-firmware-laptop-probe-6ada85bb-auto-return'
  command=limine_config('0123456789abcdef',profile).split('cmdline: ')[1].splitlines()[0]
  probe=subprocess.check_output([str(ROOT/'build/tests/intel-display-probe'),'--air71-backing',command],text=True)
  text=self.cache+self.claim+self.handoff+probe+'laptop-capture: completed=yes\n'
  def collect(log):
   data={'boot.log':('cmdline: '+command).encode(),'exit.log':log.encode()}
   return air71_trial_result(data,'0123456789abcdef','6ada85bb',backing=True,window=True,handoff=True,gt=True,firmware=True)
  proof=collect(text)
  self.assertTrue(proof['observation_complete'] and proof['firmware']['native_observation_complete'])
  self.assertFalse(proof['firmware']['forcewake_permission'] or proof['firmware']['hardware_ownership'])
  for bad in (text.replace('intel-firmware-summary:', 'missing:'),text.replace('grants=0','grants=1'),
              text.replace('requests=0x10000','requests=0x10001'),text.replace('asls=0x8ad03190','asls=0x8ad03194'),
              text.replace('srvros.intel-gt-preflight=read-only ',''),text.replace(self.handoff,'')):
   with self.assertRaises(ValueError):collect(bad)
 def test_native_binding(self):
  result=native_firmware_result(self.cache+self.claim+self.handoff+self.text)
  self.assertTrue(result['native_observation_complete'])
  for key in ('hardware_ownership','forcewake_permission','requesters_retired','engine_retirement','managed_range','physical_tearfree'):self.assertFalse(result[key])
  for text in (self.raw,self.text,self.cache+self.text,self.cache+self.claim+self.text):
   with self.assertRaises(ValueError):native_firmware_result(text)
 def test_actual_adapter_failures(self):
  for mode,status in [('signature',0),('changed',5),('cache',2),('map',6),('retire',6),('usable',0),('short',0)]:
   with self.subTest(mode=mode):
    r=firmware_result(subprocess.check_output([str(ROOT/'build/tests/intel-display-probe'),'--fw-'+mode],text=True))
    self.assertEqual(r['summary']['status'],status);self.assertFalse(r['qualification_complete'])
 def test_strict_receipts(self):
  for old,new in [('maps=2','maps=1'),('guards=5','guards=4'),('cache_checks=2','cache_checks=1'),('type=3','type=0'),('asls=0x12345000','asls=0x12345f00'),('length=0x3000','length=0x1000'),('complete=1','complete=0'),('retained=0','retained=1'),('grants=0','grants=7'),('writes=0','writes=1'),('wake=0','wake=1'),('ownership=none','ownership=owned'),('value=0x65746e49','value=0'),('reads=13','reads=12')]:
   with self.subTest(old=old),self.assertRaises(ValueError):firmware_result(self.raw.replace(old,new,1))
  lines=self.raw.splitlines()
  for text in (self.raw+'\n'+lines[0],self.raw.replace(lines[2]+'\n',''),self.raw.replace('v=1','v=2',1),self.raw.replace('grants=0','grants=0 grants=0')):
   with self.assertRaises(ValueError):firmware_result(text)
 def test_cache_adapter(self):subprocess.check_call([str(ROOT/'build/tests/intel-cache-probe'),'firmware-wb'],stdout=subprocess.DEVNULL)
 def test_none(self):self.assertIsNone(firmware_result('ordinary boot'))
if __name__=='__main__':unittest.main()
