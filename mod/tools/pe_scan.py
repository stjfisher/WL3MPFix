"""Reading GameAssembly.dll for the build-time site scans: its sections, its .pdata functions, a linear sweep of one of
them, every confirmed rel32 call or jump into a set of targets, and re/allmethods.tsv's method names and parameter types.
Also the DLLs a built version.dll imports."""
import bisect, re, struct
try:
    import capstone
except ImportError:  # the plain python the release scripts run has no capstone; only WL3_CAPSTONE_PY does
    capstone = None

BASE = 0x180000000
md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64) if capstone else None


class Image:
    def __init__(self, data):
        self.data = data
        pe = struct.unpack_from('<I', data, 0x3C)[0]
        count = struct.unpack_from('<H', data, pe + 6)[0]
        optional = struct.unpack_from('<H', data, pe + 20)[0]
        opt = self.opt = pe + 24
        self.sections, self.executable, at = [], set(), opt + optional
        for _ in range(count):
            name = data[at:at + 8].rstrip(b'\0').decode()
            vsize, va, rawsize, rawptr = struct.unpack_from('<IIII', data, at + 8)
            self.sections.append((name, va, vsize, rawptr, rawsize))
            if struct.unpack_from('<I', data, at + 36)[0] & 0x20000000:  # IMAGE_SCN_MEM_EXECUTE
                self.executable.add(name)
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
            if md is None:
                raise ImportError('pe_scan: Image.sweep needs the capstone module')
            o = self.offset(f[0])
            self.swept[f] = [(ins.address - BASE, ins.size, ins.mnemonic, ins.op_str) for ins in md.disasm(self.data[o:o + (f[1] - f[0])], BASE + f[0])]
        return self.swept[f]

    def confirmed(self, site):
        """The call or jmp a linear sweep of the site's .pdata function decodes at site, as (mnemonic, target RVA), or None."""
        f = self.function_of(site)
        for a, size, mnemonic, op_str in self.sweep(f) if f else ():
            if a > site:
                return None
            if a == site:
                return (mnemonic, int(op_str, 16) - BASE) if mnemonic in ('call', 'jmp') and op_str.startswith('0x') else None
        return None

    def pointers(self, rva):
        """How many times the RVA's VA appears in the file as an 8-byte pointer."""
        return self.data.count(struct.pack('<Q', BASE + rva))

    def section_of(self, file_offset):
        for name, va, vsize, rawptr, rawsize in self.sections:
            if rawptr <= file_offset < rawptr + rawsize:
                return name
        return None

    def imports(self):
        """The DLL names in the import directory (data directory 1, 20-byte descriptors, name RVA at +12) and the
        delay-import directory (13, 32-byte descriptors, name RVA at +4), in table order."""
        names = []
        for index, stride, name_at in ((1, 20, 12), (13, 32, 4)):
            rva = struct.unpack_from('<I', self.data, self.opt + 112 + 8 * index)[0]
            o = self.offset(rva) if rva else None
            while o is not None:
                name = struct.unpack_from('<I', self.data, o + name_at)[0]
                if not name:
                    break
                n = self.offset(name)
                names.append(self.data[n:self.data.index(b'\0', n)].decode('latin-1'))
                o += stride
        return names


def branches(image, targets):
    """Every rel32 call or jump into a target RVA that a linear sweep of its .pdata function confirms: (site, kind, target)."""
    found = []
    for va, raw in image.code():
        for m in re.finditer(rb'(?=([\xe8\xe9])(....))', raw, re.S):
            dest = va + m.start() + 5 + struct.unpack('<i', m.group(2))[0]
            if dest in targets:
                site = va + m.start()
                hit = image.confirmed(site)
                if hit and hit[1] == dest:
                    found.append((site, hit[0], dest))
    return found


def method_names(path):
    """re/allmethods.tsv: {RVA: set of method names} and the sorted start RVAs."""
    names = {}
    for line in path.read_text(encoding='utf-8').splitlines():
        a, n, _ = line.split('\t', 2)
        names.setdefault(int(a, 16), set()).add(n)
    return names, sorted(names)


def label(name, signature):
    """A method name with its parameter types from its re/allmethods.tsv signature (__this and the MethodInfo dropped, the
    IL2CPP object suffix and pointer removed), e.g. CameraManager$$Snap(Pc,bool,bool)."""
    params = signature[signature.index('(') + 1:signature.rindex(')')].strip()
    types = []
    for param in params.split(', ') if params else ():
        kind, _, arg = param.rpartition(' ')
        kind = kind.replace('const ', '').rstrip('*').strip()
        if arg == '__this' or kind.startswith('MethodInfo'):
            continue
        types.append(kind[:-2] if kind.endswith('_o') else kind)
    return '%s(%s)' % (name, ','.join(types))


def method_labels(path):
    """re/allmethods.tsv: {RVA: {method name: label}}, the label of a name's first signature at that RVA."""
    labels = {}
    for line in path.read_text(encoding='utf-8').splitlines():
        a, n, signature = line.split('\t', 2)
        labels.setdefault(int(a, 16), {}).setdefault(n, label(n, signature))
    return labels


def containing(names, starts, rva):
    """The alphabetically first name at the start of the method containing rva."""
    i = bisect.bisect_right(starts, rva) - 1
    return sorted(names[starts[i]])[0] if i >= 0 else '?'
