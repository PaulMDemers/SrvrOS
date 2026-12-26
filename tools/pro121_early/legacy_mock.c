/* Disposable x64 test provider. Address is always a token, never a pointer.
 * Declare the Framework access pairs independently of the Zig caller. */
#include <stddef.h>
#include <stdint.h>

#define EFIAPI __attribute__((ms_abi))
#define ERROR(n) ((UINT64_C(1) << 63) | (n))

typedef struct cpu_io cpu_io;
typedef enum { WidthUint8, WidthUint16, WidthUint32, WidthUint64 } width;
typedef uintptr_t (EFIAPI *access_fn)(cpu_io *, width, uint64_t, uintptr_t, void *);
typedef struct { access_fn read, write; } access_pair;
struct cpu_io { access_pair mem, io; };

_Static_assert(sizeof(uintptr_t) == 8 && sizeof(width) == 4, "x64 firmware ABI");
_Static_assert(sizeof(cpu_io) == 32 && offsetof(cpu_io, mem.read) == 0 &&
               offsetof(cpu_io, mem.write) == 8 && offsetof(cpu_io, io.read) == 16 &&
               offsetof(cpu_io, io.write) == 24, "access pair layout");

struct { uint32_t before, word, after; } mock_buffer;
static uint32_t gsts, fault, step;
uint32_t mock_calls, mock_unexpected;
cpu_io mock_provider;

static uintptr_t EFIAPI forbidden(cpu_io *self, width size, uint64_t address,
                                  uintptr_t count, void *buffer)
{
    (void)self; (void)size; (void)address; (void)count; (void)buffer;
    ++mock_unexpected;
    return ERROR(15);
}

uintptr_t EFIAPI mock_read(cpu_io *self, width size, uint64_t address,
                           uintptr_t count, void *buffer)
{
    static const uint8_t order[] = {
        28, 0, 12, 8, 12, 20, 16, 20, 36, 32, 36, 188, 184, 188, 28
    };
    const uint32_t i = mock_calls++;
    const unsigned offset = order[i % sizeof(order)];
    if (i >= 30 || self != &mock_provider || size != WidthUint32 || count != 1 ||
        address != UINT64_C(0x100004000) + offset || buffer != &mock_buffer.word ||
        ((uintptr_t)buffer & 3) || mock_buffer.word != UINT32_MAX)
        return forbidden(self, size, address, count, buffer);

    uint32_t word;
    switch (offset) {
    case 0: word = 0x10; break;
    case 8: word = 0x20660462; break;
    case 12: word = 0x00d2008c; break;
    case 16: word = 0x00f010da; break;
    case 20: word = 0; break;
    case 28: word = gsts; break;
    case 32: word = 0x00123000; break;
    case 36: word = 1; break;
    case 184: word = 0x00456007; break;
    case 188: word = 2; break;
    default: return forbidden(self, size, address, count, buffer);
    }
    if (i == step) {
        switch (fault) {
        case 1: return ERROR(3);                         /* EFI_UNSUPPORTED */
        case 2: return ERROR(2);                         /* EFI_INVALID_PARAMETER */
        case 3: mock_buffer.word = word; return ERROR(7); /* dirty failure */
        case 4: return 0;                                /* no output */
        case 5: word = UINT32_MAX; break;
        case 6: word ^= 0x1000; break;
        case 7: mock_buffer.before ^= 1; break;
        case 8: mock_buffer.after ^= 1; break;
        case 9: mock_provider.mem.read = forbidden; break;
        case 10: mock_provider.mem.read = NULL; break;
        case 11: mock_buffer.word = word; return 1;       /* nonzero warning */
        }
    }
    *(uint32_t *)buffer = word;
    return 0;
}

void mock_reset(uint32_t status, uint32_t failure, uint32_t index)
{
    gsts = status;
    fault = failure;
    step = index;
    mock_calls = mock_unexpected = 0;
    mock_provider.mem.read = mock_read;
    mock_provider.mem.write = mock_provider.io.read = mock_provider.io.write = forbidden;
}
