#!/usr/bin/env python3
"""Exercise native desktop applications and persisted files in a disposable VM."""
import json
import os
from pathlib import Path
import socket
import subprocess
import tempfile
import time
from displayd_frame_smoke import choose_port, connect_serial, stop_process
from displayd_resolution_smoke import build_iso
from desktop_foundation_smoke import QMP
from exfat_test_image import ExfatFixture
from serial_records import desktop_progress_end
from virtio_gpu_present_smoke import ppm


def main():
    root=Path(__file__).resolve().parents[1]
    out=root/"build/review/desktop-settings"
    out.mkdir(parents=True,exist_ok=True)
    output=b"";consumed=0
    profile="/fat/home/wallpaper-check"
    profile_id="b92403bc-b18c-4fc6-ac0f-2317adddf82b"
    port=choose_port(30001,38000)
    with tempfile.TemporaryDirectory(prefix="srvros-settings-") as directory:
        tmp=Path(directory)
        sample = (root/"assets/wallpapers/copper-dusk.png").read_bytes()
        disk = ExfatFixture((root/"build/srvros.exfat").read_bytes())
        menu_sample = (root/"assets/wallpapers/tideglass.png").read_bytes()
        disk.add_directory_files("wallpaper-input",{"Import.png":sample,"Menu sample.png":menu_sample})
        (tmp/"disk.exfat").write_bytes(disk.data)
        iso=build_iso(str(root),str(tmp),1280,800,os.environ.copy())
        # This test keeps two galleries, multiple image workers and the
        # full-resolution desktop wallpaper live during a Files import.
        command=["qemu-system-x86_64","-M","q35","-m","768M","-cdrom",str(iso),"-boot","d",
            "-drive",f"if=none,id=disk,file={tmp/'disk.exfat'},format=raw",
            "-device","ich9-ahci,id=ahci","-device","ide-hd,drive=disk,bus=ahci.0",
            "-device","qemu-xhci,id=xhci","-device","usb-kbd,bus=xhci.0",
            "-serial",f"tcp:127.0.0.1:{port},server=on,wait=off",
            "-qmp",f"unix:{tmp/'qmp'},server=on,wait=off","-display","none","-monitor","none","-no-reboot","-rtc","base=2026-10-18T12:34:00,clock=vm"]
        with (out/"qemu.log").open("wb") as errors:
            process=subprocess.Popen(command,stdout=errors,stderr=errors)
            try:
                serial=connect_serial(port,20);serial.settimeout(.2);qmp=QMP(tmp/"qmp")
                def wait(marker,timeout=40):
                    nonlocal output,consumed
                    end=time.monotonic()+timeout
                    while (position := desktop_progress_end(output,marker,consumed,app_startup=True)) is None:
                        if marker == b"srv> " and not consumed:
                            qmp.boot_if_menu_stalled(output, time.monotonic() - (end - timeout))
                        if time.monotonic()>end or process.poll() is not None:
                            qmp.call("screendump",{"filename":str(out/"failure.ppm")})
                            raise RuntimeError(f"Missing {marker!r}; see {out}")
                        try:
                            chunk=serial.recv(16384)
                            if not chunk: raise RuntimeError("serial disconnected")
                            output+=chunk
                        except socket.timeout: pass
                    consumed=position
                def wait_all(markers, timeout=40):
                    nonlocal consumed
                    start=consumed;end=start
                    for marker in markers:
                        consumed=start;wait(marker,timeout);end=max(end,consumed)
                    consumed=end
                def shortcut(keys):
                    qmp.call("human-monitor-command",{"command-line":f"sendkey {keys}"});time.sleep(.3)
                def type_text(text):
                    mapping={" ":("spc",False),"/":("slash",False),".":("dot",False),
                        "-":("minus",False),"_":("minus",True),"\n":("ret",False),
                        ":":("semicolon",True),",":("comma",False),"!":("1",True),"+":("equal",True),
                        "*":("8",True),"(":("9",True),")":("0",True)}
                    for char in text:
                        key,shift=mapping.get(char,(char.lower(),char.isupper()))
                        qmp.key(key,shift)
                pointer=[24,56]
                def click(x,y):
                    qmp.mouse(x-pointer[0],y-pointer[1]);pointer[:]=[x,y]
                    qmp.mouse(0,0,1);qmp.mouse(0,0,0)
                def shot(name):
                    time.sleep(.5);qmp.call("screendump",{"filename":str(out/f"{name}.ppm")})
                def select_tab(index):
                    click(57+16+(560-32)*(2*index+1)//8,132+32)
                def select_layout(index,x=250,y=220):
                    click(x,y);shortcut("home")
                    for _ in range(index): qmp.key("down")
                    qmp.key("ret")
                    wait(f"wallpaper_layout={index}\r\n".encode())
                def desktop_pixel(name):
                    width, _, pixels=ppm(out/f"{name}.ppm")
                    at=(360*width+1050)*3
                    return pixels[at:at+3]
                def custom_thumbnail(name,card_x=81,card_y=480):
                    width, _, pixels=ppm(out/f"{name}.ppm")
                    offsets=[((card_y+y)*width+card_x+x)*3 for x,y in ((19,20),(54,45),(89,55))]
                    return tuple(pixels[at:at+3] for at in offsets)
                def wait_thumbnail(name,expected,x=81,y=480):
                    deadline=time.monotonic()+30
                    while True:
                        shot(name)
                        if custom_thumbnail(name,x,y)==expected: return
                        if time.monotonic()>deadline: raise RuntimeError("Custom thumbnail did not load")
                def files_wallpaper(id):
                    click(390,750);wait(b"file-result role=files op=3 status=0")
                    shortcut("ctrl-l");type_text("/fat/wallpaper-input");qmp.key("ret")
                    wait(b"files-location path=/fat/wallpaper-input ")
                    type_text("Menu sample");shortcut("shift-f10");wait(b"context opened role=1")
                    qmp.key("s");qmp.key("ret")
                    wait_all([b"context action=1130 role=1",f"wallpaper imported id={id}".encode(),
                              f"deskd: wallpaper loaded id={id} width=1920 height=1200".encode()],60)
                wait(b"srv> ",100)
                serial.sendall(b"run /fat/bin/deskd --apps-trace\n")
                wait(b"desktools: starting role=text");wait(b"deskd: commit")
                click(790,750);wait(b"desktools: starting role=settings");wait(b"deskd: commit");shot("settings-default")
                select_tab(2)
                click(233,264);wait(b"text=20 offset=0 flags=3 wallpaper=0")
                wait(b"status=1 text=20 offset=0 flags=3 wallpaper=0")
                click(110,383);wait(b"text=20 offset=0 flags=2 wallpaper=0")
                click(110,419);wait(b"text=20 offset=0 flags=0 wallpaper=0")
                click(140,496);shortcut("ctrl-a");type_text("-04:00");qmp.key("ret")
                wait(b"text=20 offset=-240 flags=0 wallpaper=0")
                wait(b"status=1 text=20 offset=-240 flags=0 wallpaper=0");shot("clock-offset")
                select_tab(1);shot("wallpaper-gallery-blue")
                click(328,274)
                wait(b"text=20 offset=-240 flags=0 wallpaper=1")
                wait(b"status=1 text=20 offset=-240 flags=0 wallpaper=1");shot("wallpaper-gallery-sand")
                assert desktop_pixel("wallpaper-gallery-blue")!=desktop_pixel("wallpaper-gallery-sand")
                select_tab(3)
                click(545,252);wait(b"pointer_speed=5 acceleration=1")
                click(110,300);wait(b"pointer_speed=5 acceleration=0")
                wait(b"status=1 text=20 offset=-240 flags=0 wallpaper=1 pointer_speed=5 acceleration=0")
                click(110,340);wait(b"pointer_speed=5 acceleration=0 disable_while_typing=1")
                wait(b"status=1 text=20 offset=-240 flags=0 wallpaper=1 pointer_speed=5 acceleration=0 disable_while_typing=1")
                click(110,420);wait(b"disable_while_typing=1 tap_to_click=0 two_finger_tap=1")
                wait(b"status=1 text=20 offset=-240 flags=0 wallpaper=1 pointer_speed=5 acceleration=0 disable_while_typing=1 tap_to_click=0 two_finger_tap=1")
                click(110,460);wait(b"disable_while_typing=1 tap_to_click=0 two_finger_tap=0")
                wait(b"status=1 text=20 offset=-240 flags=0 wallpaper=1 pointer_speed=5 acceleration=0 disable_while_typing=1 tap_to_click=0 two_finger_tap=0")
                shot("trackpad-settings")
                assert b"desktools: brightness percent=-1" in output
                click(300,576);time.sleep(.3)
                assert b"deskd: brightness requested=" not in output
                shortcut("f10");shortcut("end");shortcut("ret")
                wait(b"deskd: exited",60);wait(b"srv> ")
                serial.sendall(b"cat /fat/home/desktop.conf\n")
                wait(b"srvros-desktop-v8\r\ntext_size=20\r\nutc_offset_minutes=-240\r\nclock_flags=0\r\nwallpaper=1\r\npointer_speed=5\r\npointer_acceleration=0\r\ndisable_while_typing=1\r\ntap_to_click=0\r\ntwo_finger_tap=0\r\ntheme_accent=0\r\nglass_level=1\r\ntheme_style=0\r\ndisplay_scale=1\r\ndisplay_width=0\r\ndisplay_height=0\r\ncursor_icon=0\r\ncursor_scale=100")
                wait(b"srv> ")
                # A fresh desktop process reloads disk, not inherited process state.
                pointer[:]=[24,56]
                serial.sendall(b"run /fat/bin/deskd --apps-trace\n")
                wait_all([b"status=1 text=20 offset=-240 flags=0 wallpaper=1 pointer_speed=5 acceleration=0 disable_while_typing=1 tap_to_click=0 two_finger_tap=0", b"deskd: commit"])
                click(790,750);wait(b"desktools: starting role=settings");shot("settings-restored")
                select_tab(3);click(110,340)
                wait(b"pointer_speed=5 acceleration=0 disable_while_typing=0")
                wait(b"status=1 text=20 offset=-240 flags=0 wallpaper=1 pointer_speed=5 acceleration=0 disable_while_typing=0")
                click(110,420);wait(b"disable_while_typing=0 tap_to_click=1 two_finger_tap=0")
                click(110,460);wait(b"disable_while_typing=0 tap_to_click=1 two_finger_tap=1")
                wait(b"status=1 text=20 offset=-240 flags=0 wallpaper=1 pointer_speed=5 acceleration=0 disable_while_typing=0 tap_to_click=1 two_finger_tap=1")
                shot("tap-settings-restored")
                select_tab(1);shot("wallpaper-gallery-restored")
                assert desktop_pixel("wallpaper-gallery-restored")==desktop_pixel("wallpaper-gallery-sand")
                # Drag outside the bottom-right corner to use the compact gallery.
                qmp.mouse(620-pointer[0],695-pointer[1]);pointer[:]=[620,695]
                qmp.mouse(0,0,1);qmp.mouse(-220,-240,1);qmp.mouse(0,0,0);pointer[:]=[400,455]
                wait(b"frame=56,88,342,365");shot("wallpaper-gallery-compact")
                shortcut("pgdn");click(270,340)
                wait(b"deskd: wallpaper loaded id=3 width=1920 height=1200",60)
                shot("wallpaper-gallery-compact-selected")
                shortcut("f10");shortcut("end");shortcut("ret");wait(b"deskd: exited",60);wait(b"srv> ")
                pointer[:]=[24,56]
                serial.sendall(b"run /fat/bin/deskd --apps-trace\n")
                wait(b"deskd: wallpaper loaded id=3 width=1920 height=1200",60)
                click(790,750);wait(b"desktools: starting role=settings");wait(b"deskd: commit")
                select_tab(1);click(136,220)
                wait(b"picker ready mode=1")
                shortcut("ctrl-l");type_text("/fat/wallpaper-input");qmp.key("ret")
                wait(b"picker ready mode=1 items=2 path=/fat/wallpaper-input");shot("wallpaper-file-picker")
                shortcut("tab");type_text("Import.png");qmp.key("ret")
                wait_all([b"wallpaper imported id=100",b"deskd: wallpaper loaded id=100 width=1920 height=1200"],60)
                shot("wallpaper-imported")
                for index,name in enumerate(("fit","stretch","center","tile","fill")):
                    select_layout((index+1)%5);shot(f"wallpaper-layout-{name}")
                assert desktop_pixel("wallpaper-layout-fill")==desktop_pixel("wallpaper-imported")
                assert len({desktop_pixel(f"wallpaper-layout-{name}") for name in ("fill","center","tile")})==3
                select_layout(4)
                shortcut("f10");shortcut("end");shortcut("ret");wait(b"deskd: exited",60);wait(b"srv> ")
                serial.sendall(b"cat /fat/home/desktop.conf\n")
                wait(b"srvros-desktop-v10");wait(b"image_wallpaper=100\r\nwallpaper_layout=4");wait(b"srv> ")
                serial.sendall(b"run /fat/bin/rm /fat/wallpaper-input/Import.png\n")
                wait(b"exited status=0");wait(b"srv> ")
                pointer[:]=[24,56]
                serial.sendall(b"run /fat/bin/deskd --apps-trace\n")
                wait(b"deskd: wallpaper loaded id=100 width=1920 height=1200",60)
                click(790,750);wait(b"desktools: starting role=settings");wait(b"deskd: commit")
                select_tab(1)
                thumbnail=custom_thumbnail("wallpaper-imported")
                assert len(set(thumbnail))>1
                wait_thumbnail("wallpaper-import-restored",thumbnail)
                assert desktop_pixel("wallpaper-layout-tile")==desktop_pixel("wallpaper-import-restored")
                files_wallpaper(101)
                shot("wallpaper-from-files")
                # A second Settings window can remove an inactive image while
                # leaving the current wallpaper and the other window in sync.
                wait_thumbnail("wallpaper-before-inactive-removal",thumbnail,129,528)
                menu_thumbnail=custom_thumbnail("wallpaper-before-inactive-removal",298,528)
                assert len(set(menu_thumbnail))>1
                click(185,648)
                wait(b"deskd: wallpaper removed id=100 fallback=1 image=101")
                wait_thumbnail("wallpaper-inactive-removed",menu_thumbnail,129,528)
                assert desktop_pixel("wallpaper-from-files")==desktop_pixel("wallpaper-inactive-removed")
                shortcut("ctrl-w");wait(b"desktools: exited role=settings failure=0")
                click(70,106);shot("wallpaper-other-gallery-updated")
                assert custom_thumbnail("wallpaper-other-gallery-updated")!=thumbnail
                shortcut("f10");shortcut("end");shortcut("ret");wait(b"deskd: exited",60);wait(b"srv> ")

                for command in (
                    f"mkdir -p {profile}/Documents",
                    f"mkdir -p {profile}/.config/srvros",
                    f"mkdir -p {profile}/.local/share",
                    f"mkdir -p {profile}/.cache",
                    f"write {profile}/profile.id srvros-profile-v1",
                    f"write -a {profile}/profile.id {profile_id}",
                    f"write {profile}/.config/srvros/portable.json {{}}",
                ):
                    serial.sendall(f"run /fat/bin/{command}\n".encode())
                    wait(b"exited status=0");wait(b"srv> ")
                pointer[:]=[24,56]
                start_profile=f"run /fat/bin/deskd --profile={profile} --apps-trace\n".encode()
                serial.sendall(start_profile)
                wait(f"deskd: profile id={profile_id} home={profile}".encode())
                wait(b"desktools: starting role=text");wait(b"deskd: commit")
                files_wallpaper(100)
                select_layout(4,x=274,y=244)
                shortcut("f10");shortcut("end");shortcut("ret");wait(b"deskd: exited",60);wait(b"srv> ")
                serial.sendall(start_profile)
                wait(b"deskd: wallpaper loaded id=100 width=1920 height=1200",60)
                shot("wallpaper-profile-restored")
                assert desktop_pixel("wallpaper-from-files")==desktop_pixel("wallpaper-profile-restored")
                pointer[:]=[24,56]
                click(790,750);wait(b"desktools: starting role=settings");wait(b"deskd: commit")
                select_tab(1);wait_thumbnail("wallpaper-active-before-removal",menu_thumbnail)
                qmp.mouse(620-pointer[0],695-pointer[1]);pointer[:]=[620,695]
                qmp.mouse(0,0,1);qmp.mouse(-220,-240,1);qmp.mouse(0,0,0);pointer[:]=[400,455]
                wait(b"frame=56,88,342,365")
                click(245,220);shot("wallpaper-layout-compact");qmp.key("esc")
                shortcut("pgdn");shortcut("pgdn");shot("wallpaper-compact-remove")
                click(125,384);wait(b"deskd: wallpaper removed id=100 fallback=0 image=0",60)
                shot("wallpaper-active-removed")
                assert desktop_pixel("wallpaper-active-removed")==desktop_pixel("wallpaper-gallery-blue")
                shortcut("f10");shortcut("end");shortcut("ret");wait(b"deskd: exited",60);wait(b"srv> ")
                serial.sendall(start_profile)
                wait_all([b"status=1 text=16 offset=-240 flags=3 wallpaper=0",b"deskd: commit"],60)
                shot("wallpaper-fallback-restored")
                assert desktop_pixel("wallpaper-fallback-restored")==desktop_pixel("wallpaper-active-removed")
                shortcut("f10");shortcut("end");shortcut("ret");wait(b"deskd: exited",60);wait(b"srv> ")
                if b"failure=1" in output or b"deskd: FAIL" in output or b"exception:" in output:
                    raise RuntimeError("Guest failure; see serial.log")
                serial.close();qmp.stream.close();qmp.sock.close()
            finally:
                stop_process(process);(out/"serial.log").write_bytes(output)
        stored=ExfatFixture((tmp/"disk.exfat").read_bytes())
        assert "Import.png" not in {name for name,_ in stored.entries(stored.read("wallpaper-input"))}
        assert "100.image" not in {name for name,_ in stored.entries(stored.read("home/.wallpapers"))}
        assert stored.read("home/.wallpapers/101.image")==menu_sample
        assert stored.read("wallpaper-input/Menu sample.png")==menu_sample
        assert "100.image" not in {name for name,_ in stored.entries(stored.read("home/wallpaper-check/.wallpapers"))}
        portable=json.loads(stored.read("home/wallpaper-check/.config/srvros/portable.json"))
        assert portable["wallpaper"]==0 and portable["wallpaper_layout"]==4 and not portable.get("image_wallpaper")
    print(f"desktop-settings: PASS wallpaper layouts and restart persistence, imports and removal, profile isolation, and clock/trackpad preferences. Evidence: {out}")


if __name__=="__main__": main()
