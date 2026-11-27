"""What a WL3_PUBLIC build was built from: its mode and version, the commit, and the uncommitted changes under mod/ as a
digest and as git status.

    python tools/buildinfo.py <public|twin> <build-source.txt>

The version is WL3_VERSION_STR. The digest is there because git status misses a further edit to an already-modified file.
"""
import hashlib, os, pathlib, subprocess, sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
STATUS_HEADER = 'status under mod/:'
KEYS = ('mode', 'version', 'commit', 'digest')


def git(*args, text=True):
    return subprocess.run(['git', '-C', str(ROOT), *args], capture_output=True, text=text, check=True).stdout


def tree():
    commit = git('rev-parse', 'HEAD').strip()
    status = git('status', '--short', '--', 'mod')
    digest = hashlib.sha256(git('diff', '--binary', 'HEAD', '--', 'mod', text=False))
    untracked = git('ls-files', '-z', '--others', '--exclude-standard', '--', 'mod', text=False).split(b'\0')
    for rel in sorted(r for r in untracked if r):
        digest.update(b'\0' + rel + b'\0' + (ROOT / rel.decode('utf-8')).read_bytes())
    return {'commit': commit, 'digest': digest.hexdigest(), 'status': status}


def render(mode, version, t):
    return ''.join('%s %s\n' % (k, v) for k, v in zip(KEYS, (mode, version, t['commit'], t['digest']))) + \
        STATUS_HEADER + '\n' + t['status']


def parse(text):
    lines = text.splitlines()
    if len(lines) < len(KEYS) + 1 or lines[len(KEYS)] != STATUS_HEADER:
        raise ValueError('not a build-source.txt')
    info = {}
    for key, line in zip(KEYS, lines):
        name, _, value = line.partition(' ')
        if name != key:
            raise ValueError('build-source.txt: expected %s, got %r' % (key, line))
        info[key] = value
    info['status'] = ''.join(line + '\n' for line in lines[len(KEYS) + 1:])
    return info


def main(argv):
    if len(argv) != 3 or argv[1] not in ('public', 'twin'):
        print('usage: python tools/buildinfo.py <public|twin> <build-source.txt>')
        return 2
    try:
        t = tree()
    except (OSError, subprocess.CalledProcessError) as e:
        print('buildinfo: git failed: %s' % e)
        return 1
    pathlib.Path(argv[2]).write_text(render(argv[1], os.environ.get('WL3_VERSION_STR', ''), t), encoding='utf-8')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
