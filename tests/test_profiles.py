"""Offline companion tests. No hardware or live profiles."""
import fcntl
import os
import resource
import signal
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

binary = Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    state, source = root / 'state', root / 'input'
    source.mkdir()
    cfg = source / 'VEN_10DE&DEV_2560.cfg'
    data = struct.pack('<III', 0x20000, 5, 0)
    for i, mv in enumerate([700, 800, 825, 850, 900]):
        data += struct.pack('<fff', mv, 1000 + i * 100, 0)
    data = data.ljust(3224, b'\0')
    stock = (b'[Profile1]\r\nFormat=2\r\nCoreClkBoost=0\r\nVFCurve=' +
             data.hex().encode() + b'\r\nMemClkBoost=0\r\n[Profile5]\r\nFormat=2\r\n')

    def run(*args, ok=True, menu=None):
        result = subprocess.run([binary, *args], input=menu, text=True, capture_output=True,
                                timeout=5, env=dict(os.environ, XDG_STATE_HOME=str(state)))
        assert result.returncode == (0 if ok else 1), (args, result)
        return result.stdout

    def cmd(action, *args, ok=True):
        return run(action, '--profiles-dir', source, *args, ok=ok)

    run('inspect', ok=False)
    cmd('inspect', ok=False)
    assert 'Custom Slot' in run(menu='Q\n')
    for bad in [b'garbage', stock + b'[Profile1]', stock.replace(b'00000200', b'GG000200', 1),
                stock.replace(b'05000000', b'01010000', 1),
                stock.replace(b'00002f44', b'0000c07f', 1), stock + b'\0']:
        cfg.write_bytes(bad)
        cmd('inspect', ok=False)
    for extra in [b'coreclkboost=100000', b'MEMCLKBOOST=', b'vfcurve=', b'VFCurve=']:
        cfg.write_bytes(stock.replace(b'[Profile5]', extra + b'\r\n[Profile5]'))
        cmd('build', ok=False)
    cfg.write_bytes(stock.replace(data.hex().encode(), data[:72].hex().encode()))
    cmd('inspect', ok=False)
    cfg.write_bytes(stock + b''.join(f'[Extra{i}]\n'.encode() for i in range(14)))
    cmd('build', '--slot', '4', ok=False)
    for fixture in Path('evidence/runs').glob('afterburner-*.cfg'):
        cfg.write_bytes(fixture.read_bytes())
        assert 'Curve=OK' in cmd('inspect')
    cfg.write_bytes(stock)
    assert 'Curve=OK (5 pts)' in cmd('inspect')
    assert 'Profile1' in run(menu=f'1\n{source}\nQ\n')
    for flag, value in [('--slot', '1'), ('--slot', '6'), ('--slot', '2x'), ('--mv', 'nan'),
                        ('--mhz', 'inf'), ('--mv', '777'), ('--thermal-comp', '-inf'),
                        ('--mem-mhz', '1001'), ('--mhz', '2201')]:
        cmd('build', flag, value, ok=False)
    other = source / 'VEN_10DE&OTHER.cfg'
    other.write_bytes(stock)
    cmd('build', ok=False)
    other.unlink()
    other = root / 'link'
    other.symlink_to(source)
    run('build', '--profiles-dir', other, ok=False)
    other.unlink()
    os.link(cfg, other)
    cmd('build', ok=False)
    other.unlink()
    assert not state.exists()
    state_before = state
    state = source / 'nested'
    cmd('build', ok=False)
    assert not state.exists()
    state = state_before
    state.symlink_to(source)
    cmd('build', ok=False)
    state.unlink()
    cmd('restore', ok=False)
    cmd('build')
    out, = state.rglob(cfg.name)
    marker = out.parent / 'Profile5.cfg'
    backup = out.parent / 'original.bak'
    assert marker.read_bytes() == b'[Settings]\r\nProfileContents=1\r\n'
    assert backup.read_bytes() == cfg.read_bytes() == stock
    assert list(source.iterdir()) == [cfg]
    built = out.read_bytes()
    slot = built.split(b'[Profile5]')[1]
    assert b'MemClkBoost=300000\r\n' in slot
    vf = bytes.fromhex(slot.split(b'VFCurve=')[1].splitlines()[0].decode())
    assert struct.unpack_from('<fff', vf, 12 + 3 * 12) == (850., 1300., 522.)
    # Failure to acquire the transaction lock cannot publish an update.
    lock = os.open(state / 'ab-clean-curve', os.O_DIRECTORY)
    try:
        fcntl.flock(lock, fcntl.LOCK_EX)
        cmd('restore', ok=False)
    finally:
        os.close(lock)
    assert out.read_bytes() == built and marker.exists()

    # The backup fits but an updated, larger configuration cannot be staged.
    def limit_output():
        signal.signal(signal.SIGXFSZ, signal.SIG_IGN)
        resource.setrlimit(resource.RLIMIT_FSIZE, (len(stock), len(stock)))

    failure = subprocess.run([binary, 'build', '--profiles-dir', source, '--mem-mhz', '400'],
                             capture_output=True, timeout=5, preexec_fn=limit_output,
                             env=dict(os.environ, XDG_STATE_HOME=str(state)))
    assert failure.returncode == 1 and out.read_bytes() == built
    assert marker.exists() and not list(state.rglob('.pending-*'))
    unexpected = marker.parent / 'notes'
    unexpected.write_text('keep')
    cmd('restore', ok=False)
    assert unexpected.read_text() == 'keep'
    unexpected.unlink()
    out.write_bytes(stock)
    cmd('restore', ok=False)
    out.write_bytes(built)
    backup.write_bytes(b'bad')
    cmd('restore', ok=False)
    assert out.read_bytes() == built and marker.exists()
    backup.write_bytes(stock)
    marker.unlink()
    marker.symlink_to(cfg)
    cmd('restore', ok=False)
    marker.unlink()
    marker.write_bytes(b'[Settings]\r\nProfileContents=1\r\n')
    cfg.write_bytes(stock + b'\r\n')
    cmd('restore', ok=False)
    cfg.write_bytes(stock)
    cmd('restore')
    assert out.read_bytes() == stock and not marker.exists()
    cmd('restore', ok=False)
    cmd('build', '--mem-mhz', '1000')
    assert b'MemClkBoost=1000000' in out.read_bytes()
    cmd('build', '--slot', '2', '--mhz', '1200', '--mem-mhz', '0')
    assert cfg.read_bytes() == stock
    assert 'offline copy' in run(menu=f'2\n{source}\nQ\n')
    assert 'offline copy' in run(menu=f'4\n3\n850\n1850\n300\n{source}\nQ\n')
    assert cfg.read_bytes() == stock
    tail = b'[Profile3]\nMemClkBoost=0'
    os.environ["MALLOC_PERTURB_"] = "204"  # Uninitialized bytes would look like digits.
    cfg.write_bytes(stock + tail)
    cmd('build')
    assert any(p.read_bytes().endswith(tail) for p in state.rglob(cfg.name))
print('PASS offline profile parsing, curve arithmetic, CLI, isolation, backup and recovery')
