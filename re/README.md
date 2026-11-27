# re/: game data for the build

The build and the tests check the mod's patch sites against data made from your own copy of the game. That data is
made from the game, so it is never part of this repository (`.gitignore` keeps it out). Make it once, as described in
`../BUILDING.md` ("Game data"):

- `re/GameAssembly.dll`: a byte-identical copy of the installed one (SHA-256
  `CE258AAD55D18DEA2717F94E2BBA1315F87DCE67771D748EB1EDCFF587DA6E03`, Steam 1.6.9).
- `dump/`: Il2CppDumper v6.7.46 output (`dump.cs`, `il2cpp.h`, `script.json`, `stringliteral.json`).
- `re/*.tsv`: written by `python re/make_re_tsv.py` from `dump/script.json`.

`re/redata.py` finds the data: in the repository itself, or under `WL3_RE_DATA` (an absolute path) if it's set.

## Expected hashes

For that `GameAssembly.dll`, `make_re_tsv.py` writes files with these SHA-256 values (with CRLF line endings, as
Python's text mode writes them on Windows):

| File | SHA-256 |
|---|---|
| `allmethods.tsv` | `70df969b541733f1efe166e7df439f0432f409c5e3404aa44550ef1ccd1ce980` |
| `sigs.tsv` | `7fcdf9a2c3ca72645b43d4ec2764710b106fec477496ac79c20ac94ba73fc44b` |
| `metatypes.tsv` | `b13897be316873cb1609d1698532ac2bd2ddd8b75df3732d674adf51192e93df` |
| `methods.tsv` | `b1a4d445defa3955ac12a989ce399def26ff6785e14fe749e4ed7caf42142c77` |
| `labels.tsv` | `257b21aeca796e69136985c213dc99a205a37b3cb726c009969ce41d42bca843` |

In PowerShell: `Get-FileHash re\*.tsv`.
