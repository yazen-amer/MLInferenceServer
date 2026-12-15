"""Fetch a checksum-pinned official Linux CPU release, with safe extraction."""
import hashlib
import json
import pathlib
import sys
import tarfile
import tempfile
import urllib.request

config = json.loads(pathlib.Path(sys.argv[1]).read_text())['onnxruntime']
destination = pathlib.Path(sys.argv[2])
with tempfile.TemporaryDirectory() as tmp:
    archive = pathlib.Path(tmp) / 'ort.tgz'
    urllib.request.urlretrieve(config['url'], archive)
    actual = hashlib.sha256(archive.read_bytes()).hexdigest()
    if actual != config['sha256']:
        raise SystemExit('ONNX Runtime checksum mismatch')
    with tarfile.open(archive) as bundle:
        root = pathlib.Path(tmp) / 'extract'
        bundle.extractall(root, filter='data')
    unpacked, = root.iterdir()
    unpacked.rename(destination)
print(f"Verified ONNX Runtime {config['version']}: {actual}")
