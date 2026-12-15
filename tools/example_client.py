"""Submit one prepared tensor; image preprocessing lives in prepare_model.py."""
import argparse
import json
import urllib.request
from pathlib import Path

parser = argparse.ArgumentParser()
parser.add_argument('tensor', type=Path)
parser.add_argument('--url', default='http://127.0.0.1:8081')
args = parser.parse_args()
request = urllib.request.Request(args.url + '/v1/models/resnet18/infer',
    data=args.tensor.read_bytes(), headers={'Content-Type': 'application/octet-stream'})
with urllib.request.urlopen(request, timeout=15) as response:
    print(json.dumps(json.load(response), indent=2))
