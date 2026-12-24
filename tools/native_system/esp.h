/* FAT16 system partition for the El Torito EFI section. This is a
 * filesystem image, with no executable code in its reserved sector. */
static void fat_entry(unsigned char *p, const char *name, int directory,
                      unsigned cluster, unsigned bytes) {
    memcpy(p, name, 11);
    p[11] = directory ? 0x10 : 0x20;
    unsigned date = (2026-1980)*512 + 32 + 1;
    le16(p+16, date);
    le16(p+18, date);
    le16(p+24, date);
    le16(p+20, cluster>>16);
    le16(p+26, cluster);
    le32(p+28, bytes);
}

static void efi_partition(unsigned char *cat) {
    enum { SECTOR = 512, SECTORS = 8192, FAT = 32, ROOT = 1+2*FAT,
           DATA = ROOT+32, FIRST = 4 };
    unsigned length = file_size("BOOTX64.EFI");
    unsigned clusters = (length+SECTOR-1)/SECTOR;
    if (!length || clusters > SECTORS-DATA-(FIRST-2)) fail("EFI application size");

    /* Final section header and one no-emulation, platform 0xef entry. */
    cat[64] = 0x91;
    cat[65] = 0xef;
    le16(cat+66, 1);
    cat[96] = 0x88;
    le16(cat+102, SECTORS);
    le32(cat+104, offset/BLOCK);
    record(22, "efi.img", offset/BLOCK, SECTORS*SECTOR, 0);
    unsigned char *esp = reserve(SECTORS*SECTOR, BLOCK);
    esp[0] = 0xeb; esp[1] = 0x3c; esp[2] = 0x90;
    memcpy(esp+3, "SRVROS  ", 8);
    le16(esp+11, SECTOR);
    esp[13] = 1;
    le16(esp+14, 1);
    esp[16] = 2;
    le16(esp+17, 512);
    le16(esp+19, SECTORS);
    esp[21] = 0xf8;
    le16(esp+22, FAT);
    le16(esp+24, 32);
    le16(esp+26, 8);
    esp[36] = 0x80;
    esp[38] = 0x29;
    le32(esp+39, 0x53525652);
    memcpy(esp+43, "NO NAME    FAT16   ", 19);
    le16(esp+510, 0xaa55);

    unsigned char *fat = esp+SECTOR;
    le16(fat, 0xfff8);
    for (unsigned c = 1; c < FIRST; c++) le16(fat+2*c, 0xffff);
    for (unsigned i = 0; i < clusters; i++)
        le16(fat+2*(FIRST+i), i+1 == clusters ? 0xffff : FIRST+i+1);
    memcpy(fat+FAT*SECTOR, fat, FAT*SECTOR);
    unsigned char *efi = esp+DATA*SECTOR;
    unsigned char *boot = efi+SECTOR;
    fat_entry(esp+ROOT*SECTOR, "EFI        ", 1, 2, 0);
    fat_entry(efi,             ".          ", 1, 2, 0);
    fat_entry(efi+32,          "..         ", 1, 0, 0);
    fat_entry(efi+64,          "BOOT       ", 1, 3, 0);
    fat_entry(boot,            ".          ", 1, 3, 0);
    fat_entry(boot+32,         "..         ", 1, 2, 0);
    fat_entry(boot+64,         "BOOTX64 EFI", 0, FIRST, length);
    load("BOOTX64.EFI", efi+(FIRST-2)*SECTOR, length);
    printf("EFI/BOOT/BOOTX64.EFI %u bytes in FAT16\n", length);
}
