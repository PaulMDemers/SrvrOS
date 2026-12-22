/* Developer SDK heap for workloads with tens of thousands of live blocks.
 * Split only aligned spans, keep a physical neighbor list for coalescing
 * and use free payload space for the pointers in each size class. */
struct block_header {
    size_t size;
    struct block_header *previous, *next;
    uintptr_t used;
};
struct free_links {
    struct block_header *previous, *next;
};
static struct block_header *first_block, *last_block;
static struct block_header *bins[sizeof(size_t) * 8];

static size_t bucket(size_t size) {
    size_t index = 0;
    for (size /= ALIGNMENT; size > 1; size >>= 1) ++index;
    return index;
}

static struct free_links *links(struct block_header *b) {
    return (struct free_links *)(b + 1);
}

static void enqueue(struct block_header *b) {
    size_t index = bucket(b->size);
    b->used = 0;
    links(b)->previous = 0;
    links(b)->next = bins[index];
    if (bins[index]) links(bins[index])->previous = b;
    bins[index] = b;
}

static void dequeue(struct block_header *b) {
    struct free_links *node = links(b);
    if (node->previous) links(node->previous)->next = node->next;
    else bins[bucket(b->size)] = node->next;
    if (node->next) links(node->next)->previous = node->previous;
}

static void insert_after(struct block_header *previous, struct block_header *b) {
    b->previous = previous;
    b->next = previous ? previous->next : 0;
    if (previous) previous->next = b;
    else first_block = b;
    if (b->next) b->next->previous = b;
    else last_block = b;
}

static struct block_header *take_block(size_t size) {
    for (size_t i = bucket(size); i < sizeof bins / sizeof bins[0]; ++i) {
        for (struct block_header *b = bins[i]; b; b = links(b)->next) {
            if (b->size >= size) {
                dequeue(b);
                return b;
            }
        }
    }
    size_t chunk = size + sizeof(struct block_header);
    if (chunk < HEAP_CHUNK_SIZE) chunk = HEAP_CHUNK_SIZE;
    /* Another sbrk caller can leave an unaligned break between arenas. */
    void *start = sbrk(0);
    if (start == (void *)-1) return 0;
    size_t padding = (-(uintptr_t)start) & (ALIGNMENT-1);
    void *mem = sbrk((intptr_t)(chunk + padding));
    if (mem == (void *)-1) return 0;
    size_t offset = (-(uintptr_t)mem) & (ALIGNMENT-1);
    if (offset > padding) return 0;
    struct block_header *b = (struct block_header *)((unsigned char *)mem + offset);
    b->size = chunk - sizeof(*b);
    insert_after(last_block, b);
    return b;
}

void *malloc(size_t size) {
    if (size > (size_t)INTPTR_MAX - sizeof(struct block_header) - 2*ALIGNMENT) {
        errno = ENOMEM;
        return 0;
    }
    size = size ? align_size(size) : ALIGNMENT;
    heap_lock();
    struct block_header *b = take_block(size);
    if (!b) {
        heap_unlock();
        errno = ENOMEM;
        return 0;
    }
    if (b->size >= size + sizeof(*b) + ALIGNMENT) {
        struct block_header *rest = (struct block_header *)((unsigned char *)(b+1) + size);
        rest->size = b->size - size - sizeof(*rest);
        b->size = size;
        insert_after(b, rest);
        enqueue(rest);
    }
    b->used = (uintptr_t)b;
    heap_unlock();
    return b+1;
}

static struct block_header *find_heap_block(void *ptr) {
    if (!first_block || (uintptr_t)ptr % ALIGNMENT ||
        (uintptr_t)ptr < (uintptr_t)(first_block+1) ||
        (uintptr_t)ptr > (uintptr_t)(last_block+1)) return 0;
    struct block_header *b = (struct block_header *)ptr - 1;
    return b->used == (uintptr_t)b ? b : 0;
}

static void merge_next(struct block_header *b) {
    struct block_header *next = b->next;
    if (!next || next->used || (unsigned char *)(b+1)+b->size != (unsigned char *)next)
        return;
    dequeue(next);
    b->size += sizeof(*next) + next->size;
    b->next = next->next;
    if (b->next) b->next->previous = b;
    else last_block = b;
}

static void release_block(struct block_header *b) {
    merge_next(b);
    enqueue(b);
    if (b->previous && !b->previous->used) {
        struct block_header *prev = b->previous;
        dequeue(prev);
        merge_next(prev);
        enqueue(prev);
    }
}
