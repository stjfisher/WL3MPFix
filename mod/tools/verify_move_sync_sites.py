"""Build-time scan of GameAssembly.dll against combat_move_sync's tables (the counted table in
mod/src/features/combat_move_sync_logic.c and the RPCs examined and not counted in mod/test/test_combat_move_sync.c,
both printed by test_combat_move_sync.exe --sites), so a change in the game's RPCs or path classes that the count would
miss fails the build.

- Every RPC invoker of NetworkAI is a counted row at its RVA. Every RPC invoker of the party character's classes (Pc,
  the classes it derives from below NetworkBehaviour and the ones derived from it, read from dump/dump.cs), of its own
  components (the NetworkBehaviours those classes hold in their fields, and its Inventory) and of
  LocalPlayerPartyInput, and every other RPC that takes a GameObject, is a counted row or a listed uncounted one: a new
  RPC that nobody classified fails.
- Every send of a counted RPC goes out on reliable channel 0, the channel the correction travels on, so it arrives
  before the correction that follows it. Each call of NetworkBehaviour.SendRPCInternal is resolved to its RPC name (the
  string literal loaded into r9, the rpcName argument) and its channel (r8d), inlined senders included; every counted
  name has a sender, and no send of a counted name is unresolved or on another channel.
- Each counted invoker (combat_move_sync or net_echo hooks every one) is its own function (no other method's name at its
  address, one 8-byte pointer in the image), is never called directly, and has one metadata usage (UNET's delegate),
  which only its class's static constructor loads.
- AIAction_PathCar is AIAction_Path's only subclass and AIBehaviour_PcCombat has none (dump/dump.cs), so the two
  IsComplete hooks see every path and the AiUpdate hook every party character's AI.
Calls are found in one pass over the code that indexes every e8/e9 rel32 into the targets asked for, each kept only
where its function's disassembly starts an instruction there (the same bytes inside another instruction aren't a call). Method names come from re/allmethods.tsv, metadata usages from
dump/script.json, literals from dump/stringliteral.json and classes from dump/dump.cs (the RE data set, re/README.md).
A new counted row also needs its hook row: mod/tools/gen_move_sync_hooks.py writes them.

usage: <capstone python> verify_move_sync_sites.py <GameAssembly.dll> [--self-test]
--self-test runs the classification, channel and class checks on the data as it is (they must pass) and again with a
fabricated change each must fail as named: a NetworkAI RPC nobody counted, a Mob RPC, a LocalPlayerPartyInput RPC, an
RPC of a new Pc subclass, a party component's RPC and another class's RPC taking a GameObject that nobody classified, a counted send on channel
1, a counted send whose name can't be resolved, a second pointer to a counted invoker, a load of an invoker's usage
outside its static constructor, a second subclass of AIAction_Path, an uncounted row the scan doesn't require, and a
call's bytes inside another instruction; it also checks the party classes and components of a made-up hierarchy and
that the dump still shows the components the uncounted table names.
"""
import bisect, json, os, pathlib, re, struct, subprocess, sys
import capstone

BASE = 0x180000000
root = pathlib.Path(__file__).resolve().parents[1]
bindir = pathlib.Path(os.environ.get('WL3_BIN') or root / 'bin')
md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
RIP_TEXT = re.compile(r'\[rip ([+-]) (0x[0-9a-f]+)\]')
RIP_OPERAND = re.compile(rb'[\x05\x0d\x15\x1d\x25\x2d\x35\x3d](?=(....))', re.S)
REL32 = re.compile(rb'(?=([\xe8\xe9])(....))', re.S)
SEND = 'UnityEngine.Networking.NetworkBehaviour$$SendRPCInternal'
INPUT = 'LocalPlayerPartyInput'
INVENTORY = 'InXile.Inventory.Inventory'  # the character's, reached through Equipment.LinkedInventory rather than a field
NOT_COMPONENTS = {'CombatZone', 'CutsceneZone'}  # the fight and the cutscene a character is in, not its own
KNOWN_COMPONENTS = {'StatusEffects', 'Abilities', 'Equipment', INVENTORY, 'InXile.Character.MobPerks', 'InXile.Character.PrecisionStrikeController'}
FIELD = re.compile(r'^\s+(?:public |private |protected |internal )(?:readonly )?([\w.<>`\[\], ]+?) (\w+); // 0x')
CLASS_HEADER = re.compile(r'^(?:public |internal |private |protected )*(?:static |sealed |abstract )*class ([\w.<>`]+)(?: : ([\w.<>`]+))?')
RPC_DECLARATION = re.compile(r'^\s+(?:public |private |protected |internal )[\w\s]*\bvoid (Rpc\w+)\((.*)\)')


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
        if f not in self.swept:
            o = self.offset(f[0])
            self.swept[f] = [(i.address - BASE, i.size, i.mnemonic, i.op_str) for i in md.disasm(self.data[o:o + (f[1] - f[0])], BASE + f[0])]
        return self.swept[f]


