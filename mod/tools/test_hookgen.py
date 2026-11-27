"""Decoder refusal/manifest regressions; synthetic code, no game modification."""
from hookgen import decode, BASE

def rejected(data, minimum, message):
    try:decode(bytes.fromhex(data),BASE,minimum)
    except ValueError:print('PASS hookgen refuses '+message)
    else:raise AssertionError(message)
rejected('eb 20 90 90 90',5,'external rel8')
rejected('e2 fe 90 90 90',5,'loop instruction')
rejected('c3 cc cc cc cc',5,'short terminal function')
rejected('eb 01 b8 00 00 00 00',7,'branch into middle of instruction')
rejected('8b 05 fa ff ff ff',6,'RIP data overlapping stolen bytes')
_,n,fix=decode(bytes.fromhex('48 89 5c 24 08 57 48 83 ec 20 80 3d a9 8f d0 02 00'),BASE,17)
assert n==17 and fix==[(12,17,'WL3_RIP32')]
print('PASS hookgen exact probe relocation')
