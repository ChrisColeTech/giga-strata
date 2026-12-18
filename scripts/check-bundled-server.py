"""Check the actual packaged server without downloading a model or requiring a GPU."""
import re
import argparse
import struct
import subprocess
import sys
import tempfile
from pathlib import Path


def string(value):
    return struct.pack("<Q", len(value)) + value


parser = argparse.ArgumentParser()
parser.add_argument("server", type=Path)
parser.add_argument("--static", action="store_true", help="CUDA runner without the NVIDIA driver")
args = parser.parse_args()
server = args.server.resolve()
pin = Path(__file__).with_name("server-release.txt").read_text().strip()
metadata = (server.parent / "BUILD_INFO.txt").read_text()
commit = re.search(r"^commit: ([0-9a-f]{40})$", metadata, re.M)
if not commit or pin != "llama-server-" + commit[1][:12]:
    sys.exit(f"Wrong server for {pin}: {metadata}")

features = (b"--moe-hot", b"--moe-cache-mib", b"STRATA_MOE_RAM_MIB")
if args.static:
    # CUDA VMM builds link the NVIDIA driver, absent on GitHub-hosted runners.
    binary = server.read_bytes()
    for marker in (*features, b"unsupported NemoChonk router bias space"):
        if marker not in binary:
            sys.exit(f"{pin} missing {marker.decode()}")
    print(f"{pin}: verified compiled NemoChonk and Strata feature markers")
    sys.exit(0)

# A header-only GGUF must get past architecture dispatch and fail at the
# first required hyperparameter. A stale binary rejects the architecture.
with tempfile.TemporaryDirectory() as tmp:
    model = Path(tmp) / "probe.gguf"
    header = struct.pack("<4sIQQ", b"GGUF", 3, 0, 1)
    entry = string(b"general.architecture") + struct.pack("<I", 8) + string(b"nemochonk")
    model.write_bytes((header + entry).ljust(128, b"\0"))
    run = subprocess.run([server, "-m", model, "--host", "127.0.0.1", "--port", "0",
                          "-ngl", "0", "--fit", "off"], stdout=subprocess.PIPE,
                         stderr=subprocess.STDOUT, timeout=60)
    if run.returncode != 1 or b"key not found in model: nemochonk.context_length" not in run.stdout:
        sys.exit(run.stdout.decode(errors="replace"))

help_text = subprocess.check_output([server, "--help"], stderr=subprocess.STDOUT, timeout=60)
for feature in features:
    if feature not in help_text:
        sys.exit(f"{pin} missing {feature.decode()}")
print(f"{pin}: verified NemoChonk loader, hot experts and RAM budget")
