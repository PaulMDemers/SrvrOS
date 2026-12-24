# Unpack source releases on SrvrOS

Use `unpack [--strip-components=1] [--subtree=DIR|--files-from=PATH] ARCHIVE NEW_DIRECTORY` with a trusted
source release whose digest or repository pin you have already verified.
The command creates the destination under an existing, trusted parent.
It refuses an existing destination or duplicate output file. A failure can
leave a partial tree, so use a fresh path for the next attempt. Reserve
enough space for the selected source tree.

`--files-from=PATH` reads at most 4,096 exact relative file names, one
per line, up to 256 KiB total. Names refer to paths after any component
removal. List only regular files. The command creates their parent
directories and fails if a requested file is missing or repeated.
It still checks paths, member types and checksums throughout the archive.
Use this option for a release with many more files than its build needs.

The guest build uses the same checkouts as
[`tools/selfhost/native/fetch.sh`](../../selfhost/native/fetch.sh), including
XZ Embedded and bzip2 under `/devkit`, the OS at `/devkit/os`, and zlib
at `/out/ports/upstream/zlib`. Run in the guest shell with a writable
`/build` and the self-host compiler available.

```sh
sh /devkit/os/tools/portkit/unpack/build.sh
/build/unpack --strip-components=1 /out/ports/upstream/samurai/samurai-1.3.tar.gz /build/samurai
```

For the single-volume layout with `/out/{os,xz,bzip2,ports}`, run
`sh /out/os/tools/portkit/unpack/build.sh single` instead.

The strip flag removes one leading component from each member and
skips entries with no remaining name. Use `--subtree=src` to write only
members under `src/` after stripping, retaining that prefix. Path and
type checks still apply to skipped entries. Extraction must produce at least
one regular file. Exit status 0 means success, 1 means extraction failed,
and 2 indicates a usage error.

## Supported archives

- Plain tar or a single gzip, bzip2 or XZ stream, detected by content.
  The decoder uses 32 KiB input and output buffers and allows up to a
  64 MiB XZ dictionary. XZ supports LZMA2 and CRC32 or CRC64. The tool
  checks the tar headers, two final zero blocks, trailing zero blocks
  and the compression stream through its end.
- The live compiler and standard libc suffice. The XZ dictionary and
  bzip2 decoder workspace use anonymous mappings outside the guest heap.
  Allow 64 MiB for the GMP release dictionary or about 4 MiB for the
  Binutils bzip2 workspace, plus memory for the program and extracted
  files in the volatile build volume.
- Regular files and directories, including traditional octal headers,
  ustar prefixes, GNU long names and local pax paths. Extension records
  are limited to 64 KiB. The tool ignores comments, timestamps and
  ownership in pax headers. It rejects other pax keys.
- The tool creates directories with mode 0755 inside a private root
  and files with mode 0644 or 0755 according to the executable bits,
  subject to the filesystem and umask. It does not restore ownership,
  timestamps, special permission bits or extended attributes.
- Absolute paths, parent components, control characters, backslashes,
  colons, links and special files are rejected. This excludes the Git
  release archives containing `RelNotes` symlinks.

## Host tests

From the SrvrOS root, point `--deps` at a directory containing the
`xz` and `bzip2` checkouts pinned by the fetch script. The default
is `build/native-prep`.

```sh
python3 tools/portkit/unpack/test_unpack.py --deps build/native-prep --output build/foundation/unpack/unpack
```

The test remaps the guest build recipe to the host compiler, uses a
temporary directory under `build/foundation/unpack`, and checks streaming,
bad archives and unsafe names. It compares the extracted Samurai, TinyCC
and pkgconf releases with Python's tar reader. The Linux tests also limit
individual malloc requests to 1 MiB while decoding bzip2 and a 64 MiB XZ
dictionary, then check rejection of a larger dictionary. Guest execution
requires a separate SrvrOS run.
