/* These syscall fixtures use ordinary resident user buffers only.
 * The demand path has a real shared-buffer I/O test in wal/demand.c. */
bool process_file_buffer(uint64_t start,uint64_t length) {
    (void)start;(void)length;
    return false;
}
bool process_file_prepare_buffer(uint64_t start,uint64_t length,bool write) {
    (void)start;(void)length;(void)write;
    assert(0 && "unexpected page-in for resident buffer");
    return false;
}
