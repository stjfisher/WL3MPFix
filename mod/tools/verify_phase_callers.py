"""Build-time scan of GameAssembly.dll against combat_phase's caller table (mod/src/features/combat_phase_callers.c, printed
by test_combat_phase_callers.exe --json).

Every call or jump to CombatZone.IsLocalPlayersTurn, IsRemotePlayersTurn, IsTurnForFaction and GetCurrentMob, and every
CombatZone.currentFaction read two heuristics find, must be a table row with the same target and kind:
- a [reg+0B4h] operand within 48 bytes of a [reg+164h] operand (Mob.faction), the compares with a character's faction;
- a [reg+0B4h] operand within 64 bytes before or 96 bytes after a call to WastelandNetworkManager.GetInstance whose
  result's [reg+110h] (localFaction) is read in that window, the inline copies of IsLocalPlayersTurn.
Every row must still match the binary: a call or jump row is found by the branch scan, a field row has a [reg+0B4h]
operand at its RVA (rows listed by hand, beyond the heuristics, are checked that way). So a caller nobody classified, or
a row left behind, fails the build. Both heuristics are lower bounds: a read through a spilled register isn't found.

usage: <capstone python> verify_phase_callers.py <GameAssembly.dll> [--list]
"""
import json, os, pathlib, re, struct, subprocess, sys
import capstone

BASE = 0x180000000
GET_INSTANCE = 0xED7DE0
root = pathlib.Path(__file__).resolve().parents[1]
bindir = pathlib.Path(os.environ.get('WL3_BIN') or root / 'bin')
md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)


def sections(data):
    pe = struct.unpack_from('<I', data, 0x3C)[0]
    count = struct.unpack_from('<H', data, pe + 6)[0]
    optional = struct.unpack_from('<H', data, pe + 20)[0]
    at = pe + 24 + optional
    for _ in range(count):
        name = data[at:at + 8].rstrip(b'\0').decode()
        vsize, va, rawsize, rawptr = struct.unpack_from('<IIII', data, at + 8)
        at += 40
        if name in ('.text', 'il2cpp'):
            yield va, data[rawptr:rawptr + min(rawsize, vsize)]


def branch_sites(code, targets):
    found = []
    for va, raw in code:
        for m in re.finditer(rb'(?=([\xe8\xe9])(....))', raw, re.S):
            at = m.start()
            dest = va + at + 5 + struct.unpack('<i', m.group(2))[0]
            if dest in targets:
                found.append((va + at, 'call' if m.group(1) == b'\xe8' else 'jmp', targets[dest]))
    return found


def operand_at(raw, va, end, disp):
    """The instruction that holds the 4-byte displacement ending at raw[end], if it has a [reg+disp] operand."""
    for back in range(2, 6):
        start = end - 4 - back
        if start < 0:
            continue
        for ins in md.disasm(raw[start:start + 15], BASE + va + start, 1):
            if ins.address == BASE + va + start and ins.size >= back + 4 and ('+ 0x%x]' % disp) in ins.op_str:
                return ins.address - BASE
    return None


def disp_operands(raw, va, lo, hi, disp):
    pattern, found = struct.pack('<I', disp), set()
    pos = raw.find(pattern, lo, hi)
    while pos >= 0:
        modrm = raw[pos - 1] if pos else 0
        if modrm >> 6 == 2 and modrm & 7 != 4:
            site = operand_at(raw, va, pos + 4, disp)
            if site is not None:
                found.add(site)
        pos = raw.find(pattern, pos + 1, hi)
    return found


def field_sites(code):
    found = set()
    for va, raw in code:
        for site in disp_operands(raw, va, 0, len(raw), 0xB4):
            pos = site - va
            if disp_operands(raw, va, max(0, pos - 48), min(len(raw), pos + 48), 0x164):
                found.add((site, 'field', 'field'))
    return found


def local_faction_sites(code):
    found = set()
    for va, raw in code:
        for m in re.finditer(rb'(?=\xe8(....))', raw, re.S):
            at = m.start()
            if va + at + 5 + struct.unpack('<i', m.group(1))[0] != GET_INSTANCE:
                continue
            lo, hi = max(0, at - 64), min(len(raw), at + 5 + 96)
            if not disp_operands(raw, va, at + 5, hi, 0x110):
                continue
            for site in disp_operands(raw, va, lo, hi, 0xB4):
                found.add((site, 'field', 'field'))
    return found


def field_at(data, code, rva):
    for va, raw in code:
        if va <= rva < va + len(raw):
            for ins in md.disasm(raw[rva - va:rva - va + 15], BASE + rva, 1):
                return '+ 0xb4]' in ins.op_str
    return False


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    data = open(sys.argv[1], 'rb').read()
    table = json.loads(subprocess.check_output([str(bindir / 'test_combat_phase_callers.exe'), '--json'], text=True))
    targets = {rva: name for name, rva in table['targets'].items()}
    code = list(sections(data))
    by_faction, by_local = field_sites(code), local_faction_sites(code)
    found = sorted(set(branch_sites(code, targets)) | by_faction | by_local)
    if '--list' in sys.argv:
        for rva, kind, target in found:
            print('0x%X %s %s%s' % (rva, kind, target, ' (local-faction heuristic)' if (rva, kind, target) in by_local else ''))
        return 0
    rows = {row['rva']: row for row in table['sites']}
    failed, by_hand = 0, 0
    for rva, kind, target in found:
        row = rows.pop(rva, None)
        if row is None:
            print('FAIL phase callers: unclassified %s to %s at RVA 0x%X' % (kind, target, rva))
            failed += 1
        elif row['kind'] != kind or row['target'] != target:
            print('FAIL phase callers: RVA 0x%X is a %s to %s, the table says %s to %s' % (rva, kind, target, row['kind'], row['target']))
            failed += 1
    for rva, row in sorted(rows.items()):
        if row['kind'] == 'field' and field_at(data, code, rva):
            by_hand += 1
            continue
        print('FAIL phase callers: table row RVA 0x%X (%s to %s) not found in the binary' % (rva, row['kind'], row['target']))
        failed += 1
    counts = {}
    for row in table['sites']:
        counts[row['class']] = counts.get(row['class'], 0) + 1
    print('%s phase callers: %d sites scanned (calls and jumps to %s; currentFaction reads: %d near Mob.faction, %d near '
          'the local faction, %d listed by hand), every one classified: %s' % (
              'FAIL' if failed else 'PASS', len(found) + by_hand, ', '.join(sorted(targets.values())), len(by_faction),
              len(by_local), by_hand, ', '.join('%s %d' % kv for kv in sorted(counts.items()))))
    return 1 if failed else 0


sys.exit(main())
