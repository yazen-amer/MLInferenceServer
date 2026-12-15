"""Prepare a pretrained model and independent PyTorch reference logits.

Fixtures are generated RGB patterns, not an accuracy-evaluation dataset.
Nothing is downloaded by the serving process.
"""
import argparse
import hashlib
import json
import platform
import subprocess
from pathlib import Path

import numpy as np
import onnx
import torch
import torchvision
from torchvision.models import ResNet18_Weights, resnet18


def sha256(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    out = args.output
    out.mkdir(parents=True, exist_ok=True)
    torch.set_num_threads(1)
    torch.manual_seed(2026)
    weights = ResNet18_Weights.IMAGENET1K_V1
    model = resnet18(weights=weights).eval()
    # Export with B=2 so the symbolic batch dimension is not specialised to 1.
    example = torch.zeros(2, 3, 224, 224)
    torch.onnx.export(
        model, (example,), out / 'resnet18.onnx',
        input_names=['images'], output_names=['logits'],
        dynamic_shapes={'x': {0: torch.export.Dim('batch', min=1, max=16)}},
        opset_version=18, dynamo=True, external_data=False,
    )
    graph = onnx.load(out / 'resnet18.onnx')
    onnx.checker.check_model(graph)
    rng = np.random.default_rng(2026)
    rgb = [np.zeros((3, 224, 224), dtype=np.float32),
           np.ones((3, 224, 224), dtype=np.float32),
           rng.random((3, 224, 224), dtype=np.float32)]
    ramp = np.linspace(0, 1, 224, dtype=np.float32)
    rgb.append(np.broadcast_to(ramp, (3, 224, 224)).copy())
    mean = np.array([.485, .456, .406], dtype=np.float32)[:, None, None]
    std = np.array([.229, .224, .225], dtype=np.float32)[:, None, None]
    for index, pixels in enumerate(rgb):
        tensor = torch.from_numpy(((pixels - mean) / std)[None].copy())
        with torch.inference_mode():
            logits = model(tensor).numpy()
        tensor.numpy().astype('<f4').tofile(out / f'input-{index}.bin')
        logits.astype('<f4').tofile(out / f'expected-{index}.bin')
    (out / 'labels.json').write_text(json.dumps(weights.meta['categories']))
    # A valid ONNX graph with the wrong contract exercises startup rejection.
    wrong = onnx.helper.make_model(onnx.helper.make_graph(
        [onnx.helper.make_node('Identity', ['images'], ['logits'])], 'wrong',
        [onnx.helper.make_tensor_value_info('images', onnx.TensorProto.FLOAT, [1, 2])],
        [onnx.helper.make_tensor_value_info('logits', onnx.TensorProto.FLOAT, [1, 2])]),
        opset_imports=[onnx.helper.make_opsetid('', 18)])
    wrong.ir_version = 10
    onnx.save(wrong, out / 'wrong-shape.onnx')
    weight_file = Path(torch.hub.get_dir()) / 'checkpoints/resnet18-f37072fd.pth'
    manifest = {
        'model': 'resnet18', 'weights': 'IMAGENET1K_V1',
        'weight_url': weights.url, 'weights_sha256': sha256(weight_file),
        'seed': 2026, 'input_layout': 'NCHW', 'input_dtype': 'little-endian float32',
        'single_input_shape': [1, 3, 224, 224], 'output_shape': [1, 1000],
        'normalization': {'mean': mean.flatten().tolist(), 'std': std.flatten().tolist()},
        'fixture_description': ['black RGB', 'white RGB', 'seeded uniform RGB', 'horizontal RGB ramp'],
        'reference': 'torchvision eval + torch.inference_mode, CPU float32',
        'python': platform.python_version(), 'torch': torch.__version__,
        'torchvision': torchvision.__version__, 'onnx': onnx.__version__,
        'files': {f.name: sha256(f) for f in sorted(out.iterdir())
                  if f.suffix in ('.onnx', '.bin') or f.name == 'labels.json'},
        'pip_freeze': subprocess.check_output(['pip', 'freeze'], text=True).splitlines(),
    }
    (out / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    print(json.dumps({'prepared': str(out), 'model_sha256': manifest['files']['resnet18.onnx']}))


if __name__ == '__main__':
    main()
