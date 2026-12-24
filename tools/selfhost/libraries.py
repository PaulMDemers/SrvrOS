"""Generate bounded recipes for the seed shell and make, using only guest inputs."""
from pathlib import Path


def stage(sdk: Path):
    lib = sdk / "lib"
    lib.mkdir()
    bootstrap = sdk / "bootstrap"
    lines = ["CC = ../bootstrap/seedcc", "AR = ../ar/ar", "all: libc libsrvrui"]
    for name, groups in (("c", ("lib",)), ("srvrui", ("desktop", "render", "widgets"))):
        members = []
        steps = []
        for group in groups:
            for src in sorted((bootstrap/group).glob("*.c")):
                obj = group[0] + "_" + src.stem + ".o"
                members.append(obj)
                steps.append(f"$(CC) -I../bootstrap -c -o {obj} ../bootstrap/{group}/{src.name}")
        if len(set(members)) != len(members):
            raise ValueError("duplicate archive member")
        archive = "lib" + name + ".a"
        for index in range(0, len(members), 7):
            steps.append(f"$(AR) rcs {archive} " + " ".join(members[index:index + 7]))
        steps.append(f"../ar/ranlib {archive}")
        previous = ""
        for i in range(0, len(steps), 24):
            target = f"build-{name}-{i}"
            lines.append(f"{target}: {previous}".rstrip())
            previous = target
            lines.extend("\t" + command for command in steps[i:i + 24])
        lines.append(f"lib{name}: {previous}")
    if max(map(len, lines)) > 220:
        raise ValueError("SDK recipe exceeds guest shell limit")
    (lib/"Makefile").write_text("\n".join(lines)+"\n")
