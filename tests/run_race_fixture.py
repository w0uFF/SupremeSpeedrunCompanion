"""Exercise the actual standalone CLI without installing a game or launcher."""
import subprocess
import sys


HEADER = b"SSC_RACE_FIXTURE 1\n"
HUMAN = b"selected_human_time_attack"


def event(sequence, generation, kind, ticks, role=HUMAN, suffix=b""):
    return b" ".join((str(sequence).encode(), str(generation).encode(), kind, role,
                     str(ticks).encode(), b"1000")) + suffix + b"\n"


TRACE = (
    event(1, 1, b"prepared", 5) +
    event(2, 1, b"go", 10) +
    event(3, 1, b"reset_to_track", 20) +
    event(4, 1, b"finish", 25, b"ai") +
    event(5, 2, b"retry", 30) +
    event(6, 2, b"go", 40) +
    event(7, 2, b"finish", 95) +
    event(8, 2, b"result_display", 120, suffix=b" 0 0 2 4") +
    event(9, 0, b"departure", 130, b"menu")
)


def run(executable, data, *args):
    return subprocess.run([executable, *args], input=data, capture_output=True,
                          timeout=5, check=False)


def check(condition, message):
    if not condition:
        raise AssertionError(message)


def main(executable):
    default = run(executable, b"")
    check(default.returncode == 0 and b"no game access" in default.stdout, default)
    for payload in (HEADER + TRACE, (HEADER + TRACE).replace(b"\n", b"\r\n"),
                    (HEADER + TRACE).rstrip(b"\n")):
        result = run(executable, payload, "--race-fixture")
        check(result.returncode == 0 and not result.stderr, result)
        lines = result.stdout.splitlines()
        check(len(lines) == 9, lines)
        check(b"event=finish role=ai" in lines[3] and lines[3].endswith(b"decision=ignored_non_player"), lines[3])
        check(lines[7].endswith(b"rta_begin_ticks=40 rta_end_ticks=95 rta_ns=55000000 igt=0:00.04"), lines[7])
        check(sum(b" rta_ns=" in line for line in lines) == 1, lines)

    cases = (
        (b"SSC_RACE_FIXTURE 2\n" + TRACE, b"Unsupported"),
        (HEADER, b"no events"),
        (HEADER + TRACE + b" " * 163, b"oversized"),
        (HEADER + TRACE + b"10 2 departure menu 18446744073709551616 1000\n", b"Malformed"),
        (HEADER + TRACE + event(10, 0, b"departure", 140, b"native"), b"Malformed"),
        (HEADER + TRACE.replace(b" 0 0 2 4\n", b" 0 0 2 100\n"), b"Malformed"),
        (HEADER + TRACE.replace(b"7 2 finish", b"8 2 finish"), b"Rejected"),
        (HEADER + TRACE + b"\x00\n", b"Malformed"),
        (HEADER + TRACE + b"\x1a\n", b"Malformed"),
        (HEADER + b"".join(event(i, 0, b"departure", i, b"menu") for i in range(1, 258)),
         b"row 257"),
    )
    for payload, expected in cases:
        result = run(executable, payload, "--race-fixture")
        check(result.returncode == 2 and not result.stdout and expected in result.stderr, result)
    bad_flag = run(executable, b"", "--native")
    check(bad_flag.returncode == 2 and not bad_flag.stdout, bad_flag)
    print("race fixture CLI: PASS")


if __name__ == "__main__":
    main(sys.argv[1])
