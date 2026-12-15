"""Verify the minimal runtime through Docker's published host port."""
import argparse
import array
import datetime
import json
from pathlib import Path
import time
import urllib.error
import urllib.request


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--url', default='http://127.0.0.1:8081')
    parser.add_argument('--models', type=Path, default=Path('models/generated'))
    parser.add_argument('--output', type=Path)
    args = parser.parse_args()
    deadline = time.monotonic() + 30
    while True:
        try:
            with urllib.request.urlopen(args.url + '/readyz', timeout=3) as response:
                assert json.load(response)['status'] == 'ready'
            break
        except (OSError, ValueError, urllib.error.URLError):
            if time.monotonic() >= deadline:
                raise
            time.sleep(.1)
    with urllib.request.urlopen(args.url + '/v1/model', timeout=3) as response:
        metadata = json.load(response)
    expected = array.array('f')
    expected.frombytes((args.models / 'expected-2.bin').read_bytes())
    top = sorted(range(1000), key=lambda i: (-expected[i], i))[:5]
    request = urllib.request.Request(args.url + '/v1/models/resnet18/infer',
        data=(args.models / 'input-2.bin').read_bytes(),
        headers={'Content-Type': 'application/octet-stream'})
    with urllib.request.urlopen(request, timeout=15) as response:
        body = json.load(response)
        assert response.status == 200
    assert [item['class_id'] for item in body['predictions']] == top
    assert all(abs(item['logit'] - expected[index]) < 1e-3
               for item, index in zip(body['predictions'], top))
    evidence = {'captured_utc': datetime.datetime.now(datetime.timezone.utc).isoformat(),
        'path': 'host loopback -> Docker published port -> minimal runtime image',
        'passed': True, 'metadata': metadata, 'response': body,
        'note': 'One functional request, not a performance measurement.'}
    if args.output:
        args.output.write_text(json.dumps(evidence, indent=2) + '\n')
    print(json.dumps(evidence, indent=2))


if __name__ == '__main__':
    main()
