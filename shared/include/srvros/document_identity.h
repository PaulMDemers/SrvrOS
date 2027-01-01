#ifndef SRVROS_DOCUMENT_IDENTITY_H
#define SRVROS_DOCUMENT_IDENTITY_H
#include <stdint.h>

/* A live selection, never persisted. Zero/zero means an ordinary path. */
struct desk_file_identity { uint64_t device,inode; };
struct srv_document_snapshot {
    struct desk_file_identity identity;
    uint64_t size, modified;
};
static inline int desk_identity_valid(struct desk_file_identity id) {
    return !!id.device==!!id.inode;
}
static inline int desk_identity_equal(struct desk_file_identity a,struct desk_file_identity b) {
    return a.device==b.device && a.inode==b.inode;
}

/* Keep argv unchanged for both native and third-party bundles. One fixed
 * width value carries the startup document only. Reject malformed tags. */
#define DESK_DOCUMENT_ID_ENV "SRVROS_DOCUMENT_ID"
#define DESK_DOCUMENT_ID_LENGTH 32
static inline void desk_identity_format(char *out,struct desk_file_identity id) {
    for(unsigned i=0;i<DESK_DOCUMENT_ID_LENGTH;i++) {
        uint64_t value=i<16?id.device:id.inode;
        out[i]="0123456789abcdef"[(value>>(60-4*(i%16)))&15];
    }
    out[DESK_DOCUMENT_ID_LENGTH]=0;
}
static inline int desk_identity_parse(const char *value,struct desk_file_identity *out) {
    struct desk_file_identity id={0,0};
    if(value) {
        for(unsigned i=0;i<DESK_DOCUMENT_ID_LENGTH;i++) {
            char c=value[i];
            unsigned digit;
            if(c>='0' && c<='9')digit=c-'0';
            else if(c>='a' && c<='f')digit=c-'a'+10;
            else return -1;
            uint64_t *part=i<16?&id.device:&id.inode;
            *part=(*part<<4)|digit;
        }
        if(value[DESK_DOCUMENT_ID_LENGTH] || !id.device || !id.inode)return -1;
    }
    *out=id;return 0;
}
#endif
