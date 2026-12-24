/* Read-only observations for Air7,1 Home. The native platform independently
 * checks every table against its allowlist before taking battery ownership.
 * Never log AML, addresses or data from an operation region. */
static void air71_battery_tables(const char *phase) {
    if(!display_profile_is_air71_board())return;
    uint64_t count=0;
    for(uint64_t i=0;i<acpi_table_count();++i) {
        const struct acpi_table_info *t=acpi_table_at(i);
        if(!t || t->signature[0]!='S' || t->signature[1]!='S' ||
           t->signature[2]!='D' || t->signature[3]!='T')continue;
        ++count;
        uint64_t n=t->length;
        if(count>8 || n<36 || n>65536 || !t->physical_address ||
           t->physical_address>UINT64_MAX-n)continue;
        const volatile uint8_t *p=pmm_phys_to_virt(t->physical_address);
        if(!p)continue;
        uint64_t hash=14695981039346656037ull,body=hash;
        uint8_t sum=0;
        for(uint64_t j=0;j<n;++j) {
            uint8_t v=p[j];
            sum+=v;
            hash=(hash^v)*1099511628211ull;
            if(j>=36)body=(body^v)*1099511628211ull;
        }
        console_printf("air71-ssdt: phase=%s slot=%u bytes=%u sum=%u fingerprint=%x body=%x\n",
                       phase,count,n,(uint64_t)sum,hash,body);
    }
    console_printf("air71-ssdt: phase=%s count=%u\n",phase,count);
}
