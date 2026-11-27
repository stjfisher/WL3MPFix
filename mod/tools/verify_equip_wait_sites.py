"""Build-time scan of GameAssembly.dll against combat_equip_wait's tables (combat_equip_wait_logic.c's take completions
and the shell's sites, printed by test_combat_equip_wait.exe --json). It fails the build when:

- a completion in the table isn't its own code at its RVA (the shell knows a completion by its delegate's code address),
  has no metadata usage, has one that no code loads (IL2CPP builds a delegate to a method from that slot), isn't handed
  to a take (built in a method that calls an Inventory.AsyncTake overload, or IInventory's slots 12-15, its four
  AsyncTake), or reaches no Equipment.Equip(ItemData, int, bool), the hooked equip, through direct calls and jumps, or a
  virtual call whose vtable slot an Equip caller fills (dump/dump.cs gives the slots; an entry is VTABLE_START + 16 *
  slot from the class);
- a delegate handed to a take reaches that Equip and isn't in the table;
- a method that calls or jumps into an Equipment.Equip overload is reached from no completion, isn't one of the kinds in
  NOT_THE_PLAYERS (with the reason it isn't the player's equip), and has a way in: a direct caller, a metadata usage or a
  vtable slot (a method wired up only through a UnityEvent or reflection has none, so it can't be seen here);
- a hooked method doesn't carry its name at its RVA, or shares its code, or a redirected call isn't a call to its target.

Method names come from re/allmethods.tsv beside the DLL, the metadata usages from dump/script.json and the vtable slots
from dump/dump.cs beside re/ (the RE data set, re/README.md).

usage: <capstone python> verify_equip_wait_sites.py <GameAssembly.dll> [--self-test]
--self-test runs the check on the tables as they are (it must pass) and on fabricated changes, each of which must fail
with the failure that names it (the cases are listed in its PASS line).
"""
import bisect, json, os, pathlib, re, struct, subprocess, sys
from pe_scan import BASE, Image, method_names

root = pathlib.Path(__file__).resolve().parents[1]
bindir = pathlib.Path(os.environ.get('WL3_BIN') or root / 'bin')
EQUIPS = {0xCC5620: 'Equip(ItemData[])', 0xCC5890: 'Equip(ItemData, int, bool)', 0xCC59C0: 'Equip(ItemInstance, int, bool)',
          0xCC5A50: 'Equip(ItemInstance_Equipment, int, bool)'}
TAKES = (0xD75430, 0xD75A20, 0xD75820, 0xD75600)
TAKE_SLOTS = range(12, 16)
IINVENTORY = 'InXile.Inventory.IInventory_TypeInfo'
VTABLE_START, VTABLE_ENTRY = 0x130, 0x10
DEPTH = 4
NOT_THE_PLAYERS = [
    ('Equipment$$Equip', 'an Equip overload passing on to the next'),
    ('LocalPlayerPartyInput$$CmdEquipmentEquip', "the host running a guest's equip command"),
    ('LocalPlayerPartyInput$$InvokeCmdCmdEquipmentEquip', "the host running a guest's equip command"),
    ('InXile.UI.WL3.CharacterCreationWeaponPanel', 'character creation'),
    ('InXile.UI.WL3.SelectQuirkPanel', "a quirk's items, at character creation"),
    ('InXile.Character.SpecializationEquipmentGiver', "a specialization's items, which the game grants"),
    ('InXile.UI.WL3.CharacterEquipmentGenderChecker', "a look fitted to the character's body"),
    ('InXile.UI.WL3.VehicleSlotAppearanceSelector', 'a new look'),
    ('InXile.UI.WL3.WearableSlotAppearanceSelector', 'a new look'),
    ('InXile.UI.WL3.PagedItemTemplateTilePicker', 'a new look'),
    ('InXile.UI.WL3.ItemTemplateTilePicker', 'a new look'),
    ('Cutscene_', 'a cutscene'),
    ('InXileScripts.', 'a script'),
]
VIRTUAL = re.compile(r'^qword ptr \[r\w+ \+ (0x[0-9a-f]+)\]$')
RIP_OPERAND = re.compile(rb'[\x05\x0d\x15\x1d\x25\x2d\x35\x3d](?=(....))', re.S)
RIP_TEXT = re.compile(r'\[rip \+ (0x[0-9a-f]+)\]')
SLOT_ARGUMENT = re.compile(r'^(?:r8d|ecx), (0x[0-9a-f]+)$')


