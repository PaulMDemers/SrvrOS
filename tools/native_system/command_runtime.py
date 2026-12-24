"""Select runtime inputs for the guest command-line programs."""


def command_runtime(sdk):
    """Reuse only bootstrap groups made entirely of command-line runtime files."""
    library = sdk / "lib"
    needed = {"mem.c", "mouse.c", "newlib_syscalls.c", "signal_runtime.c", "sys.c"}
    needed.update(path.name for path in library.glob("posix_*.c"))
    inputs = ["crt.o"]
    # Group boundaries move as the SDK adds app or desktop modules. Mixed
    # groups must contribute individual sources, not the complete object.
    for line in (sdk / "Makefile").read_text().splitlines():
        words = line.split()
        if "-o" not in words or words[-1] == "-o":
            continue
        target = words.index("-o") + 1
        obj = words[target]
        if not (obj.startswith("libc") and obj.endswith(".o") and obj[4:-2].isdigit()):
            continue
        sources = words[target + 1:]
        selected = [src for src in sources if src.startswith("lib/") and src[4:] in needed]
        inputs.extend([obj] if selected and selected == sources else selected)
        needed.difference_update(src[4:] for src in selected)
    if needed:
        raise ValueError(f"missing bootstrap runtime sources: {sorted(needed)}")
    return "-I../bootstrap -r -o obj/base.o " + " ".join("../bootstrap/" + src for src in inputs)
