/* Model the EFI fixture independently at the read interface. VM/host only. */
#include "pro121_efi_snapshot.h"
static bool model_cpu(uint32_t *cpu,uint32_t *smi) {
    *cpu=0; *smi=5; return true;
}
static uint32_t model_config(unsigned off) {
    switch (off) {
    case 0:return 0x162b8086;
#ifdef PRO121_IRQ
    case 4:return 0x00100007;
    case 0x34:return 0x90;
    case 0x3c:return 0x100;
    case 0x90:return 0xd005;
#else
    case 4:return 7;
#endif
    case 8:return 0x03000009;
    case 0x2c:return 0x013f106b;
    case 0x10:return 0xc0000004;
    case 0x18:return 0xb000000c;
    case 0x14:case 0x1c:return 0;
    case 0x50:return 0x2c1;
    case 0x5c:return 0x90000000;
    default:return UINT32_MAX;
    }
}
static bool model_words(unsigned off,unsigned n,uint32_t *out) {
    if (off==0x100000 && n==64) {
        out[0]=1; out[1]=0x021ff04f;
        for (unsigned i=2;i<n;i++) out[i]=0;
    } else if (off>=0x800000 && off<0x1000000 && !(off&4095) && n==1024) {
        for (unsigned i=0;i<512;i++) {
            unsigned page=(off-0x800000)/8+i;
            out[2*i]=0x90001001u+(page<16383 ? 4096*page : 0);
            out[2*i+1]=0;
        }
    } else if (n==1) {
        switch (off) {
#ifdef PRO121_AUX
        case 0x45400:case 0x45404:case 0x45408:case 0x4540c:*out=0xc0000000;break;
#ifdef PRO121_IRQ
        case 0x64834:*out=0x03030302;break;
        case 0x64838:*out=1;break;
        case 0x44460:case 0x44468:case 0x4446c:*out=1u<<19;break;
        case 0x44464:*out=0xfff7ffff;break;
        case 0x44200:*out=0x80400000;break;
        case 0x6f844:*out=37;break;
#endif
        case 0x41000:*out=0x80002900;break;
        case 0x43208:case 0x43214:*out=0;break;
        case 0x6f400:*out=0x82010006;break;
        case 0x6f800:*out=0x00100001;break;
        case 0x6f840:*out=0x04000000;break;
        case 0x7f008:*out=0xc0000000;break;
#endif
        case 0x6001c:*out=0x09ff063f;break;
        case 0x70180:*out=0x98000400;break;
        case 0x70188:*out=10240;break;
        case 0x7019c:case 0x701a4:case 0x701ac:case 0x71180:case 0x72180:*out=0;break;
        default:return false;
        }
    } else return false;
    return true;
}
static const struct pro121_reader model={model_cpu,model_config,model_words,true};
