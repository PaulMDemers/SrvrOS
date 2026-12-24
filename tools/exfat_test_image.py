"""Small in-memory fixture helper; only for disposable generated test images."""
import struct
import subprocess
from mk_exfat_image import file_entry
from generated_exfat import GeneratedExfat


def check_clean_image(path):
    """exfatprogs can emit ERROR while returning zero (e.g. bitmap length)."""
    result = subprocess.run(['/usr/sbin/fsck.exfat', '-n', str(path)],
                            capture_output=True, text=True)
    output = result.stdout + result.stderr
    if result.returncode or 'ERROR' in output or 'corrupted' in output or ': clean.' not in output:
        raise RuntimeError(output)
    return output


class ExfatFixture(GeneratedExfat):
    @staticmethod
    def checked_entry(name, first, data, attributes=0x20, data_length=None, contiguous=True):
        entry = bytearray(file_entry(name, first, data, attributes, data_length))
        entry[33] = 3 if contiguous and struct.unpack_from('<Q', entry, 56)[0] else 1  # AllocationPossible; optional NoFatChain.
        value = 0
        for byte in name.upper().encode('utf-16le'):
            value = (((value & 1) << 15) | (value >> 1)) + byte
            value &= 0xffff
        struct.pack_into('<H', entry, 36, value)
        value = 0
        for i, byte in enumerate(entry):
            if i in (2, 3): continue
            value = ((((value & 1) << 15) | (value >> 1)) + byte) & 0xffff
        struct.pack_into('<H', entry, 2, value)
        return entry

    def copy_file_aliases(self):
        """Materialize exact file aliases in a disposable in-memory fixture.

        The generated OS image deliberately shares immutable extents. External
        exfatprogs does not support that extension. Allocate independent copies
        before a standard-filesystem VM study; never change the source image.
        Refuse directory aliases, partial overlap and insufficient space before
        changing any bytes. Return the number of copied file entries.
        """
        def clusters(first, size=None, contiguous=False):
            out, seen = [], set()
            count = None if size is None else (size+self.cluster-1)//self.cluster
            while first < 0xfffffff8 and (count is None or len(out)<count):
                self.offset(first)
                if first in seen: raise ValueError('Cluster loop')
                seen.add(first);out.append(first)
                first = first+1 if contiguous else self.u32(self.fat+first*4)
            if count is not None and len(out)!=count: raise ValueError('Short chain')
            return out

        owners, directories, records, directory_clusters = {}, set(), [], set()
        def walk(first, size=None, contiguous=False):
            chain=clusters(first,size,contiguous)
            if any(c in directory_clusters for c in chain): raise ValueError('Directory alias')
            directory_clusters.update(chain)
            raw=self.chain(first,size,contiguous);off=0
            while off+32<=len(raw) and raw[off]:
                if raw[off]!=0x85:off+=32;continue
                length=(raw[off+1]+1)*32;entry=raw[off:off+length]
                if len(entry)!=length or off%self.cluster+length>self.cluster: raise ValueError('Split entry')
                child=struct.unpack_from('<I',entry,52)[0];n=struct.unpack_from('<Q',entry,56)[0]
                allocated=clusters(child,n,bool(entry[33]&2)) if n else []
                if struct.unpack_from('<H',entry,4)[0]&16:walk(child,n,bool(entry[33]&2))
                elif n:
                    key=(tuple(allocated),n,struct.unpack_from('<Q',entry,40)[0])
                    overlap={owners[c] for c in allocated if c in owners}
                    if overlap and overlap!={key}:raise ValueError('Partial file overlap')
                    if overlap:records.append((self.offset(chain[off//self.cluster])+off%self.cluster,entry,self.chain(child,n,bool(entry[33]&2))))
                    else:
                        for c in allocated:owners[c]=key
                off+=length
        walk(self.root)
        if directory_clusters.intersection(owners):raise ValueError('File/directory overlap')
        root=self.chain(self.root);bitmap_entries=[root[i:i+32] for i in range(0,len(root),32) if root[i]==0x81]
        if len(bitmap_entries)!=1:raise ValueError('Allocation bitmap count')
        bitmap=self.offset(struct.unpack_from('<I',bitmap_entries[0],20)[0])
        bitmap_size=struct.unpack_from('<Q',bitmap_entries[0],24)[0]
        if bitmap_size>self.cluster or bitmap_size<(self.count+7)//8:raise ValueError('Unsupported bitmap span')
        needed=sum((len(payload)+self.cluster-1)//self.cluster for _,_,payload in records)
        free=[i+2 for i in range(self.count) if not self.data[bitmap+i//8]&(1<<(i%8))][:needed]
        if len(free)!=needed:raise ValueError('Fixture full')
        cursor=0
        for offset,original,payload in records:
            count=(len(payload)+self.cluster-1)//self.cluster;chain=free[cursor:cursor+count];cursor+=count
            for i,c in enumerate(chain):
                bit=c-2;self.data[bitmap+bit//8]|=1<<(bit%8)
                struct.pack_into('<I',self.data,self.fat+c*4,chain[i+1] if i+1<count else 0xffffffff)
                block=payload[i*self.cluster:(i+1)*self.cluster];at=self.offset(c)
                self.data[at:at+self.cluster]=block+b'\0'*(self.cluster-len(block))
            entry=bytearray(original);entry[33]&=~2;struct.pack_into('<I',entry,52,chain[0])
            checksum=0
            for i,b in enumerate(entry):
                if i not in (2,3):checksum=(((checksum&1)<<15)|(checksum>>1))+b;checksum&=0xffff
            struct.pack_into('<H',entry,2,checksum);self.data[offset:offset+len(entry)]=entry
        return len(records)

    def add_request(self, run, version=1):
        self.add_directory_file('srvros-tests', f'{run}.req',
                                f'SRVROS-AUTOTEST-V{version} {run}\n'.encode())

    def add_directory_file(self, directory_name, filename, payload):
        self.add_directory_files(directory_name, {filename: payload})

    def add_directory_files(self, directory_name, files):
        if any(len(payload) > 16*1024*1024 for payload in files.values()): raise ValueError('Fixture payload too large')
        # Keep each entry set within one cluster, matching the production
        # packer, and reserve a terminating zero entry. Large fixtures can then
        # exercise listing/search limits without changing the test filesystem.
        directory_bytes = 0
        for filename, payload in files.items():
            size = len(self.checked_entry(filename, 0, payload))
            remaining = self.cluster - directory_bytes % self.cluster
            if size > remaining: directory_bytes += remaining
            directory_bytes += size
        directory_clusters = (directory_bytes + 32 + self.cluster - 1) // self.cluster
        needed = directory_clusters + sum((len(payload)+self.cluster-1)//self.cluster for payload in files.values())
        root = self.chain(self.root)
        bitmap_cluster = None
        end = 0
        while root[end]:
            if root[end] == 0x81:
                bitmap_cluster = struct.unpack_from('<I', root, end+20)[0]
            end += 32
        if bitmap_cluster is None: raise ValueError('No allocation bitmap')
        bitmap = self.offset(bitmap_cluster)
        free = [i+2 for i in range(self.count) if not self.data[bitmap+i//8] & (1 << (i%8))][:needed]
        if len(free) != needed: raise ValueError('Fixture full')
        directory_cluster = free[0]
        for cluster in free:
            bit = cluster-2
            self.data[bitmap+bit//8] |= 1 << (bit%8)
            struct.pack_into('<I', self.data, self.fat+cluster*4, 0xffffffff)
            off = self.offset(cluster)
            self.data[off:off+self.cluster] = b'\0'*self.cluster
        entries = bytearray()
        cursor = directory_clusters
        for filename, payload in files.items():
            count = (len(payload)+self.cluster-1)//self.cluster
            chain = free[cursor:cursor+count]
            cursor += count
            for index, cluster in enumerate(chain):
                off = self.offset(cluster)
                block = payload[index*self.cluster:(index+1)*self.cluster]
                self.data[off:off+len(block)] = block
                following = chain[index+1] if index+1<len(chain) else 0xffffffff
                struct.pack_into('<I', self.data, self.fat+cluster*4, following)
            entry = self.checked_entry(filename, chain[0] if chain else 0, payload, contiguous=False)
            if len(entry) > self.cluster - len(entries) % self.cluster:
                while len(entries) % self.cluster: entries += b'\x01' + b'\0'*31
            entries += entry
        entries += b'\0' * (directory_clusters*self.cluster-len(entries))
        for index, cluster in enumerate(free[:directory_clusters]):
            off = self.offset(cluster)
            self.data[off:off+self.cluster] = entries[index*self.cluster:(index+1)*self.cluster]
            following = free[index+1] if index+1<directory_clusters else 0xffffffff
            struct.pack_into('<I', self.data, self.fat+cluster*4, following)
        entry = self.checked_entry(directory_name, directory_cluster, b'', 0x10, directory_clusters*self.cluster, contiguous=False)
        # Generated root chain is contiguous; ensure this entry doesn't straddle
        # a cluster boundary and the next zero entry remains inside the root.
        if end % self.cluster + len(entry) + 32 > self.cluster: raise ValueError('Root slot straddles cluster')
        off = self.offset(self.root) + end
        self.data[off:off+len(entry)] = entry