class Code:
    def __init__(self, image, names, starts):
        self.image, self.names, self.starts = image, names, starts
        self.by_dest = {}
        for va, raw in image.code():
            for m in re.finditer(rb'(?=([\xe8\xe9])(....))', raw, re.S):
                self.by_dest.setdefault(va + m.start() + 5 + struct.unpack('<i', m.group(2))[0], []).append(va + m.start())

    def method_at(self, rva):
        i = bisect.bisect_right(self.starts, rva) - 1
        return self.starts[i] if i >= 0 else None

    def body(self, start):
        """A linear sweep from the method's start to the next method's: its .pdata function can end at a chunk boundary
        before the method does."""
        i = bisect.bisect_right(self.starts, start)
        end = self.starts[i] if i < len(self.starts) else start
        return self.image.sweep((start, end)) if self.image.offset(start) is not None else []

    def edges(self, start):
        direct, slots = set(), set()
        for a, size, mnemonic, op in self.body(start):
            if mnemonic not in ('call', 'jmp'):
                continue
            if op.startswith('0x'):
                direct.add(int(op, 16) - BASE)
            elif VIRTUAL.match(op):
                off = int(VIRTUAL.match(op).group(1), 16)
                if off >= VTABLE_START and (off - VTABLE_START) % VTABLE_ENTRY == 0:
                    slots.add((off - VTABLE_START) // VTABLE_ENTRY)
        return direct, slots

    def rip_targets(self, start):
        return {a + size + int(m.group(1), 16) for a, size, mnemonic, op in self.body(start) for m in RIP_TEXT.finditer(op)}

    def callers(self, target):
        found = set()
        for site in self.by_dest.get(target, ()):
            hit = self.image.confirmed(site)
            if hit and hit[1] == target:
                found.add((site, hit[0], self.method_at(site)))
        return found


def rip_loads(image, wanted):
    found = {}
    for va, raw in image.code():
        for m in RIP_OPERAND.finditer(raw):
            modrm = va + m.start()
            near = modrm + 5 + struct.unpack('<i', m.group(1))[0]
            if near in wanted:
                found.setdefault(near, []).append(modrm)
    return found


def vtable_slots(dump_text):
    slots = {}
    for m in re.finditer(r'// RVA: 0x([0-9A-F]+) Offset: 0x[0-9A-F]+ VA: 0x[0-9A-F]+ Slot: (\d+)', dump_text):
        slots.setdefault(int(m.group(1), 16), set()).add(int(m.group(2)))
    return slots


class Data:
    def __init__(self, usages, usage_method, loads, iinventory_loads, slots):
        self.usages, self.usage_method, self.loads, self.iinventory_loads, self.slots = usages, usage_method, loads, iinventory_loads, slots


def take_callers(code, data):
    found = {caller for target in TAKES for site, kind, caller in code.callers(target)}
    for site in data.iinventory_loads:
        method = code.method_at(site)
        for a, size, mnemonic, op in code.body(method):
            m = SLOT_ARGUMENT.match(op) if mnemonic == 'mov' else None
            if m and int(m.group(1), 16) in TAKE_SLOTS:
                found.add(method)
                break
    return found


def failures(code, table, data, not_the_players):
    lines, counts, no_way_in = [], {}, []
    equip = table['equip']
    equip_callers = {}
    for target in EQUIPS:
        for site, kind, caller in code.callers(target):
            equip_callers.setdefault(caller, set()).add(target)
    by_slot = {}
    for caller in equip_callers:
        for s in data.slots.get(caller, ()):
            by_slot.setdefault(s, set()).add(caller)

    def reach(a):
        reached, frontier = {a}, [(a, 0)]
        while frontier:
            m, depth = frontier.pop()
            if depth >= DEPTH or m == equip:
                continue
            direct, virtual = code.edges(m)
            nxt = {t for t in direct if t in code.names} | {c for s in virtual for c in by_slot.get(s, ())}
            for t in nxt - reached:
                reached.add(t)
                frontier.append((t, depth + 1))
        return reached

    handed = {}
    for caller in take_callers(code, data):
        for address in code.rip_targets(caller):
            if address in data.usage_method:
                handed.setdefault(data.usage_method[address], set()).add(caller)
    rows = {row['rva'] for row in table['completions']}
    reached_all = set()
    for row in table['completions']:
        a, method = row['rva'], row['method']
        here = code.names.get(a, set())
        if method not in here:
            lines.append('completion %s is not at RVA 0x%X' % (method, a))
            continue
        others = sorted(n for n in here if n != method)
        if others:
            lines.append('completion %s (RVA 0x%X) shares its code with %s' % (method, a, ', '.join(others)))
        if not data.usages.get(a):
            lines.append('completion %s (RVA 0x%X) has no metadata usage: nothing can build a delegate to it' % (method, a))
        elif not sum(len(data.loads.get(slot, ())) for slot in data.usages[a]):
            lines.append('completion %s (RVA 0x%X): no code loads its metadata usage, so no delegate to it is built' % (method, a))
        elif a not in handed:
            lines.append('completion %s (RVA 0x%X): no method that calls an AsyncTake builds a delegate to it' % (method, a))
        reached = reach(a)
        if equip not in reached:
            lines.append('completion %s (RVA 0x%X) reaches no %s within %d calls' % (method, a, EQUIPS[equip], DEPTH))
        reached_all |= reached
    for target, builders in sorted(handed.items()):
        if target not in rows and equip in reach(target):
            lines.append('%s (RVA 0x%X), handed to a take in %s, reaches %s and isn\'t a completion in the table' % (
                sorted(code.names.get(target, {'?'}))[0], target, ', '.join(sorted(sorted(code.names.get(b, {'?'}))[0] for b in builders)),
                EQUIPS[equip]))
    for caller, targets in sorted(equip_callers.items()):
        name = sorted(code.names.get(caller, {'?'}))[0]
        if caller in reached_all:
            counts['from a completion'] = counts.get('from a completion', 0) + 1
            continue
        reason = next((why for prefix, why in not_the_players if name.startswith(prefix)), None)
        if reason:
            counts[reason] = counts.get(reason, 0) + 1
            continue
        if not code.callers(caller) and not data.usages.get(caller) and not data.slots.get(caller):
            counts['no way in'] = counts.get('no way in', 0) + 1
            no_way_in.append(caller)
            continue
        lines.append('%s (RVA 0x%X) calls %s from no completion, and no reason says it isn\'t the player\'s equip' % (
            name, caller, ', '.join(EQUIPS[t] for t in sorted(targets))))
    for hook in table['hooks']:
        a, here = hook['rva'], code.names.get(hook['rva'], set())
        if hook['method'] not in here:
            lines.append('hooked %s is not at RVA 0x%X' % (hook['method'], a))
        elif len(here) > 1:
            lines.append('hooked %s (RVA 0x%X) shares its code with %s' % (hook['method'], a, ', '.join(sorted(here - {hook['method']}))))
    for call in table['calls']:
        if code.image.confirmed(call['rva']) != ('call', call['target']):
            lines.append('RVA 0x%X is not a call to RVA 0x%X' % (call['rva'], call['target']))
    return lines, counts, no_way_in


def self_test(code, table, data):
    rows = table['completions']
    first = rows[0]
    quiet = failures(code, table, data, NOT_THE_PLAYERS)[2]
    no_way_in = quiet[0] if quiet else None

    def with_rows(new):
        return dict(table, completions=new)

    def without(name):
        return with_rows([r for r in rows if r['method'] != name])

    def run(case_table, case_data=data, alias=None, reasons=NOT_THE_PLAYERS):
        saved = code.names
        if alias is not None:
            code.names = dict(saved)
            code.names[alias] = set(saved.get(alias, ())) | {'zz.Fabricated$$Alias'}
        try:
            return failures(code, case_table, case_data, reasons)[0]
        finally:
            code.names = saved

    def data_with(**changes):
        fields = dict(vars(data))
        fields.update(changes)
        return Data(**fields)

    guest_command = next(r for r in NOT_THE_PLAYERS if r[0] == 'LocalPlayerPartyInput$$CmdEquipmentEquip')
    first_slots = set(data.usages.get(first['rva'], ()))
    portrait = {'rva': 0xA2A400, 'method': 'InXile.UI.WL3.PortraitDragDropAccepter$$OnAsyncTakeDrop'}
    cases = [('the tables as they are', run(table), None),
             ('a completion off its code', run(with_rows([dict(first, rva=first['rva'] + 1)] + rows[1:])), 'is not at RVA'),
             ('another method\'s name at a completion', run(table, alias=first['rva']), 'shares its code'),
             ('a completion with no metadata usage', run(table, data_with(usages={k: v for k, v in data.usages.items() if k != first['rva']})),
              'no metadata usage'),
             ('a completion whose usage no code loads', run(table, data_with(loads={k: v for k, v in data.loads.items() if k not in first_slots})),
              'no code loads its metadata usage'),
             ('a completion no take is handed', run(table, data_with(usage_method={k: v for k, v in data.usage_method.items() if k not in first_slots})),
              'no method that calls an AsyncTake builds'),
             ('a completion that reaches no equip', run(with_rows(rows + [portrait])), 'reaches no Equip(ItemData, int, bool)'),
             ('a completion left out whose equip another reaches',
              run(without('InXile.UI.WL3.InventoryEquipmentSlot$$OnAsyncTakeDrop')), "isn't a completion in the table"),
             ('a completion left out that owns its equip call',
              run(without('InXile.UI.WL3.ItemInfoWindow$$OnItemRemovedFromInventoryForEquip')), "isn't a completion in the table"),
             ('the refill left out', run(without('Equipment.<>c__DisplayClass193_0$$<TryRefillConsumable>b__0')), 'from no completion'),
             ('a reason left out', run(table, reasons=[r for r in NOT_THE_PLAYERS if r is not guest_command]), 'from no completion'),
             ('a method with no way in given a vtable slot',
              run(table, data_with(slots={**data.slots, no_way_in: {999}})) if no_way_in is not None else [],
              'from no completion'),
             ('another method\'s name at a hooked entry', run(table, alias=table['hooks'][0]['rva']), 'shares its code'),
             ('a redirected call moved', run(dict(table, calls=[dict(table['calls'][0], rva=table['calls'][0]['rva'] + 1)] + table['calls'][1:])),
              'is not a call to')]
    bad = [] if no_way_in is not None else ['no Equip caller has no way in, so the vtable-slot case has nothing to fabricate']
    for what, lines, expected in cases:
        if expected is None and lines:
            bad.append('%s fails: %s' % (what, lines[0]))
        if expected is not None and not any(expected in line for line in lines):
            bad.append('%s fails as %s, not with "%s"' % (what, lines or 'nothing', expected))
    for line in bad:
        print('FAIL equip wait sites self-test: ' + line)
    if not bad:
        print('PASS equip wait sites self-test: the check passes on %s and fails %s' % (
            cases[0][0], '; '.join(c[0] for c in cases[1:])))
    return 1 if bad else 0


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    dll = pathlib.Path(sys.argv[1])
    methods_path = dll.parent / 'allmethods.tsv'
    script_path = dll.parent.parent / 'dump' / 'script.json'
    dump_path = dll.parent.parent / 'dump' / 'dump.cs'
    for path in (methods_path, script_path, dump_path):
        if not path.exists():
            print('FAIL equip wait sites: %s is missing (it is part of the RE data set, re/README.md)' % path)
            return 1
    image = Image(dll.read_bytes())
    table = json.loads(subprocess.check_output([str(bindir / 'test_combat_equip_wait.exe'), '--json'], text=True))
    names, starts = method_names(methods_path)
    code = Code(image, names, starts)
    script = json.loads(script_path.read_text(encoding='utf-8'))
    usages, usage_method = {}, {}
    for u in script['ScriptMetadataMethod']:
        usages.setdefault(u['MethodAddress'], []).append(u['Address'])
        usage_method[u['Address']] = u['MethodAddress']
    iinventory = {u['Address'] for u in script['ScriptMetadata'] if u['Name'] == IINVENTORY}
    wanted = {slot for a in (r['rva'] for r in table['completions']) for slot in usages.get(a, ())}
    found = rip_loads(image, wanted | iinventory)
    data = Data(usages, usage_method, {k: v for k, v in found.items() if k in wanted},
                [site for k, v in found.items() if k in iinventory for site in v], vtable_slots(dump_path.read_text(encoding='utf-8')))
    if not iinventory or not data.iinventory_loads:
        print('FAIL equip wait sites: %s is not in dump/script.json or no code loads it' % IINVENTORY)
        return 1
    if '--self-test' in sys.argv:
        return self_test(code, table, data)
    lines, counts, _ = failures(code, table, data, NOT_THE_PLAYERS)
    for line in lines:
        print('FAIL equip wait sites: ' + line)
    print('%s equip wait sites: %d take completions, each its own code, handed to a take and reaching %s, and no other '
          'delegate handed to a take reaching it; the methods that call an Equip overload: %s; %d hooked methods each their '
          'own code and %d redirected calls in place' % ('FAIL' if lines else 'PASS', len(table['completions']), EQUIPS[table['equip']],
                                                       ', '.join('%s %d' % kv for kv in sorted(counts.items())), len(table['hooks']),
                                                       len(table['calls'])))
    return 1 if lines else 0


sys.exit(main())
