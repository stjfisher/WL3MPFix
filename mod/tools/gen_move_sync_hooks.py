"""Writes combat_move_sync.c's hook rows from the counted table (wl3_ms_counted, printed by test_combat_move_sync.exe
--sites) and mod/tools/hookgen.py's window at each site: invoker_expected, the INVOKER detours, the three behaviour
windows and sync_hooks, in the table's order. Rows net_echo hooks (the table's "hooked": false) get none, and they must
come last. After a change to the table, paste the output over those rows; test_combat_move_sync_runtime checks that
the hooks follow the table, and the framework checks each window at install.

usage: <capstone python> gen_move_sync_hooks.py [test_combat_move_sync.exe]   (WL3_RE_DATA set, as for hookgen.py)
"""
import json, os, pathlib, re, subprocess, sys

HERE = pathlib.Path(__file__).resolve().parent
BEHAVIOURS = (('path_complete', 0xEB88B0), ('car_complete', 0xEB6B90), ('ai_update', 0x1173F80))


def window(name, rva):
    out = subprocess.run([sys.executable, str(HERE / 'hookgen.py'), '0x%X' % rva, '--min', '5', '--expect', '24', '--id', name],
                         capture_output=True, text=True)
    if out.returncode:
        sys.exit('hookgen.py failed at RVA 0x%X: %s' % (rva, (out.stderr or out.stdout).strip()))
    text = out.stdout
    if int(re.search(r'(\d+) alias', text).group(1)) != 1 or '_fixups[]' in text:
        sys.exit('RVA 0x%X has another name at its address or a relative operand in its stolen bytes; write its row by hand' % rva)
    stolen = int(re.search(r'\n    (\d+), \(void \*\)', text).group(1))
    return stolen, [b.strip() for b in re.search(r'_expected\[\] = \{([^}]*)\}', text).group(1).split(',')]


def main():
    exe = sys.argv[1] if len(sys.argv) > 1 else str(pathlib.Path(os.environ.get('WL3_BIN') or HERE.parent / 'bin') / 'test_combat_move_sync.exe')
    rows = json.loads(subprocess.check_output([exe, '--sites'], text=True))['counted']
    hooked = [r for r in rows if r['hooked']]
    if rows[:len(hooked)] != hooked:
        sys.exit('the rows net_echo hooks must come after every row this feature hooks')
    windows = {r['rva']: window('%s_%s' % (r['class'], r['rpc']), r['rva']) for r in hooked}
    behaviours = {rva: window(name, rva) for name, rva in BEHAVIOURS}
    print('static const unsigned char invoker_expected[%d][24] = {' % len(hooked))
    for r in hooked:
        print('    {%s}, /* %s.%s */' % (', '.join(windows[r['rva']][1]), r['class'], r['rpc']))
    print('};')
    for name, rva in BEHAVIOURS:
        print('static const unsigned char %s_expected[] = {%s};' % (name, ', '.join(behaviours[rva][1])))
    print(' '.join('INVOKER(%d)' % i for i in range(len(hooked))))
    print('static const wl3_hook sync_hooks[] = {')
    for name, rva in BEHAVIOURS:
        print('    BEHAVIOUR(%s, 0x%X, %d),' % (name, rva, behaviours[rva][0]))
    for i, r in enumerate(hooked):
        print('    INVOKER_HOOK(%d, "%s.%s", 0x%X, %d),' % (i, r['class'], r['rpc'], r['rva'], windows[r['rva']][0]))
    print('};')
    return 0


sys.exit(main())