def calls_into(image, targets):
    """{target: [(site, mnemonic)]}: every rel32 call or jump into one of targets, from one pass over the code. An e8 or
    e9 byte where an instruction starts is that call or jump, so the disassembly is only asked where instructions start."""
    found = {t: [] for t in targets}
    for va, raw in image.code():
        for m in REL32.finditer(raw):
            target = va + m.start() + 5 + struct.unpack('<i', m.group(2))[0]
            if target not in found:
                continue
            site = va + m.start()
            f = image.function_of(site)
            for a, size, mnemonic, op in image.sweep(f) if f else ():
                if a == site:
                    found[target].append((site, mnemonic))
                    break
                if a > site:
                    break
    return found


class CodeImage(Image):
    """One function of raw code at an RVA, for the self-test."""

    def __init__(self, rva, raw):
        self.data, self.rva = raw, rva
        self.functions = [(rva, rva + len(raw))]
        self.begins = [rva]
        self.swept = {}

    def offset(self, rva):
        return rva - self.rva

    def code(self):
        yield self.rva, self.data


def send_arguments(image, site, literals):
    """The rpcName literal (r9) and channel (r8d) set before the SendRPCInternal call at site, from a linear sweep of its
    function back to the previous call: (name or None, channel or None)."""
    f = image.function_of(site)
    ins = [i for i in image.sweep(f) if i[0] < site] if f else []
    name = channel = None
    for a, size, mnemonic, op in reversed(ins):
        if mnemonic == 'call':
            break
        if name is None and mnemonic == 'mov' and op.startswith('r9, qword ptr [rip'):
            m = RIP_TEXT.search(op)
            slot = a + size + (int(m.group(2), 16) if m.group(1) == '+' else -int(m.group(2), 16))
            name = literals.get(slot, '?0x%X' % slot)
        if channel is None and op.startswith(('r8d,', 'r8,', 'r8b,')):
            if mnemonic == 'xor' and op in ('r8d, r8d', 'r8, r8'):
                channel = 0
            elif mnemonic == 'mov' and re.match(r'r8d?, (0x[0-9a-f]+|\d+)$', op):
                channel = int(op.split(', ')[1], 0)
            else:
                channel = '?' + mnemonic
    return name, channel


def rip_loads(image, slots):
    found = {}
    for va, raw in image.code():
        for m in RIP_OPERAND.finditer(raw):
            modrm = va + m.start()
            near = modrm + 5 + struct.unpack('<i', m.group(1))[0]
            for imm in (0, 1, 2, 4):
                if near + imm not in slots:
                    continue
                f = image.function_of(modrm)
                for a, size, mnemonic, op in image.sweep(f) if f else ():
                    if a > modrm:
                        break
                    if a + size > modrm:
                        t = RIP_TEXT.search(op)
                        if t and a + size + (int(t.group(2), 16) if t.group(1) == '+' else -int(t.group(2), 16)) == near + imm:
                            found.setdefault(near + imm, set()).add(a)
                        break
    return found


