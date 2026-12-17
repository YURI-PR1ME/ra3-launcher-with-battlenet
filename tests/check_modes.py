"""CrossOver log checks for RA3 1.12. Only read the loader lines for the game PID."""
import argparse
import re
from pathlib import Path

LOADED = re.compile(rb':([0-9a-f]+):[0-9a-f]+:trace:loaddll:build_module Loaded L"([^"]+)".*?: (native|builtin)', re.I)

def verify(path, corona, bnet):
    modules = {}
    games = set()
    with path.open('rb') as src:
        for line in src:
            if b'loaddll:build_module' not in line:
                continue
            match = LOADED.search(line)
            if not match:
                continue
            pid, module, kind = match.groups()
            name = module.lower().split(b'\\')[-1]
            if name == b'ra3_1.12.game':
                games.add(pid)
            modules.setdefault(pid, {}).setdefault(name,set()).add(kind)
    if len(games) != 1:
        raise RuntimeError(f'{path.name}: expected one RA3 1.12 process, found {len(games)}')
    pid=next(iter(games))
    found=modules[pid]
    def want(name, kind):
        expected = set() if kind is None else {kind.encode('ascii')}
        actual = found.get(name.encode('ascii'), set())
        if actual!=expected:
            raise RuntimeError(f'{path.name} {name}: got {actual}, expected {expected}')
    want('msvcr80.dll','native')
    want('winmm.dll','native' if bnet and not corona else 'builtin')
    for name in ('ra3luabridge.dll','enhancercorona.dll','lyi.dll'):
        want(name,'native' if corona else None)
    want('ra3_bn_wine_helper.dll','native' if corona and bnet else None)
    want('nativedll.dll','native' if bnet else None)
    print(f'{path.name}  PID {int(pid,16)}  {"Corona" if corona else "Vanilla"}  BattleNet={bnet}  OK')

if __name__ == '__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('log',type=Path)
    parser.add_argument('--corona',action='store_true')
    parser.add_argument('--bnet',action='store_true')
    args=parser.parse_args()
    verify(args.log,args.corona,args.bnet)
