"""Build-time scan of GameAssembly.dll against combat_queue's site tables (mod/src/features/combat_queue_sites.c, printed
by test_combat_queue_sites.exe --json), so a path into a command that nobody classified fails the build.

- Every call or jump into a LocalPlayerPartyInput CallCmd*, Cmd* or InvokeCmdCmd* method (a byte scan, each hit confirmed
  by a linear sweep of its .pdata function, or from its method's start in a leaf that has no .pdata entry, such as a
  method that only tail-jumps) is a table row: a CallCmd* site has the row's kind, target and caller; a Cmd*
  body is reached only from its CallCmd*/InvokeCmdCmd* doors or a listed exception; nothing calls an InvokeCmdCmd* entry.
  A body folded with other classes' methods (the empty stub that dozens of methods share) is skipped and counted.
- Every InvokeCmdCmd* method is an entry row at the same RVA, and each hooked entry's NetworkReader calls, in order, are
  its row's reads (the decoders follow those).
- NetworkBehaviour.SendCommandInternal is called once from each CallCmd* method and otherwise only from the listed other
  senders, so no CallCmd* body was inlined into a caller the row scan can't see.
- Each hooked method's address appears exactly once as an 8-byte pointer in the image (its method-pointer slot), so no
  other method was folded onto it.
- Every call or jump into a gate (combat_queue's hooked or patched methods beside the command doors, and the methods
  whose callers decide which of a gate's callers is which) is a row of that gate with its kind and caller, and each
  hooked or patched gate is its own function (one 8-byte pointer, no other method's name at its address); a gate whose
  calls are patched rather than its entry hooked has no metadata usage either, so no delegate goes around the patches.
- IL2CPP builds a delegate to a method from the method's metadata usage slot (dump/script.json, ScriptMetadataMethod),
  one slot per method however many functions build one. No hooked CallCmd* or AddAction has a slot, and each hooked
  InvokeCmdCmd* has exactly one, which only LocalPlayerPartyInput's static constructor (UNET's command registration)
  loads: every RIP-relative operand in the code that addresses it, each confirmed by a linear sweep of its .pdata
  function, is in that function. A reflective call needs no slot, so this doesn't exclude one; it reaches the hooked
  function's entry detour like any other call (a CallCmd*'s as an unclassified caller, which passes with a line).
Method names come from re/allmethods.tsv beside the DLL, and the metadata usages from dump/script.json beside re/ (the RE
data set, re/README.md).

usage: <capstone python> verify_command_sites.py <GameAssembly.dll> [--list | --self-test]
--list prints the CallCmd* sites found, in the table's row form, for regenerating it after a game update.
--self-test runs the metadata-usage check on the dump as it is (it must pass) and three more times with a fabricated
change it must fail, each with the failure that names the change: a usage for a hooked CallCmd*; a hooked
InvokeCmdCmd*'s usage moved to the slot of a method other functions build delegates to (FOREIGN_USAGE), which must
have loads outside the static constructor; and that entry's own slot also loaded where FOREIGN_USAGE's is, which must
fail on those loads alone. It runs the gate check the same way: on the tables as they are, then with a row left out,
a row the binary hasn't, a row naming another caller, a usage for the patched gate, and another method's name at a
hooked gate's address.
"""
import bisect, json, os, pathlib, re, struct, subprocess, sys
import capstone

BASE = 0x180000000
root = pathlib.Path(__file__).resolve().parents[1]
bindir = pathlib.Path(os.environ.get('WL3_BIN') or root / 'bin')
md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
LPPI = 'LocalPlayerPartyInput$$'
# A ModRM byte with mod 00 and r/m 101 (RIP-relative), and the disp32 after it.
RIP_OPERAND = re.compile(rb'[\x05\x0d\x15\x1d\x25\x2d\x35\x3d](?=(....))', re.S)
RIP_TEXT = re.compile(r'\[rip ([+-]) (0x[0-9a-f]+)\]')
FOREIGN_USAGE = 'Method$System.Action.Invoke()'


