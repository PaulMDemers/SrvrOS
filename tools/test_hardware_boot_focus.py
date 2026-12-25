import unittest

from hardware_boot_smoke import retina_tabbed_settings, settings_refocused


class SettingsFocus(unittest.TestCase):
    def test_retina_settings_layout(self):
        unified = "ram-usb-v1-retina-pro112-interactive-home-unified-desktop-1234abcd"
        legacy = "ram-usb-v1-retina-desktop-1234abcd"
        split = "desktools: settings pagesdeskd: focused pid=14 window=1 identity=2\ndeskd: op=4"
        self.assertTrue(retina_tabbed_settings(unified, split))
        self.assertFalse(retina_tabbed_settings(legacy, split))
        self.assertTrue(retina_tabbed_settings(legacy, "desktools: settings pages=4"))

    def test_interleaved_close(self):
        line = 'deskd: focused pid=10 window=1 identity=2'
        close = ('app-timing: pid=11 role=2 window=1 stage=close-ack edge=event at_us=941 elapsed_us=0 lane=0\n'
                 'text-runtime: closed window=1 bytes=22\n15 lane=0\n')
        self.assertTrue(settings_refocused(line, 10))
        for n in (2, 13, 14, 15, 18):
            split = line[:n] + close + line[n:]
            self.assertTrue(settings_refocused(split, 10))
            self.assertFalse(settings_refocused(split, 1))
            self.assertFalse(settings_refocused(split, 11))
            self.assertFalse(settings_refocused(line[:n] + close, 10))
            self.assertFalse(settings_refocused(split.replace('close-ack', 'other'), 10))
            self.assertFalse(settings_refocused(split.replace('15 lane=0', 'deskd: other'), 10))

    def test_nested_text_shutdown(self):
        text = ('desapp-timing: pid=15 role=2 window=1 stage=close-ack edge=event at_us=100 elapsed_us=0 lane=0\n'
                'app-timing: pid=15 role=2 window=1 stage=window-dispose edge=end at_us=210 elapse'
                'app-timing: pid=15 role=2 window=1 stage=canvas-unmap edge=begin at_us=220 elapsed_us=0 lane=1\n'
                'd_us=110 lane=0\nkd: focused pid=14 window=1 identity=2')
        self.assertTrue(settings_refocused(text, 14))
        self.assertFalse(settings_refocused(text, 15))
        self.assertFalse(settings_refocused(text.replace('d_us=110', 'bad'), 14))
        self.assertFalse(settings_refocused(text.replace('pid=15', 'pid=16', 1), 14))
        self.assertFalse(settings_refocused(text.split('kd: focused')[0], 14))

    def test_canvas_splits_detach(self):
        notice = "text-runtime: job-detached window=1"
        for n in range(1, len(notice)):
            text = ("desapp-timing: pid=9 role=2 window=1 stage=close-ack edge=event at_us=123 elapsed_us=0 lane=0\n"
                    + notice[:n] + "app-timing: pid=9 role=2 window=1 stage=canvas-unmap edge=begin at_us=456 elapsed_us=0 lane=1\n"
                    + notice[n:] + "\nkd: focused pid=8 window=1 identity=2")
            self.assertTrue(settings_refocused(text, 8))
            self.assertFalse(settings_refocused(text, 9))
            self.assertFalse(settings_refocused(text.replace("pid=9", "pid=7", 1), 8))
            self.assertFalse(settings_refocused(text.replace("lane=1", "lane=0"), 8))
            self.assertFalse(settings_refocused(text.replace("1\nkd", "2\nkd"), 8))
            self.assertFalse(settings_refocused(text.split("kd: focused")[0], 8))
