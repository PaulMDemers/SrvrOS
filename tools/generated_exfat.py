"""Read the controlled, in-memory output of mk_exfat_image."""
import struct


class GeneratedExfat:
    def __init__(self, data):
        self.data = bytearray(data)
        if self.data[3:11] != b'EXFAT   ': raise ValueError('Not exFAT')
        self.sector = 1 << self.data[108]
        self.cluster = self.sector << self.data[109]
        self.fat = self.u32(80) * self.sector
        self.heap = self.u32(88) * self.sector
        self.count = self.u32(92)
        self.root = self.u32(96)

    def u32(self, off): return struct.unpack_from('<I', self.data, off)[0]
    def offset(self, cluster):
        if not 2 <= cluster < self.count + 2: raise ValueError('Invalid cluster')
        return self.heap + (cluster-2)*self.cluster

    def chain(self, first, size=None, contiguous=False):
        if size == 0: return b''
        chunks, seen = [], set()
        while first < 0xfffffff8:
            if first in seen: raise ValueError('Cluster loop')
            seen.add(first)
            off = self.offset(first)
            chunks.append(bytes(self.data[off:off+self.cluster]))
            if size is not None and len(chunks)*self.cluster >= size: break
            first = first+1 if contiguous else self.u32(self.fat+first*4)
        result = b''.join(chunks)
        return result if size is None else result[:size]

    def entries(self, directory):
        off = 0
        while off+32 <= len(directory) and directory[off]:
            if directory[off] != 0x85:
                off += 32; continue
            n = directory[off+1]+1
            entry = directory[off:off+n*32]
            name_len = entry[35]
            name_bytes = b''.join(entry[i+2:i+32] for i in range(64, len(entry), 32))
            name = name_bytes[:name_len*2].decode('utf-16le')
            yield name, entry
            off += n*32

    def read(self, path):
        directory = self.chain(self.root)
        for part in path.split('/'):
            entry = next(e for name, e in self.entries(directory) if name == part)
            first = struct.unpack_from('<I', entry, 52)[0]
            size = struct.unpack_from('<Q', entry, 56)[0]
            directory = self.chain(first, size, bool(entry[33] & 2))
        return directory