def classes(dump_text):
    """({full class name: base}, {(full class name, rpc) of every RPC declaration taking a GameObject}, {full class name:
    [its instance fields' type names]})."""
    bases, object_rpcs, fields, namespace, current = {}, set(), {}, '', None
    for line in dump_text.splitlines():
        if line.startswith('// Namespace: '):
            namespace = line[len('// Namespace: '):].strip()
            continue
        if 'class ' in line and '// TypeDefIndex' in line:
            m = CLASS_HEADER.match(line)
            current = None
            if m:
                current = (namespace + '.' if namespace else '') + m.group(1)
                bases[current] = m.group(2)
            continue
        if current and 'void Rpc' in line:
            m = RPC_DECLARATION.match(line)
            if m and 'GameObject' in m.group(2):
                object_rpcs.add((current, m.group(1)))
        elif current and ' static ' not in line:
            m = FIELD.match(line)
            if m:
                fields.setdefault(current, []).append(m.group(1).strip())
    return bases, object_rpcs, fields


def party_classes(bases):
    """Pc, the classes it derives from below NetworkBehaviour, and every class derived from it."""
    family, k = set(), 'Pc'
    while k in bases and k != 'NetworkBehaviour':
        family.add(k)
        k = bases[k]
    for name in bases:
        k, chain = name, set()
        while k in bases and k not in chain:
            chain.add(k)
            if k == 'Pc':
                family.add(name)
                break
            k = bases[k]
    return family


def party_components(bases, fields, party):
    """The NetworkBehaviours the party classes hold in their instance fields (a character's own components), the
    character's Inventory with them."""
    full_of = {}
    for full in bases:
        full_of.setdefault(full.rsplit('.', 1)[-1], full)

    def network_behaviour(k):
        seen = set()
        while k and k not in seen:
            seen.add(k)
            if k.rsplit('.', 1)[-1] == 'NetworkBehaviour':
                return True
            k = full_of.get(bases.get(k) or '', bases.get(k))
        return False
    found = set()
    for k in party:
        for t in fields.get(k, ()):
            full = full_of.get(t.replace('[]', '').split('<')[-1].rstrip('>').strip())
            if full and full not in party and full not in NOT_COMPONENTS and network_behaviour(full):
                found.add(full)
    return found | {INVENTORY}


def subclasses(dump_text, base):
    return sorted(set(re.findall(r'^public (?:sealed |abstract )?class (\w+) : %s\b' % re.escape(base), dump_text, re.M)))


def classification_failures(invokers, counted, uncounted, party, object_rpcs):
    """invokers: {(class, rpc): RVA} of every RPC invoker; party: the classes whose every RPC is classified."""
    failed = []
    for (klass, rpc), a in sorted(invokers.items()):
        row = counted.get((klass, rpc))
        if row is not None:
            if row != a:
                failed.append(('moved', '%s.%s is at RVA 0x%X; the counted row says 0x%X' % (klass, rpc, a, row)))
        elif klass == 'NetworkAI':
            failed.append(('uncounted', 'NetworkAI.%s at RVA 0x%X isn\'t counted: every NetworkAI RPC is' % (rpc, a)))
        elif (klass in party or (klass, rpc) in object_rpcs) and (klass, rpc) not in uncounted:
            failed.append(('unclassified', '%s.%s at RVA 0x%X is neither counted nor listed as uncounted' % (klass, rpc, a)))
    for (klass, rpc) in sorted(set(counted) - set(invokers)):
        failed.append(('missing', 'counted row %s.%s matches no RPC invoker' % (klass, rpc)))
    for (klass, rpc) in sorted(set(uncounted) - set(invokers)):
        failed.append(('missing', 'uncounted row %s.%s matches no RPC invoker' % (klass, rpc)))
    for (klass, rpc) in sorted(uncounted):
        if klass not in party and (klass, rpc) not in object_rpcs:
            failed.append(('stray', 'uncounted row %s.%s is neither a party class\'s RPC nor one taking a GameObject' % (klass, rpc)))
    return failed


def channel_failures(sends, names):
    """sends: [(site, rpc name or None, channel)]; names: the counted RPC names."""
    failed, seen = [], set()
    for site, name, channel in sends:
        if name is None or str(name).startswith('?'):
            failed.append(('unresolved', 'SendRPCInternal at RVA 0x%X: its rpcName isn\'t a literal loaded into r9 (%s)' % (site, name)))
        elif name in names:
            seen.add(name)
            if channel != 0:
                failed.append(('channel', 'SendRPCInternal at RVA 0x%X sends %s on channel %s, not 0' % (site, name, channel)))
    for name in sorted(names - seen):
        failed.append(('nosender', 'counted %s has no SendRPCInternal sender' % name))
    return failed


