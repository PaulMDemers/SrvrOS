#include "file_range.h"

/* Descriptor page cache. Only fully initialized ordinary files on mounted
 * block devices qualify. Never overwrite an imported alias or a sidecar. */
bool exfat_range_supported(const struct vfs_node *node) {
    if (!node || node->type!=VFS_NODE_FILE || node->read_all!=exfat_read_all ||
        !node->private_data || node->metadata.nlink!=1) return false;
    const struct exfat_file *f=node->private_data;
    if (!f->volume || f->volume->image || f->valid_size!=f->size ||
        f->volume->cluster_size>SRV_FILE_STREAM_CHUNK ||
        f->allocated_clusters!=clusters_for_size(f->volume,f->size)) return false;
    uint64_t index;
    struct exfat_mount *m=find_mount_and_index_for_file(node->path,&index);
    return m && file_slot(m,index)==f && !stream_internal(m,node->path) && !stream_alias(m,index);
}

uint64_t exfat_range_limit(const struct vfs_node *node) {
    const struct exfat_file *f=node->private_data;
    return (uint64_t)f->volume->cluster_count*f->volume->cluster_size;
}

static bool range_shrink(struct stream_lease *h,const char *path,uint64_t size) {
    struct exfat_file *f=h->file;
    struct exfat_volume *v=f->volume;
    if (!size) return overwrite_file(path,NULL,0);
    uint64_t keep=clusters_for_size(v,size);
    struct exfat_file tail=*f;
    tail.allocated_clusters-=keep;
    uint32_t last=0;
    if (tail.allocated_clusters &&
        (!stream_cluster(h,keep-1,&last) || !stream_cluster(h,keep,&tail.first_cluster))) return false;
    /* Publish the shorter length before detaching or freeing any clusters. */
    if (!update_file_length(f,path,size) || !volume_flush(v)) return false;
    f->allocated_clusters=keep;
    if (tail.allocated_clusters) {
        if (!f->no_fat_chain && (!write_fat_entry(v,last,0xffffffffu) || !volume_flush(v))) return false;
        if (!free_file_clusters(&tail)) return false;
    }
    return exfat_metadata_changed(path,NULL);
}

/* Write back only dirty data. Length growth uses the bounded stream allocator
 * and its ordered allocation, data and directory publication barriers. */
int64_t exfat_range(const struct vfs_node *node,struct file_cursor *cursor,
    enum file_range_op op,uint64_t pos,void *data,uint64_t count) {
    struct fs_scope access;
    if (!fs_enter(&access)) return SRV_ERR_BUSY;
    int64_t result=SRV_ERR_IO;
    struct stream_lease h={0};
    uint64_t slot;
    if (!exfat_range_supported(node) || vfs_lookup(node->path)!=node ||
        exfat_stream_busy(node->path,false)) goto out;
    struct exfat_mount *m=find_mount_and_index_for_file(node->path,&slot);
    if (!m || !stream_bind(&h,m,slot,op!=RANGE_READ)) goto out;
    struct exfat_file *f=h.file;
    struct exfat_volume *v=f->volume;
    if (pos>f->size || count>UINT64_MAX-pos || (!data && count) ||
        (op==RANGE_READ && count>f->size-pos)) goto out;
    h.ranges=cursor;
    h.cursor_index=cursor->index;
    h.cursor_cluster=cursor->cluster;
    h.cursor_valid=cursor->cluster!=0;
    uint64_t existing=count<f->size-pos?count:f->size-pos;
    if (op==RANGE_SHRINK) {
        struct mutation_scope scope;
        if (!mutation_begin(m,&scope,node->path,0,0,"range-shrink")) goto out;
        if (mutation_end(&scope,range_shrink(&h,node->path,pos))) result=0;
        *cursor=(struct file_cursor){0};
        goto out;
    }
    if (existing) {
        struct mutation_scope scope;
        bool writing=op==RANGE_WRITE;
        bool retry=false;
        struct mutation_growth request={.payload=pos%v->cluster_size+existing};
        if (writing && existing==count && v->device->begin_growth && v->device->missing_pages) {
            /* Walk actual extents under the owner. Preserve the caller's
             * cursor on refusal. Mixed overwrite/extend requests retain
             * the original bound until the append is separately admitted. */
            struct stream_lease probe=h;
            probe.ranges=NULL;
            for (uint64_t done=0;done<existing;) {
                uint64_t at=pos+done,within=at%v->cluster_size,base,missing;
                uint64_t n=v->cluster_size-within;
                if (n>existing-done) n=existing-done;
                uint32_t c;
                if (!stream_cluster(&probe,at/v->cluster_size,&c) || !cluster_offset(v,c,&base) ||
                    !v->device->missing_pages(v->device,base+within,n,&missing)) goto out;
                request.pages+=missing;
                done+=n;
            }
            request.payload=0;
        }
        if (writing && !mutation_begin_result(m,&scope,node->path,0,0,request,&retry,"range-write")) {
            if (retry) result=SRV_ERR_NOMEM;
            goto out;
        }
        enum exfat_io_phase previous=v->io_phase;
        v->io_phase=EXFAT_IO_DATA;
        bool ok=true;
        for (uint64_t done=0;done<existing;) {
            uint64_t at=pos+done,within=at%v->cluster_size,base;
            uint64_t n=v->cluster_size-within;
            if (n>existing-done) n=existing-done;
            uint32_t c;
            if (!stream_cluster(&h,at/v->cluster_size,&c) || !cluster_offset(v,c,&base) ||
                !(writing ? volume_write(v,base+within,(uint8_t *)data+done,n)
                          : volume_read(v,base+within,(uint8_t *)data+done,n))) {
                ok=false;break;
            }
            done+=n;
        }
        v->io_phase=previous;
        if (writing) {
            /* Keep the existing mtime/ctime and sidecar publication contract. */
            if (ok && existing==count)
                ok=volume_flush(v) && vfs_update_file_size(node->path,f->size);
            ok=mutation_end(&scope,ok);
        }
        if (!ok) goto out;
    }
    if (existing<count) {
        result=stream_append_data(&h,(uint8_t *)data+existing,count-existing);
        if (result<0) goto out;
    }
    cursor->index=h.cursor_index;cursor->cluster=h.cursor_cluster;
    result=0;
out:
    fs_leave(&access);
    return result;
}
