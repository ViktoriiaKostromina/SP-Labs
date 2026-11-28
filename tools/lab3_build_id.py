"""Identify build inputs independently of report edits and Git metadata."""
import hashlib
from pathlib import Path

h = hashlib.sha256()
for path in sorted([Path("Makefile"), Path("docker/Dockerfile"),
                    *(p for p in Path("firmware").rglob("*") if p.is_file() and "build" not in p.parts)]):
    h.update(path.as_posix().encode() + b"\0" + hashlib.sha256(path.read_bytes()).digest())
print(h.hexdigest()[:16])