def hooked_failures(image, hooked, names, usages, loads, cctors):
    """hooked: [(class, rpc, RVA)]; cctors: {class: .pdata function}."""
    failed = []
    for klass, rpc, a in hooked:
        full = '%s$$InvokeRpc%s' % (klass, rpc)
        if names.get(a, set()) != {full}:
            failed.append(('alias', '%s at RVA 0x%X shares its address with %s' % (full, a, sorted(names.get(a, set()) - {full}) or 'nothing')))
        n = image.data.count(struct.pack('<Q', BASE + a))
        if n != 1:
            failed.append(('pointer', '%s (RVA 0x%X) appears %d times as an 8-byte pointer' % (full, a, n)))
        slots = usages.get(a, [])
        if len(slots) != 1:
            failed.append(('usage', '%s has %d metadata usages; UNET\'s registration is the one expected' % (full, len(slots))))
            continue
        cctor = cctors.get(klass)
        sites = sorted(loads.get(slots[0], ()))
        if not cctor or not any(cctor[0] <= s < cctor[1] for s in sites):
            failed.append(('cctor', '%s\'s metadata usage isn\'t loaded by %s$$.cctor' % (full, klass)))
        for s in sites:
            if cctor and not cctor[0] <= s < cctor[1]:
                failed.append(('elsewhere', '%s\'s metadata usage is also loaded at RVA 0x%X' % (full, s)))
    return failed


def class_failures(dump_text):
    failed = []
    if subclasses(dump_text, 'AIAction_Path') != ['AIAction_PathCar']:
        failed.append(('class', 'AIAction_Path\'s subclasses are %s, not AIAction_PathCar alone' % subclasses(dump_text, 'AIAction_Path')))
    if subclasses(dump_text, 'AIAction_PathCar'):
        failed.append(('class', 'AIAction_PathCar has subclasses %s' % subclasses(dump_text, 'AIAction_PathCar')))
    if subclasses(dump_text, 'AIBehaviour_PcCombat'):
        failed.append(('class', 'AIBehaviour_PcCombat has subclasses %s' % subclasses(dump_text, 'AIBehaviour_PcCombat')))
    return failed


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    dll = pathlib.Path(sys.argv[1])
    paths = {'methods': dll.parent / 'allmethods.tsv', 'script': dll.parent.parent / 'dump' / 'script.json',
             'literals': dll.parent.parent / 'dump' / 'stringliteral.json', 'dump': dll.parent.parent / 'dump' / 'dump.cs'}
    for path in paths.values():
        if not path.exists():
            print('FAIL move sync sites: %s is missing (it is part of the RE data set, re/README.md)' % path)
            return 1
    table = json.loads(subprocess.check_output([str(bindir / 'test_combat_move_sync.exe'), '--sites'], text=True))
    image = Image(dll.read_bytes())
    names = {}
    for line in paths['methods'].read_text(encoding='utf-8').splitlines():
        a, n, _ = line.split('\t', 2)
        names.setdefault(int(a, 16), set()).add(n)
    by_name = {}
    for a, ns in names.items():
        for n in ns:
            by_name.setdefault(n, set()).add(a)
    invokers = {}
    for n, addresses in by_name.items():
        m = re.match(r'([\w.]+)\$\$InvokeRpc(Rpc\w+)$', n)
        if m:
            invokers[(m.group(1), m.group(2))] = sorted(addresses)[0]
    dump_text = paths['dump'].read_text(encoding='utf-8', errors='replace')
    bases, object_rpcs, fields = classes(dump_text)
    family = party_classes(bases)
    components = party_components(bases, fields, family)
    party = family | components | {INPUT}
    counted = {(r['class'], r['rpc']): r['rva'] for r in table['counted']}
    uncounted = {(r['class'], r['rpc']) for r in table['uncounted']}
    literals = {int(x['address'], 16): x['value'] for x in json.loads(paths['literals'].read_text(encoding='utf-8'))}
    send = sorted(by_name.get(SEND, ()))
    if len(send) != 1:
        print('FAIL move sync sites: %s has %d addresses' % (SEND, len(send)))
        return 1
    hooked = [(klass, rpc, a) for (klass, rpc), a in sorted(counted.items())]
    self_testing = '--self-test' in sys.argv
    calls = calls_into(image, {send[0]} | (set() if self_testing else {a for k, r, a in hooked}))
    sends = [(site,) + send_arguments(image, site, literals) for site, kind in calls[send[0]]]
    count_names = {rpc for (klass, rpc) in counted}
    script = json.loads(paths['script'].read_text(encoding='utf-8'))
    usages = {}
    for u in script['ScriptMetadataMethod']:
        usages.setdefault(u['MethodAddress'], []).append(u['Address'])
    loads = rip_loads(image, {s for k, r, a in hooked for s in usages.get(a, [])})
    cctors = {}
    for klass in {k for k, r, a in hooked}:
        found = sorted(by_name.get(klass + '$$.cctor', ()))
        cctors[klass] = image.function_of(found[0]) if len(found) == 1 else None

    if self_testing:
        return self_test(image, invokers, counted, uncounted, party, object_rpcs, bases, sends, count_names, hooked, names, usages, loads, cctors,
                         dump_text, components)
    direct = [('direct', '%s$$InvokeRpc%s at RVA 0x%X is called directly at RVA 0x%X' % (k, r, a, s)) for k, r, a in hooked for s, m in calls[a]]
    failed = (classification_failures(invokers, counted, uncounted, party, object_rpcs) + channel_failures(sends, count_names) +
              hooked_failures(image, hooked, names, usages, loads, cctors) + class_failures(dump_text) + direct)
    for kind, line in failed:
        print('FAIL move sync sites: ' + line)
    classified = [k for k in invokers if k[0] == 'NetworkAI' or k[0] in party or k in object_rpcs]
    counted_sends = sum(1 for s, n, c in sends if n in count_names)
    print('%s move sync sites: %d RPC invokers of NetworkAI, %s and of %d other RPCs taking a GameObject classified (%d counted, %d '
          'listed uncounted); %d SendRPCInternal sends resolved, %d of them counted RPCs, all on channel 0; %d counted invokers each their own '
          'function, never called directly, with one usage loaded by its static constructor; AIAction_Path\'s only subclass is AIAction_PathCar '
          'and AIBehaviour_PcCombat has none' % ('FAIL' if failed else 'PASS', len(classified), '/'.join(sorted(party)),
                                                 len([k for k in object_rpcs if k[0] not in party and k[0] != 'NetworkAI']), len(counted),
                                                 len(uncounted), len(sends), counted_sends, len(hooked)))
    return 1 if failed else 0


