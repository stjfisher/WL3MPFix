"""The feature sources of a WL3_PUBLIC build, as a cl response file for build.bat.

    python tools/feature_list.py <public|twin> <response file>

Writes one src\\features\\<name>.c per line: every src\\features\\*.c except the files mod/public_exclude.txt leaves
out of that build. A response file, because the explicit list is longer than cmd's 8191-character command line.
"""
import fnmatch, pathlib, sys

MOD = pathlib.Path(__file__).resolve().parents[1]
SCOPES = {'public': ('both', 'public'), 'twin': ('both',)}


def parse_rules(text):
    rules = []
    for n, line in enumerate(text.splitlines(), 1):
        line = line.strip()
        if not line or line.startswith('#'):
            continue
        parts = line.split()
        if len(parts) != 2 or parts[0] not in ('both', 'public', 'keep'):
            raise ValueError('public_exclude.txt line %d: expected "<both|public|keep> <glob>", got %r' % (n, line))
        rules.append((parts[0], parts[1]))
    return rules


def matches(name, glob):
    return fnmatch.fnmatchcase(name.lower(), glob.lower())


def unmatched(names, rules):
    return [(s, g) for s, g in rules if not any(matches(n, g) for n in names)]


def kept(names, rules, build):
    scopes = SCOPES[build]
    def left_out(name):
        if any(s == 'keep' and matches(name, g) for s, g in rules):
            return False
        return any(s in scopes and matches(name, g) for s, g in rules)
    return [n for n in names if not left_out(n)]


def main(argv, mod=MOD):
    if len(argv) != 3 or argv[1] not in SCOPES:
        print('usage: python tools/feature_list.py <public|twin> <response file>')
        return 2
    build, out = argv[1], pathlib.Path(argv[2])
    try:
        rules = parse_rules((mod / 'public_exclude.txt').read_text(encoding='utf-8'))
    except ValueError as e:
        print('feature_list: %s' % e)
        return 1
    names = sorted(p.name for p in (mod / 'src' / 'features').glob('*.c'))
    stale = unmatched(names, rules)
    if stale:
        for scope, glob in stale:
            print('feature_list: public_exclude.txt rule "%s %s" matches no file in src\\features' % (scope, glob))
        return 1
    keep = kept(names, rules, build)
    out.write_text(''.join('src\\features\\%s\n' % n for n in keep), encoding='ascii')
    print('feature_list: %s build compiles %d of %d feature sources (%s)' % (build, len(keep), len(names), out))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
