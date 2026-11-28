"""Hash firmware inputs and explicit OS variant; excludes all build outputs."""
import hashlib
import sys
from pathlib import Path

h = hashlib.sha256()
h.update(" ".join(sys.argv[1:]).encode())
for path in sorted([Path("Makefile"), Path("docker/Dockerfile"),
                    *(p for p in Path("firmware").rglob("*") if p.is_file()
                      and not any(part.startswith("build") for part in p.parts))]):
    h.update(path.as_posix().encode()+b"\0"+hashlib.sha256(path.read_bytes()).digest())
print(h.hexdigest()[:16])
