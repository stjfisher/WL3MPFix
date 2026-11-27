"""Actual config/parser and image-admission regressions in the caller's isolated WL3_OUT."""
import os,pathlib,subprocess,struct,hashlib
root=pathlib.Path(__file__).resolve().parents[2]
out=pathlib.Path(os.environ.get('WL3_OUT',root/'mod')).resolve()
bin=out/'bin';cfg=out/'config-test';ini=cfg/'WL3MPFix.ini'
# A public build (mod/build.bat, WL3_PUBLIC=1) doesn't read DebugHooks or VerboseFeatureLog: they are unknown keys there.
marker=bin/'build-mode.txt'
public=marker.read_text(encoding='ascii').strip()=='public' if marker.exists() else os.environ.get('WL3_PUBLIC')=='1'
cases=[
 ('2-to-3','MaxPlayers=2\nMaxPlayers=3\n',(3,0,1,0)),
 ('3-to-2','MaxPlayers=3\nMaxPlayers=2\n',(2,0,1,0)),
 ('repeated','MaxPlayers=2\nMaxPlayers=3\nMaxPlayers=2\nMaxPlayers=3\n',(3,0,1,0)),
 ('valid-all','MaxPlayers=2\nDebugHooks=1\nLogLevel=debug\nVerboseFeatureLog=1\n',(2,0,2,0) if public else (2,1,2,1)),
 ('invalid-max','DebugHooks=1\nMaxPlayers=2\nMaxPlayers=4\nMaxPlayers=3\n',(3,0,1,0)),
 ('invalid-bool','MaxPlayers=2\nDebugHooks=true\n',(2,0,1,0) if public else (3,0,1,0)),
 ('invalid-level','MaxPlayers=2\nLogLevel=verbose\n',(3,0,1,0)),
 ('missing',None,(3,0,1,0)),
]
# Preserve a pre-existing fixture file even on an assertion failure.
previous=ini.read_bytes() if ini.exists() else None
try:
 for name,text,want in cases:
  if text is None:ini.unlink(missing_ok=True)
  else:ini.write_text(text,encoding='ascii')
  subprocess.run([str(cfg/'test_config.exe'),*(str(x) for x in want),name],check=True)
finally:
 if previous is None:ini.unlink(missing_ok=True)
 else:ini.write_bytes(previous)
subprocess.run([str(bin/'test_fail_closed.exe')],check=True)
data=pathlib.Path(os.environ.get('WL3_RE_DATA') or root)
assert data.is_absolute(),'WL3_RE_DATA must be an absolute path, not %s'%data
original=data/'re/GameAssembly.dll'
assert hashlib.sha256(original.read_bytes()).hexdigest().upper()=='CE258AAD55D18DEA2717F94E2BBA1315F87DCE67771D748EB1EDCFF587DA6E03'
# PE checksum is unguarded by site signatures, but still part of the exact supported file.
changed=bytearray(original.read_bytes());pe=struct.unpack_from('<I',changed,60)[0];changed[pe+24+64]^=1
fixture=out/'GameAssembly-h1-mismatch.dll';fixture.write_bytes(changed)
for path,mode in [(original,'supported'),(fixture,'mismatch'),(fixture,'mismatch-strict')]:
 subprocess.run([str(bin/'test_image_gate.exe'),str(path),mode],check=True)
print('PASS h1 config, fail-closed and exact-image regressions')
