"""Exercise production command handling without discovering or waking real GPUs."""
import hashlib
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
    info = run("build-offline", stock, out, code=0)
    assert "34C6676B" in info and "GSP/vix-loader check: PASS" in info and out.exists()
    assert out.stat().st_size == 516608
    assert hashlib.sha256(out.read_bytes()).hexdigest().upper() == (
        "E9D259D4A047649CDE378DAB26723959CCFF398660406159B31BCEABEB7B6D9F"
    )
    # Re-patching an already patched image fails and preserves existing output.
    out2 = Path(tmp)/"firmware2.bin"
    out2.write_bytes(b"keep-me")
    run("build-offline", out, out2, code=1)
    assert out2.read_bytes() == b"keep-me"
    # Static-6W mode matches upstream v1 golden hash.
    out_v1 = Path(tmp)/"firmware-v1.bin"
    info_v1 = run("build-offline", "--static-6w", stock, out_v1, code=0)
    assert "Static-6W" in info_v1 and out_v1.stat().st_size == 516608
    assert hashlib.sha256(out_v1.read_bytes()).hexdigest().upper() == (
        "8BCEBB313011F95CF879751BF11685E58495CE02C2A7D3F946CD60B5C4754153"
    )
    # Custom weights succeed and produce distinct valid output.
    out_custom = Path(tmp)/"firmware-custom.bin"
    run("build-offline", "--msvdd-weight", "100", "--nvvdd-weight", "140", stock, out_custom, code=0)
    assert out_custom.stat().st_size == 516608
    assert out_custom.read_bytes() != out.read_bytes()
    # Refuse in-place overwrite (same input and output).
    copy_in = Path(tmp)/"stock-copy.bin"
    copy_in.write_bytes(stock.read_bytes())
    run("build-offline", copy_in, copy_in, code=1)
    assert copy_in.read_bytes() == stock.read_bytes()
    # Refuse symlink input, symlink output, malformed input, special files and FIFO.
    out2.write_bytes(b"original")
    run("build-offline", out2, out, code=1)
    link = Path(tmp)/"link"
    link.symlink_to(stock)
    assert "34C6676B" not in run("build-offline", link, out2, code=1)
    assert out2.read_bytes() == b"original"
    out_link = Path(tmp)/"out-link"
    out_link.symlink_to(out2)
    run("build-offline", stock, out_link, code=1)
    assert out2.read_bytes() == b"original"
    for path in ("/dev/null", "/sys/kernel/uevent_seqnum", "/proc/self/status"):
        assert "regular VBIOS" in run("build-offline", path, out2, code=1)
    fifo = Path(tmp)/"pipe"
    os.mkfifo(fifo)
    run("build-offline", fifo, out2, code=1)
    assert out2.read_bytes() == b"original"
print("PASS: command dispatch, menu, report, missing values, offline build and safety")
