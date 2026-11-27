"""Offline hook declarations for the verified local GameAssembly (no runtime decoding).
Usage: python hookgen.py 'Type$$Method' --min 17 --id ping
Numeric targets are RVAs, or VAs >= 0x180000000. Requires capstone (run it with WL3_CAPSTONE_PY).
"""
import argparse, os, pathlib, struct, re, sys
from capstone import Cs, CS_ARCH_X86, CS_MODE_64, CS_GRP_JUMP, CS_GRP_CALL, CS_GRP_RET
from capstone.x86 import X86_OP_MEM, X86_OP_IMM, X86_REG_RIP
ROOT=pathlib.Path(__file__).resolve().parents[2]
RE_DATA=pathlib.Path(os.environ.get('WL3_RE_DATA') or ROOT)
if not RE_DATA.is_absolute():sys.exit('WL3_RE_DATA must be an absolute path, not %s' % RE_DATA)
RE_DIR=RE_DATA/'re'
BASE=0x180000000

def image():
    data=(RE_DIR/'GameAssembly.dll').read_bytes()
    pe=struct.unpack_from('<I',data,0x3c)[0]
    count=struct.unpack_from('<H',data,pe+6)[0]
    sec=pe+24+struct.unpack_from('<H',data,pe+20)[0]
    sections=[]
    for i in range(count):
        off=sec+40*i
        vs,va,rs,rp=struct.unpack_from('<IIII',data,off+8)
        sections.append((va,rs,rp))
    return data,sections

def decode(data,va,minlen,relocate=True):
    cs=Cs(CS_ARCH_X86,CS_MODE_64);cs.detail=True
    ins=[];total=0
    for i in cs.disasm(data,va):
        ins.append(i);total+=i.size
        if total>=minlen:break
        if i.group(CS_GRP_RET) or i.mnemonic in ('int3','ud2'):
            raise ValueError('function terminates before minimum stolen length')
    if total<minlen or total>128: raise ValueError('cannot decode requested length')
    boundaries={i.address for i in ins}
    fix=[]
    for i in ins:
        o=i.address-va
        if i.mnemonic in ('loop','loope','loopne','jrcxz','jecxz','xbegin'):
            raise ValueError('unsupported control flow: '+i.mnemonic)
        for operand in i.operands:
            if operand.type==X86_OP_MEM and operand.mem.base==X86_REG_RIP:
                if i.disp_size!=4:raise ValueError('RIP operand is not disp32')
                dest=i.address+i.size+i.disp
                if relocate and va<=dest<va+total:raise ValueError('RIP-relative data overlaps stolen code')
                fix.append((o+i.disp_offset,o+i.size,'WL3_RIP32'))
        if i.group(CS_GRP_CALL) or i.group(CS_GRP_JUMP):
            for operand in i.operands:
                if operand.type==X86_OP_IMM:
                    dest=operand.imm
                    if relocate and va<=dest<va+total and dest not in boundaries:raise ValueError('branch targets middle of instruction')
                    if i.imm_size==1:
                        if relocate and not va<=dest<va+total:raise ValueError('rel8 branch leaves stolen region; choose shorter prologue or longer minimum')
                        kind='WL3_REL8'
                    elif i.imm_size==4:kind='WL3_REL32'
                    else:raise ValueError('unsupported relative operand')
                    fix.append((o+i.imm_offset,o+i.size,kind))
    return ins,total,fix

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('target');p.add_argument('--min',type=int,default=5);p.add_argument('--id',default='generated');p.add_argument('--expect',type=int,default=16)
    args=p.parse_args()
    if not re.fullmatch('[A-Za-z_][A-Za-z_0-9]*',args.id):p.error('invalid C identifier')
    rows=[]
    for line in (RE_DIR/'allmethods.tsv').read_text(encoding='utf8').splitlines():
        a,n,s=line.split('\t',2);rows.append((int(a,16),n,s))
    if args.target.startswith('0x'):
        rva=int(args.target,16);rva=rva-BASE if rva>=BASE else rva
    else:
        hits={a for a,n,s in rows if n==args.target}
        if len(hits)!=1:p.error('target missing or has multiple RVAs')
        rva=hits.pop()
    data,sections=image()
    hit=[(va,rs,rp) for va,rs,rp in sections if va<=rva<va+rs]
    if len(hit)!=1:p.error('target not file backed')
    va,rs,rp=hit[0];code=data[rp+rva-va:rp+min(rva-va+256,rs)]
    try:ins,stolen,fix=decode(code,BASE+rva,max(5,args.min))
    except ValueError as e:p.error(str(e))
    # Extra verification bytes are exact, so they need no relocation entries.
    length=max(stolen,min(args.expect,len(code)))
    names=[(n,s) for a,n,s in rows if a==rva]
    print('/* RVA 0x%X; %d alias(es) share this address. Audit all callers before hooking.'%(rva,len(names)))
    for n,s in names[:12]:print(' * '+s)
    for i in ins:print(' * %X  %-32s %s %s'%(i.address-BASE,i.bytes.hex(' '),i.mnemonic,i.op_str))
    print(' */')
    ident=args.id
    print('static const unsigned char %s_expected[] = {%s};'%(ident,','.join('0x%02x'%b for b in code[:length])))
    print('static const unsigned char %s_mask[] = {%s};'%(ident,','.join('1' for _ in range(length))))
    if fix:
        print('static const wl3_fixup %s_fixups[] = {'%ident)
        for o,e,k in fix: print('    {%d, %d, %s},'%(o,e,k))
        print('};')
    f='%s_fixups, WL3_COUNT(%s_fixups)'%(ident,ident) if fix else 'NULL, 0'
    print('/* Define %s_detour and an exactly typed %s_original before this table. */'%(ident,ident))
    print('static const wl3_hook %s_hook = {\n    {"%s", 0x%X, %s_expected, %s_mask, sizeof(%s_expected), %s},\n    %d, (void *)%s_detour, &%s_original\n};'%(ident,args.target,rva,ident,ident,ident,f,stolen,ident,ident))
if __name__=='__main__':main()
