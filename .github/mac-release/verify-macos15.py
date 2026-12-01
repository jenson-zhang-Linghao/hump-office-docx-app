import os
import plistlib
import re
import subprocess
import sys
import tempfile
import time
from pathlib import Path

app, demo = map(lambda value: Path(value).resolve(), sys.argv[1:])
contents = app / "Contents"
executable = contents / "MacOS/HumpWord"
with (contents / "Info.plist").open("rb") as stream:
    metadata = plistlib.load(stream)
assert metadata["LSMinimumSystemVersion"] == "15.0", metadata
assert metadata["CFBundleShortVersionString"] == "0.1.0"
assert (contents / "PlugIns/platforms/libqcocoa.dylib").is_file()
assert (contents / "Resources/ThirdPartyNotices/qtbase/LICENSES/LGPL-3.0-only.txt").is_file()
subprocess.run(["codesign", "--verify", "--deep", "--strict", str(app)], check=True)

def load_commands(binary):
    return subprocess.check_output(["otool", "-arch", "arm64", "-l", str(binary)], text=True)

checked = 0
for binary in [executable, *(contents / "Frameworks").rglob("*"), *(contents / "PlugIns").rglob("*")]:
    if binary.is_symlink() or not binary.is_file():
        continue
    with binary.open("rb") as stream:
        if stream.read(4) not in (b"\xcf\xfa\xed\xfe", b"\xca\xfe\xba\xbe", b"\xca\xfe\xba\xbf"):
            continue
    assert "arm64" in subprocess.check_output(["lipo", "-archs", str(binary)], text=True).split(), binary
    commands = load_commands(binary)
    minimum = re.search(r"^\s*minos\s+(\S+)", commands, re.M)
    assert minimum and tuple(map(int, minimum[1].split("."))) <= (15, 0), (binary, minimum)
    dependencies = re.findall(r"^\s+(?:name|path) (/\S+)", commands, re.M)
    assert all(path.startswith(("/usr/lib/", "/System/Library/")) for path in dependencies), (binary, dependencies)
    checked += 1
assert checked > 5, checked
assert re.search(r"(?m)^\s*minos\s+15\.0$", load_commands(executable))

with tempfile.TemporaryDirectory(prefix="humpword-test-home-") as scratch:
    log = Path(scratch) / "launch.log"
    environment = {
        "HOME": scratch, "CFFIXED_USER_HOME": scratch, "PATH": "/usr/bin:/bin",
        "TMPDIR": os.environ.get("TMPDIR", "/tmp"),
        "QT_QPA_PLATFORM": "cocoa", "DYLD_PRINT_LIBRARIES": "1",
    }
    with log.open("w") as output:
        process = subprocess.Popen([str(executable), str(demo)], stdin=subprocess.DEVNULL,
                                   stdout=output, stderr=subprocess.STDOUT, cwd=app.parent, env=environment)
        try:
            time.sleep(4)
            assert process.poll() is None, log.read_text(errors="replace")[-6000:]
            result = log.read_text(errors="replace")
            assert "libqcocoa.dylib" in result, result[-6000:]
            assert "Contents/Frameworks/QtCore.framework" in result, result[-6000:]
            assert "Could not load the Qt platform plugin" not in result and "Library not loaded" not in result
        finally:
            if process.poll() is None:
                process.terminate()
                process.wait(timeout=10)
print(f"Verified {checked} Mach-O binaries, bundled frameworks, code signature, and Cocoa document launch.")
