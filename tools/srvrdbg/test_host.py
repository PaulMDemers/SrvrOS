"""Exercise the debugger protocol, instrumentation and release builds on a C99 host."""
from pathlib import Path
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent


def compile_program(path, source, debug=True):
    extra = ["-DSRVRDBG", HERE / "srvrdbg.c"] if debug else []
    subprocess.run(["cc", "-std=c99", "-pedantic", "-Wall", "-Wextra", "-Werror",
                    "-I", HERE, "-o", path, source, *extra], check=True)


def run(path, commands, *expected, status=0):
    p = subprocess.run([path], input=commands, text=True, capture_output=True, timeout=5)
    assert p.returncode == status, p
    start = 0
    for fragment in expected:
        found = p.stdout.find(fragment, start)
        assert found >= 0, (fragment, p.stdout)
        start = found + len(fragment)
    return p.stdout


def test(root):
    demo = root / "demo"
    compile_program(demo, HERE / "demo.c")
    run(demo, "list\nb multiply if n == 2\nc\nbt\nlocals\ns\np product\nfinish\nlocals\nn\np total\nc\n",
        "-> 15", "DBG_ENTER(", "Breakpoint 1 at multiply if n == 2", "Hit breakpoint 1",
        "#0 multiply at ", "#1 main at ", "factor = 7", "n = 2", "product = 14",
        "i = 3", "total = 21", "total = 42", "answer = 42")
    out = run(demo, "b demo.c:7 if product == 21\nb 17\nbreaks\ndelete 2\nc\np product\ndetach\n",
              "Breakpoint 2 at ", "Breakpoint 1 at demo.c:7", "Hit breakpoint 1",
              "product = 21", "answer = 42")
    assert "Hit breakpoint 2" not in out
    run(demo, "b 0\nb x:0\nb f if x == invalid\nb f if x == 99999999999999999999\n"
              "delete 1\np missing\n" + "x" * 260 + "\nhelp\n",
        *["Usage: break"] * 4, "No such breakpoint", "No such local", "Command too long",
        "finish", "answer = 42")
    run(demo, "b x\n" * 17 + "delete all\nb y\ndetach\n",
        "Breakpoint 16", "Breakpoint table full", "Breakpoint 1 at y", "answer = 42")
    run(demo, "quit\n", status=1)
    compile_program(demo, HERE / "demo.c", debug=False)
    assert run(demo, "quit\n") == "answer = 42\n"

    custom = root / "probe.c"
    custom.write_text(r'''
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include "srvrdbg.h"
int main(void) {
    int seen = 0;
    char tokens[] = "x y";
    if (!strtok(tokens, " ")) return 2;
    errno = EDOM;
    DBG_ENTER();
    DBG_POINT(DBG_UINT(++seen), DBG_REAL(1.25), DBG_STR(NULL), DBG_STR("a\n\\"));
    DBG_LEAVE();
    if (errno != EDOM || strcmp(strtok(NULL, " "), "y")) return 3;
    printf("seen %d\n", seen);
    DBG_POINT();
    return 0;
}
''')
    compile_program(demo, custom)
    run(demo, "b x:bad\ns\nlocals\nc\n",
        "++seen = 1", "1.25 = 1.25", "NULL = NULL", r'"a\x0a\\"', "seen 1", "unbalanced")
    compile_program(demo, custom, debug=False)
    assert run(demo, "") == "seen 0\n"


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as tmp:
        test(Path(tmp))
    print("Cooperative debugger checks passed")
