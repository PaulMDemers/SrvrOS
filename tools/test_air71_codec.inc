static struct {
    const struct pci_device *dev;
    uint64_t root;
    bool complete,uncertain,mapped,owed;
} pch={&mock_pch,4096,true,false,false,false};
static struct {unsigned seed_smi;} air_boot;
#define BOOT_SMI_START 0
static bool bootstrap_smi_supported(void){return true;}
static unsigned bootstrap_smi_count(int n){
#ifdef SRVROS_AIR71_CRST
    if(mode==215 && edges==1 && acks)clock_us+=500000;
#endif
    return n+(mode==22);
}
static bool intel_vcs1_rtc_complete(void){return mode!=23;}
#ifdef SRVROS_AIR71_ROUTES
#include "test_air71_routes.inc"
#endif
static unsigned issued;
static void word(unsigned off,unsigned v){memcpy(mock_mmio+off,&v,4);}
#ifdef SRVROS_AIR71_CRST
#ifdef SRVROS_AIR71_PREACK
static unsigned power_reads[37];
#endif
static unsigned sample_delays;
static bool mock_delay(uint64_t delay){
    clock_us+=delay;
#ifdef SRVROS_AIR71_PREACK
    if(edges==2 && delay==1000 && mode==87)clock_us+=100000;
    if(!edges && acks){
        assert(command==2 && acks==1 && mock_mmio[8]==1);
        if(mode>=89 && mode<=99){
            sample_delays++;
            if(sample_delays==1){
                mock_mmio[14]=0;
                if(mode==89)clock_us+=60;
                if(mode==91)clock_us+=401;
            }
            if(sample_delays==3){
                if(mode==90)mock_mmio[14]=1;
                if(mode==92)mock_mmio[14]=2;
                if(mode==93)air_boot.seed_smi=1;
                if(mode==94)mock_pch.device=26;
                if(mode==95)mock_mmio[12]=1;
                if(mode==96)return false;
            }
            if(mode==90 && sample_delays==4)mock_mmio[14]=0;
            if(mode==97 && sample_delays==6)clock_us+=1001;
            if(mode==98 && sample_delays==7)mock_mmio[14]=1;
            if(mode==99 && sample_delays==7)mock_mmio[0x80]=2;
        }else if(mode==64 || mode==225){
            sample_delays++;
            if(mode==225 && sample_delays==2)mock_mmio[14]=0;
        }else{
            assert(delay==100);
            if(mode==78)mock_mmio[14]=1;
            if(mode==79)mock_mmio[0x80]=2;
            if(mode==80)mock_mmio[0x40]=2;
            if(mode==81)air_boot.seed_smi=1;
            if(mode==82)return false;
        }
        return true;
    }
#endif
#ifdef SRVROS_AIR71_D3HOT
    if(edges==1 && delay>=10000){
        assert(!command);
        if(delay==12000){
            if(mode==106 && pm_writes==1)air_boot.seed_smi=1;
            if(mode==107 && pm_writes==2)mock_pch.device=26;
            if(mode==108 && pm_writes==1)pmcsr|=0x8000;
            if(mode==109 && pm_writes==1)return false;
            if(mode==110 && pm_writes==2)mock_mmio[14]=1;
            if(mode==111 && pm_writes==2)mock_mmio[12]=1;
            if(mode==112 && pm_writes==2)mock_mmio[8]=1;
        }
        return !(mode==105 && delay==10000 && pm_writes==1);
    }
#endif
    if(edges!=1)return true;
    if(acks && (mode==64 || mode>=225)){
        assert(command==2 && acks==1 && !mock_mmio[8]);
        sample_delays++;
        if(sample_delays==2){
            if(mode==225 || mode==226)mock_mmio[14]=0;
            if(mode==227)mock_mmio[14]=3;
            if(mode==228)mock_mmio[12]=1;
            if(mode==229)word(8,1);
            if(mode==230)air_boot.seed_smi=1;
            if(mode==231)mock_pch.device=26;
            if(mode==232)clock_us+=10000;
            if(mode==233)return false;
            if(mode==234)clock_us-=delay;
        }
        if(mode==226 && sample_delays==4)mock_mmio[14]=1;
        return true;
    }
    if(delay==1000){
        if(mode==201)return false;
        if(mode==202)mock_pch.device=26;
        if(mode==203)air_boot.seed_smi=1;
        if(mode==204)clock_us+=500000;
        if(mode==205)word(8,1);
        if(mode==206)mock_mmio[12]=1;
        if(mode==207)mock_mmio[14]=0;
    }else{
        assert(delay==100 && acks==1);
        if(mode==209)return false;
        if(mode==210)clock_us--;
        if(mode==211)clock_us+=8900;
        if(mode==213)mock_pch.device=26;
        if(mode==214)air_boot.seed_smi=1;
        if(mode==216)word(8,1);
        if(mode==217)mock_mmio[12]=1;
        if(mode==218)mock_mmio[14]=3;
    }
    return true;
}
#include "test_air71_panel.inc"
static void mock_edge(unsigned value){
#ifdef SRVROS_AIR71_PREACK
    assert(command==2 && value==edges && acks==1 && !mock_mmio[14]);
#else
    assert(command==2 && value==edges && mock_mmio[14]==1-value);
#endif
    edges++;
    if(!value){
        if(mode==62)return;
        memset(mock_mmio+8,0,0x178);
#ifdef SRVROS_AIR71_PREACK
        mock_mmio[14]=mode==63?3:0;
#else
        mock_mmio[14]=mode==63?3:1;
#endif
        if(mode!=68 && mode<83)format=0;
    }else{
        if(mode==65 || mode==221)return;
        if(mode==219){word(8,3);return;}
        if(mode==222)mock_pch.device=26;
        if(mode==223)air_boot.seed_smi=1;
        if(mode==224)clock_us+=500000;
        word(8,1);
        mock_mmio[14]=mode==66?0:mode==67?3:1;
        if(mode==69)mock_mmio[0x80]=2;
        if(mode==70)mock_mmio[12]=1;
        if(mode==71)mock_mmio[0x40]=1;
    }
}
static void mock_ack(void){
#ifdef SRVROS_AIR71_PREACK
    assert(!acks && !edges && mock_mmio[8]==1 && mock_mmio[14]==1 && command==2);
#else
    assert(!acks && edges==1 && !mock_mmio[8] && mock_mmio[14]==1 && command==2);
#endif
    acks++;
#ifdef SRVROS_AIR71_PREACK
    if(mode>=89 && mode<=99)return;
#endif
    if(mode!=64 && mode<225)mock_mmio[14]=mode==208?3:0;
}
#endif
static void mock_status(unsigned v){
#ifdef SRVROS_AIR71_CRST
    if(edges)assert(writable && mapped && edges==2 && acks==1 && command==2 &&
                    mock_mmio[14]==1 && !mock_mmio[0x5d]);
    else
#endif
    assert(writable && mapped && command==6 && mock_mmio[0xe]==1 && mock_mmio[0x5d]==1);
    if(v==2){
        assert(mock_mmio[0x68]==2);
        if(mode!=24)mock_mmio[0x68]=0;
        return;
    }
    assert(v==1 && !mock_mmio[0x68]);
    unsigned cmd=air_audio_read(0x60,4),n=cmd>>20,reply=0;
    issued++;
    if(mode==25){mock_mmio[0x68]=1;return;}
    if(mode==26)mock_mmio[0xe]=3;
    if(mode==27)clock_us+=5000;
#ifdef SRVROS_AIR71_CRST
    if((cmd&0xfffff)==0xf0500){
        reply=n==3?51:0;
#ifdef SRVROS_AIR71_PREACK
        if(edges==2 && (n==2 || n==6 || n==7)){
            unsigned round=++power_reads[n];
            if(mode==83 || mode==88){
                clock_us+=10;
                if(round<=(n==2?1u:n==6?2u:3u))reply=48;
            }
            if(mode==84 && n==6)reply=48;
            if(mode==85 && n==7 && round==2)reply=48;
            if(mode==86 && n==2)reply=51;
            if(mode==88 && n==6 && round==8)reply=48;
        }
#endif
    }
    else if(n==3 && (cmd&0xfffff)==0xa0000)reply=format;
    else if(n==3 && (cmd&0xfffff)==0x24011){
        assert(edges==2 && !format && command==2);
        if(mode!=72)format=0x4011;
    }else if(n==3 && ((cmd&0xfffff)==0xba000 || (cmd&0xfffff)==0xb8000))reply=128;
    else if(edges && mode==73 && cmd==0xf0000)reply=0;
    else if(edges && mode==74 && cmd==0x12f0700)reply=0;
    else if(edges && mode==75){mock_mmio[0x68]=1;return;}
    else
#endif
    switch(cmd&0xfffff){
    case 0xf0000:assert(!n);reply=mode==28?0:0x10134208;break;
    case 0xf0002:assert(!n);reply=0x100300;break;
    case 0xf0004:assert(n<=1);reply=n?0x20023:0x10001;break;
    case 0xf0005:assert(n==1);reply=0x101;break;
    case 0xf2000:assert(n==1);reply=mode==29?0:0x106b7d00;break;
    case 0xf0009:assert(n>=2 && n<=36);
#ifdef SRVROS_AIR71_ROUTES
        reply=caps[n];
#else
        reply=n<=24?0x400:0;
#endif
        break;
    case 0xf0500:assert(n>=1 && n<=24);reply=mode==30?0x100:n==1?0:0x33;break;
#ifdef SRVROS_AIR71_ROUTES
    default:reply=mock_route(n,cmd&0xfffff);
        if(mode==38 && tag_writes==1){mock_mmio[0x68]=1;return;}
        break;
#else
    default:assert(0);
#endif
    }
    word(0x64,reply);
    mock_mmio[0x68]=2;
}
#ifdef SRVROS_AIR71_RESTART
static unsigned writes;
void pci_write_config16(const struct pci_device *d,uint8_t off,uint16_t value){
#ifdef SRVROS_AIR71_D3HOT
    if(writes==5){
        assert(clock_us>=quiet_until && d==&mock_pch && edges==1 && acks==1 && (!mock_mmio[8] || (mode==112 && off==4 && value==2)));
        if(off==4){
            assert(pmcsr==8 && decode_writes<2 && value==(decode_writes?2:0));
            if(mode!=101+decode_writes++)command=value;
        }else{
            assert(off==0x54 && !command && pm_writes<2 && value==(pm_writes?8:11));
            quiet_until=clock_us+12000;
            if(mode!=103+pm_writes++)pmcsr=value;
        }
        return;
    }
#endif
    static const unsigned seq[]={6,2,0,2,6};
#ifdef SRVROS_AIR71_CRST
    if(writes==4){
        assert(mapped && writable && d==&mock_pch && off==4 && command==6 && value==2 && !tag);
        writes++;command=2;return;
    }
#endif
    assert(mapped && writable && d==&mock_pch && off==4 && writes<4);
    assert(command==seq[writes] && value==seq[writes+1] && (tag==62 || (mode==61 && writes>=2)));
    if(mode==49+(writes++))return;
    command=value;
    if(writes==2){
        if(mode==53)mock_mmio[14]=3;
        if(mode==54)mock_mmio[14]=0;
        if(mode==55)mock_mmio[0x5d]=0;
        if(mode==56)mock_mmio[0x40]=2;
        if(mode==57)mock_mmio[0x80]=2;
        if(mode==58)clock_us+=10000;
        if(mode==59)mock_mmio[12]=1;
        if(mode==60)mock_mmio[0x24]=1;
        if(mode==61)tag=3;
    }
}
#endif
#ifdef SRVROS_AIR71_D3IDLE
static unsigned idle_index;
bool air71_d3_idle_begin(void){
    assert(!mapped && command==6 && pmcsr==8 && !edges);
    idle_index=0;
    return true;
}
bool air71_d3_idle_ready(unsigned i){return i==idle_index;}
bool air71_d3_idle_wait(unsigned i){
    assert(i==idle_index && i<3 && !command && pmcsr==(i==1?11u:8u));
    assert(edges==1 && acks==1 && clock_us>=quiet_until);
    idle_index++;
    return mock_delay(10000);
}
#endif
#include "../kernel/src/drivers/air71_codec.inc"
int main(void){
#ifdef SRVROS_AIR71_ROUTES
#ifdef SRVROS_AIR71_RESTART
#ifdef SRVROS_AIR71_CRST
    for(mode=20;mode<=234;mode++){
        if(mode>20 && mode<62)continue;
#ifdef SRVROS_AIR71_PREACK
        memset(power_reads,0,sizeof power_reads);
#ifdef SRVROS_AIR71_D3HOT
        memset(&d3,0,sizeof d3);
        pmcsr=8;pm_writes=decode_writes=0;quiet_until=0;
        if(mode<101 || mode>112)
#endif
        if(mode>99 && mode!=208 && mode!=218 && mode!=225)continue;
#else
        if((mode>77 && mode<201) || mode==212)continue;
#endif
        mock_pch.device=27;air_boot.seed_smi=0;
        memset(&crst,0,sizeof crst);
        sample_delays=edges=acks=0;format=mode==76?0:0x4011;link_live=false;
#else
    for(mode=20;mode<=61;mode++){
#endif
        memset(&restart71,0,sizeof restart71);
        writes=0;command=6;
#else
    for(mode=20;mode<=48;mode++){
#endif
        memset(routes,0,sizeof routes);
        tag_reads=batches=sets=temporary=returned=tag_writes=0;
        tag_owed=false;tag=mode==39?129:0;
#else
    for(mode=20;mode<=31;mode++){
#endif
        memset(&cs71,0,sizeof cs71);
        memset(mock_mmio,0,sizeof mock_mmio);
        codec_candidate=NULL;
        issued=maps=0;mapped=false;
        word(0,0x4401);word(8,1);mock_mmio[14]=1;
        mock_mmio[0x40]=mock_mmio[0x50]=1;
        mock_mmio[0x48]=mock_mmio[0x4a]=mock_mmio[0x58]=186;
        mock_mmio[0x4e]=mock_mmio[0x5e]=66;mock_mmio[0x5d]=1;
        word(0x60,0xf0002);word(0x64,mode==21?0:0x100300);word(0x68,2);
        printf("case=%u\n",mode);
#ifdef SRVROS_AIR71_CRST
        test_audio_begin();
#endif
        assert(air71_audio_audit() && !mapped);
        if(mode==31)mock_mmio[0x4c]=2;
        bool ok=air71_codec_query();
#ifdef SRVROS_AIR71_CRST
        if(mode==76 || mode==77){assert(ok && writes==4 && !edges && !mapped && command==6);continue;}
#ifdef SRVROS_AIR71_PREACK
        assert(writes==5 && !tag && acks==1 && crst.pre==1);
#ifdef SRVROS_AIR71_D3HOT
        if(mode>=101 && mode<=112){
            assert(!ok && mapped && edges==1 && !crst.commands && !muted);
            assert(pm_writes==(mode==101?0u:mode==103 || mode==106 || mode==108 || mode==109?1u:2u));
            if(mode==105)assert(command==2 && pmcsr==8);
            continue;
        }
        if(edges==2)assert(pm_writes==2 && decode_writes==2 && pmcsr==8 && d3.held==55100);
#endif
        assert(command==2);
        if(mode>=89 && mode<=99){
            assert(crst.post==1 && crst.ack && acks==1 && !crst.sets);
            if(mode==89){
                assert(ok && !mapped && edges==2 && crst.stage==8 && crst.settled);
                assert(crst.samples==6 && crst.sample[0].last==160 && sample_delays==7);
                assert(air71_audio_step("Audio 89  Diagnostic returned. Preparing USB logs.\n"));
            }else{
                assert(!ok && mapped && !edges && crst.stage==1 && !crst.commands && !muted);
                assert(crst.failure==(mode==98?105u:mode==99?106u:208u));
                assert(crst.settled==(mode>=98));
            }
            continue;
        }
        if(mode==64 || mode==208 || mode==225 || (mode>=78 && mode<=82)){
            assert(!ok && mapped && !edges && crst.stage==1 && !crst.commands && !muted);
            assert(crst.failure==(mode==78?105u:mode==79 || mode==80?106u:
                                 mode==81 || mode==82?104u:208u));
            assert(crst.samples==(mode==64 || mode==225?6u:0u));
            if(mode==225)assert(!crst.sample[5].status);
            continue;
        }
        assert(crst.read_high && !crst.high && !crst.post && edges);
        if(mode==63 || mode==218){
            assert(!ok && edges==1 && mapped && !crst.commands && !muted);
#ifdef SRVROS_AIR71_D3HOT
            assert(crst.failure==(mode==63?207u:300u) && !pm_writes && !decode_writes);
#else
            assert(crst.failure==(mode==63?207u:218u));
#endif
            continue;
        }
        if(mode>=83 && mode<=88){
            assert(ok && !mapped && !crst.sets && edges==2);
            if(mode==83 || mode==88){
                assert(crst.rounds==6 && crst.stage==8 && crst.stable==3);
                assert(air71_audio_step("Audio 89  Diagnostic returned. Preparing USB logs.\n"));
            }else{
                assert(crst.stage==5 && crst.stable<3);
                assert(crst.rounds==(mode==84?32u:mode==85?2u:1u));
            }
            continue;
        }
        if(mode!=62)assert(crst.read_held && !crst.held && crst.read_release && !crst.release_state);
#else
        assert(writes==5 && command==2 && !tag && edges);
        if(mode==64 || mode>=225){
            assert(!ok && mapped && crst.stage==2 && crst.failure==208 && crst.observed==1);
            assert(acks==1 && edges==1 && crst.ack && crst.pre==1 && crst.post==1);
            assert(!crst.read_release && !crst.commands && !crst.sets && !muted);
            unsigned count=mode<=226?6:mode==227?2:1;
            assert(crst.samples==count && sample_delays==(mode<=226?6u:2u));
            const char *stop=mode<=226?"complete":mode==227?"other-bits":mode==232?"guard":
                             mode==233?"delay":mode==234?"clock":"guard";
            assert(!strcmp(crst.sample_stop,stop));
            static const unsigned expected[]={100,250,500,1000,2000,4000};
            for(unsigned i=0;i<count;i++){
                unsigned v=i==0?1:mode==225?0:mode==226?(i>=3):mode==227?3:1;
                assert(crst.sample[i].first==expected[i] && crst.sample[i].last==expected[i]);
                assert(crst.sample[i].status==v);
            }
            continue;
        }
        assert(!crst.samples && !crst.sample_stop);
        if(mode>=201){
            assert(!ok && mapped && crst.stage==2 && crst.failure==mode);
            assert(!crst.commands && !crst.sets && !muted);
            assert(acks==(mode>=208) && crst.ack==(mode>=208));
            assert(crst.read_pre==(mode>=207) && crst.read_post==crst.ack);
            assert(crst.read_release==(mode>=218) && edges==1u+(mode>=219));
            continue;
        }
        if(mode==63)assert(crst.failure==207 && crst.pre==3 && !crst.read_post);
        if(mode==65)assert(crst.failure==221 && crst.read_release);
        assert(acks==(mode==62 || mode==63?0u:1u));
#endif
        assert(crst.sets==(mode==20 || mode==72?1u:0u));
        if(mode==20 || mode==68 || mode==74){
            assert(ok && !mapped && crst.stage==8 && mock_mmio[14]==1);
            assert(air71_audio_step("Audio 89  Diagnostic returned. Preparing USB logs.\n"));
            assert(link_changes(&crst.image[1],false)==(mode==74?2u:0u));
        }else if(mode==72 || mode==73)assert(ok && !mapped && crst.stage<8);
        else assert(!ok && mapped);
        continue;
#endif
        if(mode>=24 && mode<=27){assert(!ok && mapped && cs71.uncertain);continue;}
#ifdef SRVROS_AIR71_ROUTES
#ifdef SRVROS_AIR71_RESTART
        if(mode>=49){
            assert(!ok && mapped && tag_owed && tag_writes==1);
            assert(writes==(mode<=52?mode-48:mode==58?2:mode==61?4:3));
            continue;
        }
        if(mode==20)assert(writes==4 && command==6 && restart71.tag==62);
#endif
        if(mode==36 || mode==38){assert(!ok && mapped && tag_owed);continue;}
        if(mode==20 || mode>=32){
            assert(ok && !mapped && !tag_owed && batches==10);
            assert(tag==(mode==39?129:0));
            assert(tag_writes==((mode==32 || mode==34 || mode>=39)?0:mode==35?1:2));
            assert(route_same(1)==(mode!=32) && route_same(2)==(mode!=32 && mode!=33));
            assert(air_audio_read(0x60,4)==0xf0002 && air_audio_read(0x64,4)==0x100300);
            assert(mock_mmio[14]==1 && mock_mmio[0x5d]==1 && mock_mmio[0x68]==2);
            continue;
        }
#endif
        assert(ok && !mapped && mock_mmio[14]==1 && mock_mmio[0x5d]==1);
        if(mode==20)assert(issued==90 && cs71.stage==4);
        else if(mode>=28 && mode<=30)assert(issued && cs71.stage<4);
        else assert(!issued && !cs71.stores);
        if(issued)assert(air_audio_read(0x60,4)==0xf0002 && air_audio_read(0x64,4)==0x100300 &&
                         air_audio_read(0x68,2)==2 && cs71.stores==3*issued);
    }
}