class Image:
    def __init__(self, data):
        self.data = data
        pe = struct.unpack_from('<I', data, 0x3C)[0]
        count = struct.unpack_from('<H', data, pe + 6)[0]
        optional = struct.unpack_from('<H', data, pe + 20)[0]
        opt = pe + 24
        self.sections, at = [], opt + optional
        for _ in range(count):
            name = data[at:at + 8].rstrip(b'\0').decode()
            vsize, va, rawsize, rawptr = struct.unpack_from('<IIII', data, at + 8)
            self.sections.append((name, va, vsize, rawptr, rawsize))
            at += 40
        exc_rva, exc_size = struct.unpack_from('<II', data, opt + 112 + 3 * 8)
        o = self.offset(exc_rva)
        self.functions = sorted(struct.unpack_from('<II', data, o + i * 12) for i in range(exc_size // 12))
        self.begins = [f[0] for f in self.functions]
        self.swept = {}

    def offset(self, rva):
        for name, va, vsize, rawptr, rawsize in self.sections:
            if va <= rva < va + min(vsize, rawsize):
                return rawptr + rva - va
        return None

    def code(self):
        for name, va, vsize, rawptr, rawsize in self.sections:
            if name in ('.text', 'il2cpp'):
                yield va, self.data[rawptr:rawptr + min(vsize, rawsize)]

    def function_of(self, rva):
        i = bisect.bisect_right(self.begins, rva) - 1
        return self.functions[i] if i >= 0 and self.functions[i][0] <= rva < self.functions[i][1] else None

    def sweep(self, f):
        """The instructions a linear sweep of .pdata function f decodes: (RVA, size, mnemonic, operand text)."""
        if f not in self.swept:
            o = self.offset(f[0])
            self.swept[f] = [(ins.address - BASE, ins.size, ins.mnemonic, ins.op_str) for ins in md.disasm(self.data[o:o + (f[1] - f[0])], BASE + f[0])]
        return self.swept[f]

    def confirmed(self, site):
        """The call or jmp instruction a linear sweep of the site's .pdata function decodes at site, or None."""
        f = self.function_of(site)
        for a, size, mnemonic, op_str in self.sweep(f) if f else ():
            if a > site:
                return None
            if a == site:
                if mnemonic in ('call', 'jmp') and op_str.startswith('0x'):
                    return mnemonic, int(op_str, 16) - BASE
                return None
        return None

    def confirmed_leaf(self, site, start):
        """For a site in no .pdata function (a leaf that only tail-jumps): the call or jmp a linear sweep from the method
        start at or before it decodes at site, or None."""
        o = self.offset(start)
        if o is None or start > site or site - start > 0x1000:
            return None
        for ins in md.disasm(self.data[o:o + (site - start) + 5], BASE + start):
            a = ins.address - BASE
            if a > site:
                return None
            if a == site:
                return (ins.mnemonic, int(ins.op_str, 16) - BASE) if ins.mnemonic in ('call', 'jmp') and ins.op_str.startswith('0x') else None
        return None

    def addressing(self, at, slot):
        """The RVA of the instruction a linear sweep of at's .pdata function decodes over the byte at, if a RIP-relative
        operand of it addresses slot; else None."""
        f = self.function_of(at)
        for a, size, mnemonic, op_str in self.sweep(f) if f else ():
            if a > at:
                return None
            if a + size > at:
                m = RIP_TEXT.search(op_str)
                return a if m and a + size + (int(m.group(2), 16) if m.group(1) == '+' else -int(m.group(2), 16)) == slot else None
        return None


def branches(image, targets, starts=None):
    """Every confirmed rel32 call or jump into a target RVA: (site, kind, target RVA). With starts (the methods' sorted
    start RVAs), a site in no .pdata function is confirmed by a sweep from the method start before it."""
    found = []
    for va, raw in image.code():
        for m in re.finditer(rb'(?=([\xe8\xe9])(....))', raw, re.S):
            dest = va + m.start() + 5 + struct.unpack('<i', m.group(2))[0]
            if dest in targets:
                site = va + m.start()
                hit = image.confirmed(site)
                if hit is None and starts and image.function_of(site) is None:
                    i = bisect.bisect_right(starts, site) - 1
                    hit = image.confirmed_leaf(site, starts[i]) if i >= 0 else None
                if hit and hit[1] == dest:
                    found.append((site, hit[0], dest))
    return found


def rip_references(image, slots):
    """Every RIP-relative operand in the code that addresses one of the slots, each confirmed by a linear sweep of its
    .pdata function: {slot: {instruction RVA}}. An immediate of 1, 2 or 4 bytes may follow the displacement."""
    found = {}
    for va, raw in image.code():
        for m in RIP_OPERAND.finditer(raw):
            modrm = va + m.start()
            near = modrm + 5 + struct.unpack('<i', m.group(1))[0]
            for imm in (0, 1, 2, 4):
                if near + imm in slots:
                    ins = image.addressing(modrm, near + imm)
                    if ins is not None:
                        found.setdefault(near + imm, set()).add(ins)
    return found


def usages_by_method(records):
    usages = {}
    for u in records:
        usages.setdefault(u['MethodAddress'], []).append(u['Address'])
    return usages


def usage_failures(pointers, usages, refs, cctor):
    """pointers: each hooked method's (name, RVA); usages: the slot RVAs by method RVA; refs: rip_references over the
    slots; cctor: LocalPlayerPartyInput$$.cctor's .pdata function. Each failure is (kind, hooked method, line), kind
    'usage' (a slot a delegate can be built from), 'cctor' (not loaded by the static constructor) or 'elsewhere'."""
    failed = []
    for name, a in pointers:
        slots = usages.get(a, [])
        if '$$InvokeCmdCmd' not in name:
            if slots:
                failed.append(('usage', name, 'hooked %s has %d metadata usages: a delegate can reach it' % (name, len(slots))))
            continue
        if len(slots) != 1:
            failed.append(('usage', name, 'hooked %s has %d metadata usages; UNET\'s registration is the one expected' % (name, len(slots))))
            continue
        loads = sorted(refs.get(slots[0], ()))
        if not any(cctor[0] <= site < cctor[1] for site in loads):
            failed.append(('cctor', name, 'hooked %s\'s metadata usage isn\'t loaded by LocalPlayerPartyInput$$.cctor' % name))
        for site in loads:
            if not cctor[0] <= site < cctor[1]:
                failed.append(('elsewhere', name, 'hooked %s\'s metadata usage is also loaded at RVA 0x%X: a delegate built there can reach it' % (name, site)))
    return failed


KIND_TEXT = {'usage': 'a usage', 'cctor': 'not loaded by the static constructor', 'elsewhere': 'loaded elsewhere'}


def gate_hits(image, gates, starts):
    """Every confirmed call or jump into a gate: {gate RVA: [(site, kind)]}."""
    hits = {}
    for site, kind, dest in branches(image, {g['rva'] for g in gates}, starts):
        hits.setdefault(dest, []).append((site, kind))
    return hits


def gate_failures(image, gates, hits, names, nearest, usages):
    """The gate tables against the binary: (failure lines, calls and jumps classified, hooked or patched methods)."""
    lines, sites = [], 0
    for gate in gates:
        a, method = gate['rva'], gate['method']
        if method not in names.get(a, ()):
            lines.append('gate %s is not at RVA 0x%X' % (method, a))
        rows_left = {r['rva']: r for r in gate['rows']}
        for site, kind in sorted(hits.get(a, [])):
            r, caller = rows_left.pop(site, None), nearest(site)
            sites += 1
            if r is None:
                lines.append('unclassified %s to the gate %s at RVA 0x%X in %s' % (kind, method, site, caller))
            elif (r['kind'], r['caller']) != (kind, caller):
                lines.append('RVA 0x%X is a %s to %s in %s; the gate table says a %s in %s' % (site, kind, method, caller, r['kind'], r['caller']))
        for site, r in sorted(rows_left.items()):
            lines.append('gate row RVA 0x%X (a %s to %s) not found in the binary' % (site, r['kind'], method))
    own = [(g['method'], g['rva']) for g in gates if g['kind'] in ('hooked', 'patched-calls')]
    for method, a in own:
        count = image.data.count(struct.pack('<Q', BASE + a))
        aliases = sorted(n for n in names.get(a, ()) if n != method)
        if method not in names.get(a, ()):
            lines.append('%s is not at RVA 0x%X' % (method, a))
        if count != 1:
            lines.append('%s (RVA 0x%X) appears %d times as an 8-byte pointer' % (method, a, count))
        if aliases:
            lines.append('%s (RVA 0x%X) shares its code with %s' % (method, a, ', '.join(aliases)))
    for gate in gates:
        if gate['kind'] == 'patched-calls' and usages.get(gate['rva']):
            lines.append('%s has %d metadata usages: a delegate can reach it past its patched calls' % (gate['method'], len(usages[gate['rva']])))
    return lines, sites, len(own)


def gate_self_test(image, table, names, nearest, starts, script):
    """The gate check passes the tables as they are and fails each fabricated change with the failure that names it: a
    row left out, a row the binary hasn't, a row naming another caller, a patched gate with a metadata usage, and a
    hooked gate whose address carries another method's name."""
    gates = table['gates']
    hits = gate_hits(image, gates, starts)
    usages = usages_by_method(script['ScriptMetadataMethod'])
    hooked = next(g for g in gates if g['kind'] == 'hooked' and len(g['rows']) > 1)
    patched = next(g for g in gates if g['kind'] == 'patched-calls')
    leaf = next((g for g in gates for r in g['rows'] if r['kind'] == 'jmp' and image.function_of(r['rva']) is None), None)

    def edited(gate, rows):
        return [dict(g, rows=rows) if g is gate else g for g in gates]

    first = hooked['rows'][0]
    aliased = dict(names)
    aliased[hooked['rva']] = set(names.get(hooked['rva'], ())) | {'Fabricated$$Alias'}
    cases = [('the gate tables as they are', gates, names, usages, None),
             ('a row of %s left out' % hooked['method'], edited(hooked, hooked['rows'][1:]), names, usages, 'unclassified'),
             ('a row of %s the binary hasn\'t' % hooked['method'], edited(hooked, hooked['rows'] + [dict(first, rva=first['rva'] + 1)]), names,
              usages, 'not found in the binary'),
             ('a row of %s naming another caller' % hooked['method'], edited(hooked, [dict(first, caller='Fabricated$$Caller')] + hooked['rows'][1:]),
              names, usages, 'the gate table says'),
             ('a metadata usage for %s' % patched['method'], gates, names, {**usages, patched['rva']: [1]}, 'metadata usages'),
             ('another method\'s name at %s' % hooked['method'], gates, aliased, usages, 'shares its code')]
    bad = []
    if leaf is None:
        bad.append('no gate row is a tail jump from a leaf with no .pdata entry, so the leaf sweep goes untested')
    for what, case_gates, case_names, case_usages, expected in cases:
        lines = gate_failures(image, case_gates, hits, case_names, nearest, case_usages)[0]
        if expected is None and lines:
            bad.append('%s fails: %s' % (what, lines[0]))
        if expected is not None and not any(expected in line for line in lines):
            bad.append('%s fails as %s, not with "%s"' % (what, lines or 'nothing', expected))
        if expected is not None and any(expected not in line for line in lines):
            bad.append('%s also fails otherwise: %s' % (what, next(line for line in lines if expected not in line)))
    for line in bad:
        print('FAIL command sites self-test: ' + line)
    if not bad:
        print('PASS command sites self-test: the gate check passes the tables as they are (a tail jump from a leaf among their rows) and '
              'fails %s' % '; '.join(c[0] for c in cases[1:]))
    return 1 if bad else 0


def self_test(image, pointers, script, cctor):
    records = script['ScriptMetadataMethod']
    methods = {m['Name']: m['Address'] for m in script['ScriptMethod']}
    foreign = [u['Address'] for u in records if u['Name'] == FOREIGN_USAGE]
    call = next(n for n, a in pointers if '$$CallCmd' in n)
    invoke = next(n for n, a in pointers if '$$InvokeCmdCmd' in n)
    if len(foreign) != 1 or call not in methods or invoke not in methods:
        print('FAIL command sites self-test: %s, %s or %s is missing from dump/script.json' % (FOREIGN_USAGE, call, invoke))
        return 1
    usages = usages_by_method(records)
    own = usages.get(methods[invoke], [])
    refs = rip_references(image, {s for name, a in pointers for s in usages.get(a, [])} | {foreign[0]})
    elsewhere = {site for site in refs.get(foreign[0], ()) if not cctor[0] <= site < cctor[1]}
    if len(own) != 1:
        print('FAIL command sites self-test: %s has %d metadata usages, not one' % (invoke, len(own)))
        return 1
    if not elsewhere:
        print('FAIL command sites self-test: no load of %s\'s slot outside the static constructor was found, so no case can '
              'load a hooked usage there' % FOREIGN_USAGE)
        return 1
    fabricated = {'Address': foreign[0], 'Name': 'Method$%s()' % call.replace('$$', '.'), 'MethodAddress': methods[call]}
    moved = [dict(u, Address=foreign[0]) if u['MethodAddress'] == methods[invoke] else u for u in records]
    also = dict(refs)
    also[own[0]] = set(refs.get(own[0], ())) | elsewhere
    cases = [('the dump as it is', records, refs, None, set()), ('a usage for %s' % call, records + [fabricated], refs, call, {'usage'}),
             ('%s\'s usage moved to %s\'s slot (%d loads elsewhere)' % (invoke, FOREIGN_USAGE, len(elsewhere)), moved, refs, invoke,
              {'cctor', 'elsewhere'}),
             ('%s\'s slot also loaded where %s\'s is' % (invoke, FOREIGN_USAGE), records, also, invoke, {'elsewhere'})]
    bad = []
    for what, recs, case_refs, culprit, kinds in cases:
        failures = usage_failures(pointers, usages_by_method(recs), case_refs, cctor)
        found = {kind for kind, name, line in failures if name == culprit}
        others = [line for kind, name, line in failures if name != culprit]
        if others:
            bad.append('%s fails: %s' % (what, others[0]))
        if found != kinds:
            bad.append('%s fails as %s, not as %s' % (what, sorted(found) or 'nothing', sorted(kinds)))
    for line in bad:
        print('FAIL command sites self-test: ' + line)
    if not bad:
        print('PASS command sites self-test: the metadata-usage check passes the dump as it is and fails %s' % '; '.join(
            '%s (%s)' % (c[0], ' and '.join(KIND_TEXT[k] for k in sorted(c[4]))) for c in cases[1:]))
    return 1 if bad else 0


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    dll = pathlib.Path(sys.argv[1])
    methods_path = dll.parent / 'allmethods.tsv'
    script_path = dll.parent.parent / 'dump' / 'script.json'
    for path in (methods_path, script_path):
        if not path.exists():
            print('FAIL command sites: %s is missing (it is part of the RE data set, re/README.md)' % path)
            return 1
    image = Image(dll.read_bytes())
    table = json.loads(subprocess.check_output([str(bindir / 'test_combat_queue_sites.exe'), '--json'], text=True))
    names = {}
    for line in methods_path.read_text(encoding='utf-8').splitlines():
        a, n, _ = line.split('\t', 2)
        names.setdefault(int(a, 16), set()).add(n)
    starts = sorted(names)

    def nearest(rva):
        i = bisect.bisect_right(starts, rva) - 1
        return sorted(names[starts[i]])[0] if i >= 0 else '?'

    by_name = {}
    for a, ns in names.items():
        for n in ns:
            by_name.setdefault(n, set()).add(a)
    failed = []
    fail = failed.append

    hooked = [e for e in table['entries'] if e['class'] in ('hold', 'move', 'change', 'taken', 'grant')]
    pointers = [(LPPI + 'InvokeCmdCmd' + e['name'], e['rva']) for e in hooked] + [(LPPI + c['name'], c['rva']) for c in table['hooked_calls']]
    pointers.append(('AIBehaviour$$AddAction', table['add_action']))
    script = json.loads(script_path.read_text(encoding='utf-8'))
    cctor_rva = sorted(by_name.get(LPPI + '.cctor', ()))
    cctor = image.function_of(cctor_rva[0]) if len(cctor_rva) == 1 else None
    if '--self-test' in sys.argv:
        if not cctor:
            print('FAIL command sites self-test: LocalPlayerPartyInput$$.cctor not found')
            return 1
        return self_test(image, pointers, script, cctor) | gate_self_test(image, table, names, nearest, starts, script)

    commands, folded = {}, 0
    for a, ns in names.items():
        own = sorted(n[len(LPPI):] for n in ns if n.startswith(LPPI) and re.match(r'(CallCmd|Cmd|InvokeCmdCmd)', n[len(LPPI):]))
        if not own:
            continue
        if any(not n.startswith(LPPI) for n in ns):
            if any(not o.startswith('Cmd') for o in own):
                fail('RVA 0x%X (%s) is shared with other classes\' methods' % (a, ', '.join(own)))
            folded += len(own)
            continue
        commands[a] = own[0]
    sites = branches(image, commands, starts)
    if '--list' in sys.argv:
        for site, kind, dest in sorted(sites):
            if commands[dest].startswith('CallCmd'):
                print('    {0x%X, %s, "%s", "%s", ?},' % (site, 'JMP' if kind == 'jmp' else 'CALL', commands[dest], nearest(site)))
        return 0

    rows = {r['rva']: r for r in table['rows']}
    exceptions = {(e['caller'], e['body']) for e in table['exceptions']}
    seen_exceptions, cmd_sites = set(), 0
    for site, kind, dest in sorted(sites):
        target, caller = commands[dest], nearest(site)
        if target.startswith('CallCmd'):
            row = rows.pop(site, None)
            if row is None:
                fail('unclassified %s to %s at RVA 0x%X in %s' % (kind, target, site, caller))
            elif (row['kind'], row['target'], row['caller']) != (kind, target, caller):
                fail('RVA 0x%X is a %s to %s in %s; the table says %s to %s in %s' % (site, kind, target, caller, row['kind'], row['target'], row['caller']))
        elif target.startswith('InvokeCmdCmd'):
            fail('%s at RVA 0x%X calls the command entry %s directly' % (caller, site, target))
        else:
            cmd_sites += 1
            if not caller.startswith((LPPI + 'CallCmd', LPPI + 'InvokeCmdCmd')):
                if (caller, target) in exceptions:
                    seen_exceptions.add((caller, target))
                else:
                    fail('%s at RVA 0x%X reaches the body %s outside its command doors' % (caller, site, target))
    for site, row in sorted(rows.items()):
        fail('table row RVA 0x%X (%s to %s) not found in the binary' % (site, row['kind'], row['target']))
    for e in sorted(exceptions - seen_exceptions):
        fail('listed exception %s -> %s not found in the binary' % e)

    entries = {e['name']: e for e in table['entries']}
    invokes = {o[len('InvokeCmdCmd'):]: a for a, o in commands.items() if o.startswith('InvokeCmdCmd')}
    for name, a in sorted(invokes.items()):
        e = entries.pop(name, None)
        if e is None:
            fail('InvokeCmdCmd%s at RVA 0x%X has no entry row' % (name, a))
        elif e['rva'] != a:
            fail('InvokeCmdCmd%s is at RVA 0x%X; the table says 0x%X' % (name, a, e['rva']))
    for name in sorted(entries):
        fail('entry row %s matches no InvokeCmdCmd* method' % name)
    readers = {a: sorted(ns)[0].split('$$')[-1] for a, ns in names.items()
               if any(n.startswith('UnityEngine.Networking.NetworkReader$$Read') or '$$_Read' in n for n in ns)}
    for e in hooked:
        a = e['rva']
        end = starts[bisect.bisect_right(starts, a)]
        o = image.offset(a)
        seq = []
        for ins in md.disasm(image.data[o:o + (end - a)], BASE + a):
            if ins.mnemonic in ('call', 'jmp') and ins.op_str.startswith('0x') and int(ins.op_str, 16) - BASE in readers:
                seq.append(readers[int(ins.op_str, 16) - BASE])
        if ' '.join(seq) != e['reads']:
            fail('InvokeCmdCmd%s reads "%s"; the table (and its decoder) says "%s"' % (e['name'], ' '.join(seq), e['reads']))

    send = by_name.get('UnityEngine.Networking.NetworkBehaviour$$SendCommandInternal', set())
    if len(send) != 1:
        fail('NetworkBehaviour.SendCommandInternal has %d addresses' % len(send))
    callcmd = {o for o in commands.values() if o.startswith('CallCmd')}
    per_callcmd, others = {o: 0 for o in callcmd}, set()
    for site, kind, dest in branches(image, send, starts):
        owner = nearest(site)
        if owner[len(LPPI):] in per_callcmd and owner.startswith(LPPI):
            per_callcmd[owner[len(LPPI):]] += 1
        elif owner.startswith(LPPI):
            fail('%s at RVA 0x%X sends a command outside a CallCmd* method' % (owner, site))
        else:
            others.add(owner)
    for o, n in sorted(per_callcmd.items()):
        if n != 1:
            fail('%s calls SendCommandInternal %d times' % (o, n))
    listed = set(table['senders'])
    for owner in sorted(others - listed):
        fail('%s sends a command and isn\'t a listed sender' % owner)
    for owner in sorted(listed - others):
        fail('listed sender %s no longer sends a command' % owner)

    for name, a in pointers:
        if name not in names.get(a, ()):
            fail('hooked %s is not at RVA 0x%X' % (name, a))
        count = image.data.count(struct.pack('<Q', BASE + a))
        if count != 1:
            fail('hooked %s (RVA 0x%X) appears %d times as an 8-byte pointer' % (name, a, count))

    hits = gate_hits(image, table['gates'], starts)
    gate_usages = usages_by_method(script['ScriptMetadataMethod'])
    gate_lines, gate_sites, own = gate_failures(image, table['gates'], hits, names, nearest, gate_usages)
    for line in gate_lines:
        fail(line)

    loads = 0
    if not cctor:
        fail('LocalPlayerPartyInput$$.cctor not found')
    else:
        usages = usages_by_method(script['ScriptMetadataMethod'])
        refs = rip_references(image, {s for name, a in pointers for s in usages.get(a, [])})
        loads = sum(len(v) for v in refs.values())
        for kind, name, line in usage_failures(pointers, usages, refs, cctor):
            fail(line)

    for line in failed:
        print('FAIL command sites: ' + line)
    counts = {}
    for r in table['rows']:
        counts[r['class']] = counts.get(r['class'], 0) + 1
    print('%s command sites: %d calls and jumps into CallCmd* classified (%s); %d into Cmd* bodies from their doors or the %d listed '
          'exceptions; %d InvokeCmdCmd* entries, %d hooked with their reader order checked; SendCommandInternal from each of the %d '
          'CallCmd* once and %d other senders; %d hooked methods each referenced once, with no metadata usage but UNET\'s registration, '
          'whose slots only LocalPlayerPartyInput\'s static constructor loads (%d loads); %d folded aliases skipped; %d calls and jumps '
          'into the %d gates classified, %d hooked or patched methods each their own function' % (
              'FAIL' if failed else 'PASS', len(table['rows']), ', '.join('%s %d' % kv for kv in sorted(counts.items())), cmd_sites,
              len(exceptions), len(invokes), len(hooked), len(callcmd), len(others), len(pointers), loads, folded, gate_sites, len(table['gates']),
              own))
    return 1 if failed else 0


sys.exit(main())
