# Interactive C debugging in SrvrOS

Use `srvrdbg` to pause a single-threaded C program at source checkpoints
and inspect selected values. It runs inside the program. It needs the
onboard C compiler and the SrvrOS sources. It works independently of
GDB and requires no process attachment or remote service.

## Try the demo

From the [single-volume source workspace](../../docs/git-https.md#one-workspace)
run in the guest shell

```sh
export PATH=/fat/bin:/
cd /out/os/tools/srvrdbg
cc -DSRVRDBG -o /build/demo demo.c srvrdbg.c
/build/demo
```

The program stops at the first instrumented entry. These commands pause
on the second call to `multiply`, show its inputs and callers, step to
the product, return to the loop and step over the final call.

```text
list
break multiply if n == 2
continue
bt
locals
step
print product
finish
locals
next
print total
continue
```

Expect `product = 14`, then `total = 21`, `total = 42` and the program's
`answer = 42`. To run a release build, compile `cc -o /build/demo demo.c`.

## Instrument a program

Include [srvrdbg.h](srvrdbg.h) and add `DBG_ENTER(...)` at the entry of
each function of interest. Use `DBG_POINT(...)` at a line where the program
should let you step or break. Pair the entry with `DBG_LEAVE()` on every
return path. The breakpoint stops before the next statement executes.
[demo.c](demo.c) illustrates the conventions.

Pass a comma-separated list of `DBG_INT(x)`, `DBG_UINT(x)`, `DBG_REAL(x)` or
`DBG_STR(x)` at each entry or point. An empty list is fine. Use initialized
values and simple, side-effect-free names. Strings must be NULL or readable
NUL-terminated strings. The display truncates strings at 128 bytes. Avoid
including sensitive data in the trace. The debugger sees only the current
point's values. Caller frames retain their most recent checkpoint locations.

Compile the instrumented translation units with `-DSRVRDBG` and link
[srvrdbg.c](srvrdbg.c) with the flag enabled. For a release build, omit
the flag and the runtime. The macros then discard even their arguments.

## Commands

| Command | Effect |
| --- | --- |
| `help` | Show command names |
| `list` | Show nearby source from the recorded file path. Run from the build directory for relative paths |
| `bt` | Show the stack of instrumented functions |
| `locals`, `print NAME` | Display values exposed here |
| `break FUNCTION` | Stop on entry |
| `break FILE:LINE`, `break LINE` | Stop at an instrumented line in the named or current file |
| `breaks`, `delete N`, `delete all` | List or remove breakpoints |
| `step` | Stop at the next checkpoint, including function entries |
| `next` | Step over calls |
| `finish` | Stop at the next checkpoint in a caller |
| `continue` | Run until a breakpoint or normal exit |
| `detach` | Disable all further stops and keep running |
| `quit` | Exit this program with failure status |

Append `if NAME == INTEGER` to a breakpoint for an integer equality test
at that checkpoint. Separate tokens with spaces. The comparison constant
is signed 64-bit decimal. File matching accepts a full recorded path or
a basename. A breakpoint on an uninstrumented line will never fire.
Breakpoints take priority over `next` and `finish`.

The runtime shares standard input and output with the program. EOF detaches.
Keep commands within 255 bytes. The limits are 16 breakpoints and 64
instrumented frames. The stack requires balanced calls. Avoid long jumps
over instrumented returns, signal handlers and concurrent use. There is no
instruction stepping, arbitrary memory access or automatic local discovery.

## Checks

From the SrvrOS root run `python3 tools/srvrdbg/test_host.py` for the
C99 host tests. The [portkit smoke test](../../docs/testing.md) compiles the
demo with the live guest compiler, then drives its console interactively
on the first boot and again after the disk remounts.
