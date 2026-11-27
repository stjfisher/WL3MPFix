"""Audit every linked hook with capstone; catches omitted fixups, split instructions and a stolen call other than a final
call rel32. Invoked by build.bat. The C verifier exposes static declarations, never executes game code.
--self-test runs the stolen-call check on fabricated windows and the row audit on fabricated hook rows (run_tests.bat).
"""
import json, os, pathlib, subprocess, sys
from capstone import CS_GRP_CALL
from hookgen import decode, BASE
root=pathlib.Path(__file__).resolve().parents[1]
bindir=pathlib.Path(os.environ.get('WL3_BIN') or root/'bin')

def stolen_call_error(ins,end):
    """The engine returns only a final call rel32's callee into the game function (wl3_build_hook_at); the callee of any
    other call in the stolen bytes returns into the trampoline, which has no unwind data."""
    for k,i in enumerate(ins):
        final=k==len(ins)-1 and i.address+i.size==end
        if i.group(CS_GRP_CALL) and not (final and i.size==5 and i.bytes[0]==0xE8):
            return 'stolen `%s %s` at +%d is a call other than a final call rel32'%(i.mnemonic,i.op_str,i.address-ins[0].address)
    return None

def audit_row(row):
    """One manifest row against its disassembly: the failure, or None."""
    try:
        expected=bytes.fromhex(row['expected'])
        is_hook=row['stolen']!=0
        minimum=row['stolen'] if is_hook else len(expected)
        ins,stolen,fix=decode(expected,BASE+row['rva'],minimum,relocate=is_hook)
        if stolen!=minimum:return 'stolen length splits an instruction'
        types={'WL3_RIP32':0,'WL3_REL32':1,'WL3_REL8':2}
        actual=sorted([o,e,types[k]] for o,e,k in fix)
        declared=sorted(f for f in row['fixups'] if f[0]<stolen)
        if is_hook and actual!=declared:return 'fixups differ from disassembly: %r != %r'%(declared,actual)
        if not is_hook and any(f not in actual for f in declared):return 'patch fixup is not a decoded relative operand'
        return stolen_call_error(ins,BASE+row['rva']+stolen) if is_hook else None
    except ValueError as e:
        return str(e)

def self_test():
    va=BASE+0x1000
    cases=[('a final call rel32','e800100000',None),
           ('two instructions and a final call rel32','33d2488bcbe800100000',None),
           ('no call','40534883ec20',None),
           ('a call rel32 before the last instruction','e80010000083c002','is a call other than'),
           ('a final call qword [rip+x]','ff1500100000','is a call other than'),
           ('a final call rax','488bc1ffd0','is a call other than'),
           ('a final call [rax+10h]','488b01ff5010','is a call other than')]
    rows=[('a hook row stealing a final call rel32',{'rva':0x1000,'expected':'e800100000'+'90'*11,'stolen':5,'fixups':[[1,5,1]]},None),
          ('a hook row stealing mov rax,rcx; call rax',{'rva':0x1000,'expected':'488bc1ffd0'+'90'*11,'stolen':5,'fixups':[]},'is a call other than')]
    bad=[]
    for what,code,expected in cases:
        data=bytes.fromhex(code)
        ins,stolen,fix=decode(data,va,len(data))
        error=stolen_call_error(ins,va+stolen)
        if (error is None)!=(expected is None) or (expected is not None and expected not in error):
            bad.append('%s: %s'%(what,error or 'passes'))
    for what,row,expected in rows:
        error=audit_row(row)
        if (error is None)!=(expected is None) or (expected is not None and expected not in error):
            bad.append('%s: %s'%(what,error or 'passes'))
    for line in bad:print('FAIL manifest stolen-call self-test: '+line)
    if not bad:print('PASS manifest stolen-call self-test: the check passes %s and fails %s'%(
        '; '.join(c[0] for c in cases+rows if c[2] is None),'; '.join(c[0] for c in cases+rows if c[2] is not None)))
    return 1 if bad else 0

if '--self-test' in sys.argv:sys.exit(self_test())
rows=json.loads(subprocess.check_output([str(bindir/'test_verify.exe'),'--manifest'],text=True))
failed=False
for row in rows:
    error=audit_row(row)
    if error:
        print('FAIL capstone manifest RVA 0x%X: %s'%(row['rva'],error));failed=True
    else:
        decoded=row['stolen'] or len(bytes.fromhex(row['expected']))
        print('PASS capstone manifest RVA 0x%X (%s, %d decoded bytes, %d declared fixups)'%(row['rva'],'hook' if row['stolen'] else 'patch',decoded,
                                                                                      sum(1 for f in row['fixups'] if f[0]<decoded)))
sys.exit(1 if failed else 0)
