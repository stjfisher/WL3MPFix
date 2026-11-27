"""Build-time scan of GameAssembly.dll against combat_phase_camera's caller table (mod/test/combat_phase_camera_sites.c,
printed by test_combat_phase_camera_sites.exe --json), so a camera move nobody classified fails the build.

- Every call or jump into one of the camera's movers (a byte scan, each hit confirmed by a linear sweep of its .pdata
  function) is a table row with that kind, target and caller, and every row is still in the binary.
- Each mover and each hooked entry carries its own name at its RVA and no other method's (no folded code), and appears
  once as an 8-byte pointer (its method-pointer slot). A mover's name carries the parameter types of its signature
  there (pe_scan.label), so the table names the overload the binary has. An invoked method need only be at its RVA:
  invoking its MethodInfo runs that code for that call alone, so it may share it (CameraManager.FreeLook is also
  StopSnapping), and a hooked entry's own-code check keeps it off a hooked method's code.
- No mover has a metadata usage: IL2CPP builds a delegate to a method from its usage slot (dump/script.json,
  ScriptMetadataMethod), so a mover without one is reached only by the direct calls the rows list. A reflective call
  needs no slot, so this doesn't exclude one.
Method names come from re/allmethods.tsv beside the DLL, and the metadata usages from dump/script.json beside re/ (the RE
data set, re/README.md).

usage: <capstone python> verify_camera_sites.py <GameAssembly.dll> [--list | --self-test]
--list prints the calls found in the table's row form, for regenerating it after a game update.
--self-test runs the check on the table as it is (it must pass) and with each fabricated change it must fail with the
failure that names it: a row left out, a row the binary hasn't, a row naming another caller, a metadata usage for a
gated mover, a mover named with another overload, another method's name at a mover's address and at a hooked entry's
address, and an invoked method's RVA off its code; another method's name at an invoked method's address must pass.
"""
import json, os, pathlib, subprocess, sys
from pe_scan import Image, branches, containing, method_labels, method_names

root = pathlib.Path(__file__).resolve().parents[1]
bindir = pathlib.Path(os.environ.get('WL3_BIN') or root / 'bin')


def method_of(name):
    """A table name's method, without its overload."""
    return name.split('(')[0]


def failures(image, table, hits, names, labels, starts, usages):
    """The tables against the binary: (failure lines, row counts by class)."""
    lines, counts = [], {}
    targets = {t['rva']: t['name'] for t in table['targets']}
    rows = {r['rva']: r for r in table['rows']}
    for site, kind, dest in sorted(hits):
        row, caller = rows.pop(site, None), containing(names, starts, site)
        if row is None:
            lines.append('unclassified %s to %s at RVA 0x%X in %s' % (kind, targets[dest], site, caller))
        elif (row['kind'], row['target'], row['caller']) != (kind, targets[dest], caller):
            lines.append('RVA 0x%X is a %s to %s in %s; the table says a %s to %s in %s' % (site, kind, targets[dest], caller, row['kind'], row['target'],
                                                                                           row['caller']))
        else:
            counts[row['class']] = counts.get(row['class'], 0) + 1
    for site, row in sorted(rows.items()):
        lines.append('table row RVA 0x%X (a %s to %s) not found in the binary' % (site, row['kind'], row['target']))
    gated = {r['target'] for r in table['rows'] if r['gated']}
    own = [(t['name'], t['rva'], True, True) for t in table['targets']] + [(e['method'], e['rva'], False, e['class'] != 'invoked')
                                                                           for e in table['entries']]
    for name, a, typed, own_code in own:
        method, here = method_of(name), names.get(a, set())
        signature = labels.get(a, {}).get(method)
        if signature is None:
            lines.append('%s is not at RVA 0x%X' % (name, a))
        elif typed and signature != name:
            lines.append('%s is not at RVA 0x%X: its signature there is %s' % (name, a, signature))
        if not own_code:
            continue
        aliases = sorted(n for n in here if n != method)
        if aliases:
            lines.append('%s (RVA 0x%X) shares its code with %s' % (name, a, ', '.join(aliases)))
        count = image.pointers(a)
        if count != 1:
            lines.append('%s (RVA 0x%X) appears %d times as an 8-byte pointer' % (name, a, count))
    for t in table['targets']:
        if usages.get(t['rva']):
            lines.append('%s%s has %d metadata usages: a delegate can reach it past the table' % (
                t['name'], ' (gated)' if t['name'] in gated else '', len(usages[t['rva']])))
    return lines, counts