def self_test(image, invokers, counted, uncounted, party, object_rpcs, bases, sends, count_names, hooked, names, usages, loads, cctors, dump_text,
              components):
    bad = []

    def expect(what, failures, kind):
        kinds = {k for k, line in failures}
        if kinds != {kind}:
            bad.append('%s fails as %s, not as %s' % (what, sorted(kinds) or 'nothing', kind))

    def classify(extra_invokers, extra_party=(), extra_objects=()):
        return classification_failures({**invokers, **extra_invokers}, counted, uncounted, party | set(extra_party), object_rpcs | set(extra_objects))

    base = (classify({}) + channel_failures(sends, count_names) + hooked_failures(image, hooked, names, usages, loads, cctors) +
            class_failures(dump_text))
    if base:
        bad.append('the data as it is fails: %s' % base[0][1])
    expect('a NetworkAI RPC nobody counted', classify({('NetworkAI', 'RpcCommandNew'): 0x10}), 'uncounted')
    expect('a Mob RPC nobody classified', classify({('Mob', 'RpcNew'): 0x10}), 'unclassified')
    expect('a LocalPlayerPartyInput RPC nobody classified', classify({(INPUT, 'RpcNew'): 0x10}), 'unclassified')
    expect('a party component\'s RPC nobody classified', classify({('Abilities', 'RpcNew'): 0x10}), 'unclassified')
    if not KNOWN_COMPONENTS <= components:
        bad.append('the dump no longer shows %s on a party class' % sorted(KNOWN_COMPONENTS - components))
    made_up = party_components({'Pc': 'Mob', 'Mob': 'NetworkBehaviour', 'Gear': 'NetworkBehaviour', 'CombatZone': 'NetworkBehaviour', 'Plain': 'Object',
                                'ns.Kit': 'Gear'}, {'Mob': ['Gear', 'List<Plain>', 'CombatZone', 'int'], 'Pc': ['Kit[]']}, {'Pc', 'Mob'})
    if made_up != {'Gear', 'ns.Kit', INVENTORY}:
        bad.append('the components of a made-up hierarchy are %s' % sorted(made_up))
    new_pc = party_classes({**bases, 'PcNew': 'Pc'})
    expect('an RPC of a new Pc subclass nobody classified', classify({('PcNew', 'RpcNew'): 0x10}, new_pc), 'unclassified')
    expect('another class\'s RPC taking a GameObject nobody classified', classify({('Hazard', 'RpcNew'): 0x10}, (), {('Hazard', 'RpcNew')}),
           'unclassified')
    if classify({('Hazard', 'RpcNew'): 0x10}):
        bad.append('another class\'s RPC without a GameObject is classified')
    expect('an uncounted row the scan doesn\'t require',
           classification_failures({**invokers, ('Hazard', 'RpcExpire'): 0x10}, counted, uncounted | {('Hazard', 'RpcExpire')}, party, object_rpcs),
           'stray')
    # movabs rax, imm64 whose immediate starts with a call's bytes into 0x2000, then that call itself, then ret
    hidden = bytes([0x48, 0xb8, 0xe8]) + struct.pack('<i', 0x2000 - 0x1007) + bytes(3) + bytes([0xe8]) + struct.pack('<i', 0x2000 - 0x100f) + bytes([0xc3])
    if calls_into(CodeImage(0x1000, hidden), {0x2000}) != {0x2000: [(0x100a, 'call')]}:
        bad.append('a call\'s bytes inside another instruction: %s' % calls_into(CodeImage(0x1000, hidden), {0x2000}))
    hierarchy = {'Pc': 'Mob', 'Mob': 'Targetable', 'Targetable': 'NetworkBehaviour', 'Car': 'Pc', 'Car2': 'Car', 'Npc': 'Mob'}
    if party_classes(hierarchy) != {'Pc', 'Mob', 'Targetable', 'Car', 'Car2'}:
        bad.append('the party classes of a made-up hierarchy are %s' % sorted(party_classes(hierarchy)))
    first = next(i for i, s in enumerate(sends) if s[1] in count_names)
    moved = list(sends)
    moved[first] = (sends[first][0], sends[first][1], 1)
    expect('a counted send on channel 1', channel_failures(moved, count_names), 'channel')
    lost = list(sends)
    lost[first] = (sends[first][0], None, 0)
    unresolved = [f for f in channel_failures(lost, count_names) if f[0] == 'unresolved']
    if len(unresolved) != 1:
        bad.append('a counted send whose name can\'t be resolved fails as %d unresolved lines, not one' % len(unresolved))
    k, r, a = hooked[0]
    twice = Image(image.data + struct.pack('<Q', BASE + a))
    twice.functions, twice.begins, twice.swept = image.functions, image.begins, image.swept
    expect('a second pointer to %s.%s' % (k, r), hooked_failures(twice, hooked[:1], names, usages, loads, cctors), 'pointer')
    slot = usages[a][0]
    outside = {slot: set(loads.get(slot, ())) | {cctors[k][1] + 0x10}}
    expect('a load of %s.%s\'s usage outside its static constructor' % (k, r), hooked_failures(image, hooked[:1], names, usages, outside, cctors),
           'elsewhere')
    expect('a second subclass of AIAction_Path', class_failures(dump_text + '\npublic class AIAction_PathNew : AIAction_Path // x\n'), 'class')
    for line in bad:
        print('FAIL move sync sites self-test: ' + line)
    if not bad:
        print('PASS move sync sites self-test: the data as it is passes, and an uncounted NetworkAI RPC, an unclassified Mob, LocalPlayerPartyInput, '
              'new Pc subclass, party component or other GameObject-taking RPC, an uncounted row the scan doesn\'t require, a call\'s bytes inside another instruction, a counted send on channel 1, an unresolved counted send, a second pointer to a counted '
              'invoker, a load of its usage outside the static constructor and a second AIAction_Path subclass each fail as named')
    return 1 if bad else 0


sys.exit(main())
