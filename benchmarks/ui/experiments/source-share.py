"""Count first-party framework source lines, including comments and blanks."""
import collections
import json
from pathlib import Path
import subprocess
import sys

root = Path(__file__).resolve().parents[3]
paths = ['naxui.n', 'core', 'desktop', 'gpu', 'headless', 'native', 'web', 'webview']
rev = sys.argv[1] if len(sys.argv) > 1 else None


def git(*args):
    return subprocess.check_output(['git', '-C', root, *args])


listing = (git('ls-tree', '-r', '-z', '--name-only', rev, '--', *paths) if rev else
           git('ls-files', '-z', '--cached', '--others', '--exclude-standard', '--', *paths))
counts = collections.Counter()
kernels = {}
for name in filter(None, listing.decode().split('\0')):
    ext = Path(name).suffix
    if ext not in ('.n', '.x', '.c', '.h', '.cpp', '.m', '.mm'):
        continue
    data = git('show', f'{rev}:{name}') if rev else (root / name).read_bytes()
    lines = len(data.splitlines())
    counts[ext] += lines
    if ext == '.x':
        kernels[name] = lines
print(json.dumps({'revision': rev or 'worktree', 'lines': dict(sorted(counts.items())),
                  'xFiles': kernels}, indent=2))