def self_test(image, table, hits, names, labels, starts, usages):
    rows = table['rows']
    gated = next(r for r in rows if r['gated'])
    first = rows[0]
    target = next(t for t in table['targets'] if t['name'] == gated['target'])
    entry = next(e for e in table['entries'] if e['class'] == 'hooked')
    invoked = next(e for e in table['entries'] if e['class'] == 'invoked')

    def with_rows(new):
        return dict(table, rows=new)

    def renamed(old, new):
        return dict(table, targets=[dict(t, name=new) if t['name'] == old else t for t in table['targets']],
                    rows=[dict(r, target=new) if r['target'] == old else r for r in rows])

    def aliased(rva):
        # sorts after every real name, so the rows' callers keep their names
        n = dict(names)
        n[rva] = set(names.get(rva, ())) | {'zz.Fabricated$$Alias'}
        return n

    cases = [('the table as it is', table, names, usages, None),
             ('a row left out', with_rows(rows[1:]), names, usages, 'unclassified'),
             ('a row the binary hasn\'t', with_rows(rows + [dict(first, rva=first['rva'] + 1)]), names, usages, 'not found in the binary'),
             ('a row naming another caller', with_rows([dict(first, caller='Fabricated$$Caller')] + rows[1:]), names, usages, 'the table says'),
             ('a metadata usage for the gated %s' % target['name'], table, names, {**usages, target['rva']: [1]}, 'metadata usages'),
             ('%s named with another overload' % target['name'], renamed(target['name'], method_of(target['name']) + '(Fabricated)'), names,
              usages, 'its signature there'),
             ('another method\'s name at %s' % target['name'], table, aliased(target['rva']), usages, 'shares its code'),
             ('another method\'s name at the hooked %s' % entry['method'], table, aliased(entry['rva']), usages, 'shares its code'),
             ('another method\'s name at the invoked %s' % invoked['method'], table, aliased(invoked['rva']), usages, None),
             ('the invoked %s moved off its code' % invoked['method'],
              dict(table, entries=[dict(e, rva=e['rva'] + 1) if e is invoked else e for e in table['entries']]), names, usages, 'is not at RVA')]
    bad = []
    for what, case_table, case_names, case_usages, expected in cases:
        lines = failures(image, case_table, hits, case_names, labels, starts, case_usages)[0]
        if expected is None and lines:
            bad.append('%s fails: %s' % (what, lines[0]))
        if expected is not None and not any(expected in line for line in lines):
            bad.append('%s fails as %s, not with "%s"' % (what, lines or 'nothing', expected))
        if expected is not None and any(expected not in line for line in lines):
            bad.append('%s also fails otherwise: %s' % (what, next(line for line in lines if expected not in line)))
    for line in bad:
        print('FAIL camera sites self-test: ' + line)
    if not bad:
        print('PASS camera sites self-test: the check passes %s and fails %s' % (
            '; '.join(c[0] for c in cases if c[4] is None), '; '.join(c[0] for c in cases if c[4] is not None)))
    return 1 if bad else 0


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    dll = pathlib.Path(sys.argv[1])
    methods_path = dll.parent / 'allmethods.tsv'
    script_path = dll.parent.parent / 'dump' / 'script.json'
    for path in (methods_path, script_path):
        if not path.exists():
            print('FAIL camera sites: %s is missing (it is part of the RE data set, re/README.md)' % path)
            return 1
    image = Image(dll.read_bytes())
    table = json.loads(subprocess.check_output([str(bindir / 'test_combat_phase_camera_sites.exe'), '--json'], text=True))
    names, starts = method_names(methods_path)
    labels = method_labels(methods_path)
    script = json.loads(script_path.read_text(encoding='utf-8'))
    usages = {}
    for u in script['ScriptMetadataMethod']:
        usages.setdefault(u['MethodAddress'], []).append(u['Address'])
    targets = {t['rva']: t['name'] for t in table['targets']}
    hits = branches(image, targets)
    if '--list' in sys.argv:
        for site, kind, dest in sorted(hits):
            print('    {0x%X, %s, "%s", "%s", ?},' % (site, 'JMP' if kind == 'jmp' else 'CALL', targets[dest], containing(names, starts, site)))
        return 0
    if '--self-test' in sys.argv:
        return self_test(image, table, hits, names, labels, starts, usages)
    lines, counts = failures(image, table, hits, names, labels, starts, usages)
    for line in lines:
        print('FAIL camera sites: ' + line)
    invoked = sum(1 for e in table['entries'] if e['class'] == 'invoked')
    print('%s camera sites: %d calls and jumps into the %d camera movers classified (%s), %d of them gated; the movers and the %d '
          'hooked methods each their own function and the %d invoked ones at their RVAs, the movers named with their overloads and '
          'with no metadata usage' % ('FAIL' if lines else 'PASS', len(hits), len(targets), ', '.join('%s %d' % kv for kv in sorted(counts.items())),
                                      sum(1 for r in table['rows'] if r['gated']), len(table['entries']) - invoked, invoked))
    return 1 if lines else 0


sys.exit(main())
