"""Make tools/ importable for the test suite."""
import sys
from pathlib import Path
_ROOT = Path(__file__).resolve().parent.parent
for entry in (_ROOT, _ROOT / "tools"):
    if str(entry) not in sys.path: sys.path.insert(0, str(entry))
