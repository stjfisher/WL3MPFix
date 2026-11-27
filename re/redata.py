"""The re/ scripts import this from their own folder, so they don't run under `python -I`."""
import os, sys

ROOT = os.environ.get("WL3_RE_DATA") or os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RE_DIR = os.path.join(ROOT, "re")
# The lock lives next to the project it guards, so worktrees sharing one WL3_RE_DATA take turns.
LOCK = os.path.join(RE_DIR, "decomp.lock")

# A relative WL3_RE_DATA would name different folders here (the caller's directory) and in the batch files (mod\).
if not os.path.isabs(ROOT) or not os.path.isfile(os.path.join(RE_DIR, "GameAssembly.dll")):
    sys.exit("RE data not found: no %s (WL3_RE_DATA must be an absolute path to the RE data root; see re/README.md)"
             % os.path.join(RE_DIR, "GameAssembly.dll"))
