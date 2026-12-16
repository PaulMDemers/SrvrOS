#!/bin/bash
# Run once from the reviewed checkout. No checkout code is loaded by the running service.
set -euo pipefail
export PATH=/usr/sbin:/usr/bin
umask 022
test "$EUID" = 0
base=/usr/local/lib/srvros-air71
units=/etc/systemd/system
case "${1:-}" in
  remove)
    systemctl disable --now srvros-air71.socket
    if systemctl list-units --state=active,activating,deactivating --no-legend 'srvros-air71@*.service' | grep -q srvros-air71; then
        echo 'Request finishing. Run remove again after it exits.' >&2
        exit 1
    fi
    if test -f "$base/tools/air71_once.py" && test -e /boot/grub/srvros-air71.env; then
        /usr/bin/python3 -ISB "$base/tools/air71_service.py" remove-selection
    fi
    rm -f "$units/srvros-air71.socket" "$units/srvros-air71@.service"
    systemctl daemon-reload
    rm -rf -- "$base"
    exit 0 ;;
  install|upgrade) ;;
  *) echo 'Specify install, upgrade or remove' >&2; exit 1 ;;
esac
cd "$(dirname "$0")/../.."
test "$(id -u paul)" = 1000
test "$(cat /sys/class/dmi/id/product_name)" = MacBookAir7,1
test "$(findmnt -n -o UUID -M /boot/efi)" = 051D-FBF0
test -x build/tests/exfat-driver
if test "$1" = upgrade; then
    test -f "$base/tools/air71_service.py"
    cmp tools/air71-service/srvros-air71.socket "$units/srvros-air71.socket"
    cmp tools/air71-service/srvros-air71@.service "$units/srvros-air71@.service"
    test ! -e /boot/grub/custom.cfg
    test ! -e /boot/grub/srvros-air71.env
    systemctl stop srvros-air71.socket
    trap 'systemctl start srvros-air71.socket' EXIT
    if systemctl list-units --state=active,activating,deactivating --no-legend 'srvros-air71@*.service' | grep -q srvros-air71; then
        echo 'Trial service busy. Retry after the active request exits.' >&2
        exit 1
    fi
    for name in hardware_boot air71_once air71_service; do
        install -o root -g root -m 0644 "tools/$name.py" "$base/tools/$name.py.new"
        mv -f "$base/tools/$name.py.new" "$base/tools/$name.py"
    done
    install -o root -g root -m 0755 tools/air71-service/setup.sh "$base/setup.sh.new"
    mv -f "$base/setup.sh.new" "$base/setup.sh"
    echo 'Air7,1 trials, standard Home and USB return guard installed. No request armed.'
    exit 0
fi
test ! -e "$base" || { echo 'Already installed. Remove before changing the trusted copy.' >&2; exit 1; }
for unit in srvros-air71.socket srvros-air71@.service; do test ! -e "$units/$unit"; done
install -d -o root -g root -m 0755 "$base" "$base/tools/workflow" "$base/build/tests"
for mod in air71_once air71_service hardware_boot hardware_test hardware_workload hardware_shell_workload \
    check_exfat_allocation inspect_hardware_test air_efi_trace intel_edp_alias_flip intel_edp_peer_dma \
    intel_display_capture intel_display_backing intel_edp_baseline intel_gt_timing intel_gt_bootstrap \
    workflow/__init__ workflow/store workflow/artifacts; do
    install -o root -g root -m 0644 "tools/$mod.py" "$base/tools/$mod.py"
done
install -o root -g root -m 0755 build/tests/exfat-driver "$base/build/tests/exfat-driver"
install -o root -g root -m 0755 tools/air71-service/setup.sh "$base/setup.sh"
install -o root -g root -m 0644 tools/air71-service/srvros-air71.socket tools/air71-service/srvros-air71@.service "$units/"
cd /
systemd-analyze verify "$units/srvros-air71.socket" "$units/srvros-air71@.service"
systemctl daemon-reload
systemctl enable --now srvros-air71.socket
echo 'Enabled the local Air7,1 trial socket for paul. No release installed or selected.'
