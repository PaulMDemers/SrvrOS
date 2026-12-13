# SPDX-License-Identifier: GPL-2.0-only
bootblock-y += bootblock.c census.S straps.c
romstage-y += training.c inventory.c census.S straps.c mrc_hash.c sha256.c
romstage-c-ccopts += -I3rdparty/vboot/firmware/2lib/include
postcar-y += training.c inventory.c census.S straps.c first_owner.c display_access.c intel_boot_claim.c
postcar-c-ccopts += -Isrc/mainboard/apple/macbookair7_2
