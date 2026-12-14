"""Exercise production command handling without discovering or waking real GPUs."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

binary = Path(sys.argv[1]).resolve()
stock = Path("evidence/runs/nvapi-running-vbios-20261109.bin").resolve()

def run(*args, code=0, mode=None, keys=""):
    env = dict(os.environ)
    env.pop("DIAG_TEST", None)
    if mode:
        env["DIAG_TEST"] = mode
    proc = subprocess.run([binary, *args], input=keys, capture_output=True,
                          text=True, env=env, timeout=5)
    assert proc.returncode == code, (args, proc)
    return proc.stdout + proc.stderr

for arg in ["--help", "-h", "Help"]:
    assert "build-offline" in run(arg)
for args in [("remove",), ("apply", "--dry-run"), ("build-offline",),
             ("apply", "--nvvdd-weight", "251"), ("apply", "--msvdd-weight", "49")]:
    run(*args, code=1)
for args in [("apply", "--allow-non-dell", "--allow-turing", "--static-6w",
              "--msvdd-weight", "50", "--nvvdd-weight", "250"),
             ("rollback",), ("rollback", "--auto"), ("enable-guard",),
             ("disable-guard",), ("guard-loop",), ("check-reapply",)]:
    assert "unsupported" in run(*args, code=1).lower()
assert "752.67 W" in run("DIAGNOSE", mode="cap")
report = run("diagnose", "--report", mode="cap")
assert report == run("report", mode="cap") and "### Diagnostic Report" in report
assert "752.67 W" in report and "ACTIVE" in report and "0000:01" not in report
assert "implausible" in report.lower()
assert "disagree" in run("report", mode="ac-mismatch")
assert "disagree" not in report
assert "hardware power brake" in run("diagnose", mode="brake")
assert "implausible" not in run("diagnose", mode="idle").lower()
assert "No NVIDIA" in run("diagnose", mode="missing", code=1)
for args in [("report",), ("diagnose",)]:
    missing = run(*args, mode="missing-values")
    assert "unavailable" in missing and "429496" not in missing and "ACTIVE" not in missing
menu = run(keys="2\n3\n4\n5\n6\nQ\n")
assert menu.lower().count("unsupported") >= 5
assert all(f"{key}. " in menu for key in "123456Q")
assert "752.67 W" in run(keys="1\nq\n", mode="cap")
assert "Q. Quit" in run()
with tempfile.TemporaryDirectory() as tmp:
    out = Path(tmp)/"firmware.bin"
    info = run("build-offline", stock, out, code=1)
    assert "34C6676B" in info and "unsupported" in info.lower() and not out.exists()
    out.write_bytes(b"original")
    run("build-offline", "--static-6w", stock, out, code=1)
    assert out.read_bytes() == b"original"
    run("build-offline", out, stock, code=1)
    link = Path(tmp)/"link"
    link.symlink_to(stock)
    assert "34C6676B" not in run("build-offline", link, out, code=1)
    for path in ("/dev/null", "/sys/kernel/uevent_seqnum", "/proc/self/status"):
        assert "regular VBIOS" in run("build-offline", path, out, code=1)
    fifo = Path(tmp)/"pipe"
    os.mkfifo(fifo)
    run("build-offline", fifo, out, code=1)
print("PASS: command dispatch, menu, report, missing values, offline safety")
