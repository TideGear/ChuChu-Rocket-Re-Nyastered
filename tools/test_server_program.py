#!/usr/bin/env python3
"""Runs ccr-server on this computer only and checks its commands, and that bans outlast it. usage: test_server_program.py <ccr-server>"""
import pathlib
import subprocess
import sys
import tempfile

BAN = '7\t00000000000000ab\t-\t1000\t0\tMouse 3\tbeing rude\n'
server = str(pathlib.Path(sys.argv[1]).resolve())


with tempfile.TemporaryDirectory() as t:
    data = pathlib.Path(t) / 'data'
    data.mkdir()
    (data / 'bans.txt').write_text(BAN + 'nonsense\n')
    p = subprocess.Popen([server, '--local-only', '--port', '29784', '--data', str(data), '--run-seconds', '20'], stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, text=True)
    lines = [p.stdout.readline(), p.stdout.readline()]
    assert any('is open on UDP port 29784' in x for x in lines), lines
    assert any('1 lines of bans.txt make no sense' in x for x in lines) and 'nonsense' in (data / 'bans-unread.txt').read_text(), lines

    def tell(what):
        r = subprocess.run([server, '--data', str(data), '--tell', what], capture_output=True, text=True, timeout=30)
        assert r.returncode == 0, r.stdout
        return r.stdout
    assert 'Mouse 3  for good  (being rude)' in tell('bans')
    assert 'Nobody has been here' in tell('players') and 'No rooms' in tell('rooms') and 'No reports' in tell('reports')
    assert 'kick NUMBER' in tell('help')
    p.terminate()
    p.wait(10)
    p.stdout.close()

    p = subprocess.Popen([server, '--local-only', '--port', '29784', '--data', str(data)], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
    p.stdin.write('bans\nunban 7\nbans\n')
    p.stdin.flush()
    seen = []
    while not any('Nobody is banned' in x for x in seen):
        x = p.stdout.readline()
        assert x, seen
        seen.append(x)
    assert any('being rude' in x for x in seen) and any('Unbanned Mouse 3' in x for x in seen), seen
    p.stdin.write('quit\n')
    p.stdin.flush()
    assert p.wait(10) == 0
    p.stdout.close()
    p.stdin.close()
    assert (data / 'bans.txt').read_text() == ''
    r = subprocess.run([server, '--data', str(data), '--tell', 'bans'], capture_output=True, text=True, timeout=30)
    assert r.returncode == 1 and 'no server answers' in r.stdout and not (data / 'command.txt').exists(), r.stdout
    assert subprocess.run([server, '--words', str(data / 'missing.txt')], capture_output=True, timeout=30).returncode == 1
print('ccr-server: commands and bans as they should be')
