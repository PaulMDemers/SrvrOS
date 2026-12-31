/* Private TinyCC helpers for the port builder. A GCC-built live CRT
 * supplies neither bootstrap atomics nor the TinyCC TLS block. */
.text
.global port_heap_cas
port_heap_cas:
    mov (%rsi),%eax
    lock cmpxchgl %edx,(%rdi)
    je 1f
    mov %eax,(%rsi)
    xor %eax,%eax
    ret
1:
    mov $1,%eax
    ret

.global port_heap_exchange
port_heap_exchange:
    mov %esi,%eax
    xchgl %eax,(%rdi)
    ret
