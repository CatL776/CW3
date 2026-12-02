from pathlib import Path
import hashlib
import json
import os
import shutil
import subprocess
import tempfile

root = Path(__file__).resolve().parent.parent
project = root / 'cw3'
compiler = os.environ.get('CXX', 'g++-14')
binary = Path('/tmp/cw3-inspect-config')

# 1.2：只链接原有配置模块，不复制或修改解析器，因此无需图形显示环境。
subprocess.run([
    compiler, '-std=c++23', '-Wall', '-Wextra', '-Wpedantic', '-Werror',
    '-I', str(project / 'cw3'), '-I', str(project / 'vmlib/include'),
    '-I', str(project / 'support/include'),
    '-isystem', str(project / 'third_party/glaze/include'),
    str(root / 'work/inspect_config.cpp'), str(project / 'cw3/runconfig.cpp'),
    str(project / 'support/error.cpp'), '-lstdc++exp', '-o', str(binary),
], cwd=project, check=True)
print('Built /tmp/cw3-inspect-config (warnings treated as errors)', flush=True)

def run(*args, success=True, cwd=project):
    result = subprocess.run([str(binary), *args], cwd=cwd, text=True, capture_output=True, timeout=20)
    if (result.returncode == 0) != success:
        raise AssertionError(f'Unexpected exit code: {args}\n{result.stdout}\n{result.stderr}')
    return result

def fields(result):
    return dict(line.split('=', 1) for line in result.stdout.splitlines())

def expect(actual, expected):
    for key, value in expected.items():
        if actual.get(key) != value:
            raise AssertionError(f'{key}: expected {value!r}, got {actual.get(key)!r}')

default = fields(run())
expect(default, {
    'window.width': '1280', 'window.height': '720', 'camera.fov': '60',
    'camera.near': '0.3', 'camera.far': '300', 'camera.file': '(none)',
    'scene.obj': 'assets/cw3/parlahti.obj', 'scene.instances': '3',
    'scene.lights': '4', 'features.skybox': 'true',
})
assert default == fields(run('--scene=assets/cw3/default.scene'))
print('PASS 1/8: default scene and explicit default scene agree', flush=True)

alternate = fields(run('--scene=assets/cw3/texquad.scene'))
expect(alternate, {
    'scene.obj': 'assets/cw3/quad.obj', 'scene.ambient': '1,1,1',
    'scene.sunColor': '0,0,0', 'scene.instances': '0', 'scene.lights': '0',
    'features.skybox': 'false', 'features.reflections': 'false',
})
print('PASS 2/8: --scene switches model, lighting, instances and features', flush=True)

# 1.2：独立场景改变窗口和相机参数，确认程序读取配置而非写死默认值。
with tempfile.TemporaryDirectory(prefix='cw3-config-') as temporary:
    custom = Path(temporary) / 'custom.scene'
    text = (project / 'assets/cw3/default.scene').read_text()
    for old, new in [
        ('initialWidth: 1280', 'initialWidth: 800'),
        ('initialHeight: 720', 'initialHeight: 600'),
        ('fov: 60', 'fov: 37'), ('nearDist: 0.3', 'nearDist: 0.2'),
        ('farDist: 300', 'farDist: 550'),
    ]:
        assert old in text
        text = text.replace(old, new, 1)
    custom.write_text(text)
    configured = fields(run(f'--scene={custom}'))
    expect(configured, {
        'window.width': '800', 'window.height': '600',
        'camera.fov': '37', 'camera.near': '0.2', 'camera.far': '550',
    })
    print('PASS 3/8: custom scene controls window and camera parameters', flush=True)

    overridden = fields(run('--geometry=960x540', f'--scene={custom}'))
    expect(overridden, {'window.width': '960', 'window.height': '540', 'camera.fov': '37'})
    assert overridden == fields(run(f'--scene={custom}', '--geometry=960x540'))
    print('PASS 4/8: CLI geometry overrides YAML regardless of argument order', flush=True)

    help_result = run('--help', cwd=Path(temporary))
    assert 'Synopsis:' in help_result.stdout
    for option in ['scene', 'camera', 'geometry']:
        assert option in help_result.stdout
    print('PASS 5/8: --help exits successfully without loading a scene or opening a window', flush=True)

    bad_scene = Path(temporary) / 'bad.scene'
    bad_scene.write_text('window:\n  initialWidth: wrong\n')
    assert 'Error parsing YAML' in run(f'--scene={bad_scene}', success=False).stderr
    assert 'Unable to load scene' in run(f'--scene={temporary}/missing.scene', success=False).stderr
    print('PASS 6/8: missing and malformed scenes report errors', flush=True)

camera = fields(run('--scene=assets/cw3/texquad.scene', '--camera=assets/cw3/hut1280x720.camera'))
expect(camera, {'camera.file': 'assets/cw3/hut1280x720.camera', 'scene.obj': 'assets/cw3/quad.obj'})
assert 'Unrecognized flag' in run('--unknown', success=False).stderr
assert 'not valid for --geometry' in run('--geometry=wrong', success=False).stderr
print('PASS 7/8: camera flag is preserved and invalid CLI options are rejected', flush=True)

# 1.2：核对修改前的哈希，确保课程禁止改动的配置文件保持原样。
baseline = json.loads((root / 'work/runconfig_1_2_baseline.json').read_text())
for relative, expected_hash in baseline.items():
    actual_hash = hashlib.sha256((project / relative).read_bytes()).hexdigest()
    assert actual_hash == expected_hash, f'Protected file changed: {relative}'
print('PASS 8/8: runconfig.hpp/.cpp remain unchanged', flush=True)
print('ALL 1.2 CHECKS PASSED')
