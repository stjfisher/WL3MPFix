"""Usage: python make_re_tsv.py [<dump/script.json> <out dir>]
Writes the five re/*.tsv files. Without arguments it reads dump/script.json and writes re/ under the RE data root
(WL3_RE_DATA, else this repo)."""
# The output must match the existing TSVs byte for byte, CRLF from text mode on Windows included (the Ghidra
# project and the earlier decompiles were made from them), so don't tidy san() or the dedupe loops.
import json, os, re, sys
if len(sys.argv) not in (1, 3):
    sys.exit(__doc__)
if len(sys.argv) == 3:
    src, out = sys.argv[1:]
else:
    import redata
    src, out = os.path.join(redata.ROOT, 'dump', 'script.json'), redata.RE_DIR
d = json.load(open(src, encoding='utf-8'))
def san(s):
    s = re.sub(r'[^A-Za-z0-9_$.<>,\[\]`]', '_', s)
    return s[:200]
seen = set()
with open(os.path.join(out, 'methods.tsv'), 'w', encoding='utf-8') as f:
    for m in d['ScriptMethod']:
        a = m['Address']
        if a in seen: continue
        seen.add(a)
        f.write('%x\t%s\n' % (a, san(m['Name'])))
with open(os.path.join(out, 'labels.tsv'), 'w', encoding='utf-8') as f:
    for m in d['ScriptMetadata']:
        f.write('%x\t%s\n' % (m['Address'], san(m['Name'])))
    for m in d['ScriptMetadataMethod']:
        f.write('%x\t%s\n' % (m['Address'], san(m['Name'])))
    for m in d['ScriptString']:
        f.write('%x\tStr_%s\n' % (m['Address'], san(m['Value'])[:60]))
with open(os.path.join(out, 'allmethods.tsv'), 'w', encoding='utf-8') as f:
    for m in d['ScriptMethod']:
        f.write('%x\t%s\t%s\n' % (m['Address'], m['Name'], m['Signature']))
with open(os.path.join(out, 'metatypes.tsv'), 'w', encoding='utf-8') as f:
    for m in d['ScriptMetadata']:
        if m.get('Signature'):
            f.write('%x\t%s\n' % (m['Address'], m['Signature']))
seen = set()
with open(os.path.join(out, 'sigs.tsv'), 'w', encoding='utf-8') as f:
    for m in d['ScriptMethod']:
        a = m['Address']
        if a in seen: continue
        seen.add(a)
        f.write('%x\t%s\n' % (a, m['Signature'].rstrip(';')))
