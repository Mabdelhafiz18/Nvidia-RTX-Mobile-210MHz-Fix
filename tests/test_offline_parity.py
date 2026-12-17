"""Mirror Windows build.ps1 Test 1a/1b against the production Linux binary."""
import hashlib
from pathlib import Path
import subprocess
import sys
import tempfile

binary = Path(sys.argv[1]).resolve()
stock = Path("evidence/runs/nvapi-running-vbios-20261109.bin").resolve()

EXPECTED_LEN = 516608
EXPECTED_V2 = "E9D259D4A047649CDE378DAB26723959CCFF398660406159B31BCEABEB7B6D9F"
EXPECTED_V1 = "8BCEBB313011F95CF879751BF11685E58495CE02C2A7D3F946CD60B5C4754153"

assert stock.is_file(), f"Missing reference stock ROM: {stock}"

with tempfile.TemporaryDirectory() as tmp:
    tmp_p = Path(tmp)

    out_v2 = tmp_p / "reloc-v2.bin"
    p2 = subprocess.run([binary, "build-offline", stock, out_v2],
                        capture_output=True, text=True, timeout=10)
    assert p2.returncode == 0, (p2.stdout, p2.stderr)
    data_v2 = out_v2.read_bytes()
    hash_v2 = hashlib.sha256(data_v2).hexdigest().upper()
    assert len(data_v2) == EXPECTED_LEN and hash_v2 == EXPECTED_V2, (len(data_v2), hash_v2)
    assert "GSP/vix-loader check: PASS" in p2.stdout

    out_v1 = tmp_p / "reloc-v1.bin"
    p1 = subprocess.run([binary, "build-offline", "--static-6w", stock, out_v1],
                        capture_output=True, text=True, timeout=10)
    assert p1.returncode == 0, (p1.stdout, p1.stderr)
    data_v1 = out_v1.read_bytes()
    hash_v1 = hashlib.sha256(data_v1).hexdigest().upper()
    assert len(data_v1) == EXPECTED_LEN and hash_v1 == EXPECTED_V1, (len(data_v1), hash_v1)
    assert "GSP/vix-loader check: PASS" in p1.stdout

print(f"PASS: production build-offline matches Windows v2 ({hash_v2}) and v1 ({hash_v1}) byte-for-byte")
