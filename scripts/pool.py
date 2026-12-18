#!/usr/bin/env python3
"""Submit this SDK's existing frontend to the shared, capability-selected pool."""
import importlib.util
import json
import os
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parent.parent
SDK = 'ue'
OUTPUTS = ['.native/artifacts', '.native/test-evidence', '.native/build', 'dist', 'ThirdParty/Android/maven', 'ThirdParty/Android/lib', 'ThirdParty/IOS/lib', 'ThirdParty/Android/bridge/build/outputs', 'ThirdParty/Android/bridge/build/reports', 'ThirdParty/Android/bridge/build/test-results', '.native/xcframework', '.native/licenses']


# Each full check is a sequence of independently placed, capability-declared phases.
CHECK_PHASES = {'portable': ('portable', []), 'android': ('portable', ['android']), 'ios': ('macos', ['xcode']), 'engine': ('macos', ['unreal@5.8', 'xcode'])}


def option(arguments, name):
    selected = None
    for index, value in enumerate(arguments):
        if value == name and index + 1 < len(arguments): selected = arguments[index + 1]
        elif value.startswith(name + '='): selected = value.split('=', 1)[1]
    return selected


def selection(mode, arguments, command=None, selected_platform=None):
    if mode == 'check' and '--phase' in arguments:
        index = arguments.index('--phase')
        if index + 1 >= len(arguments) or arguments[index + 1] not in CHECK_PHASES:
            raise ValueError('Unknown SDK check phase')
        platform, requirements = CHECK_PHASES[arguments[index + 1]]
        return platform, list(requirements)
    selected = 'android' if mode == 'prepare-native' and SDK in ('react-native', 'unity') else 'all'
    for i, arg in enumerate(arguments):
        if arg == '--platform' and i + 1 < len(arguments): selected = arguments[i + 1]
        elif arg.startswith('--platform='): selected = arg.split('=', 1)[1]
    if mode == 'package':
        platforms = set((option(arguments, '--platforms') or 'IOS+Android+Mac').split('+'))
        selected = 'all' if 'Android' in platforms and 'IOS' in platforms else 'android' if 'Android' in platforms else 'ios' if 'IOS' in platforms else 'portable'
    if selected_platform is not None: selected = selected_platform
    command = command or (arguments[0] if arguments else '')
    requirements = set()
    apple = False
    if SDK == 'android':
        requirements.add('android')
    elif mode == 'sdk':
        if command == 'build-native':
            apple = selected in ('ios', 'all')
            if selected in ('android', 'all'): requirements.add('android')
        elif command.endswith('-ios'):
            apple = True
        elif command.endswith('-android'):
            requirements.add('android')
    elif mode in ('check-ios', 'prepare-ios'):
        apple = True
    else:
        apple = selected in ('ios', 'all')
        if mode in ('prepare-native', 'prepare-android') and SDK == 'unity': apple = False
        if mode == 'prepare-android': apple = False
        if selected in ('android', 'all'): requirements.add('android')
        if mode in ('check', 'package'):
            requirements.update({'react-native': ['node'], 'flutter': [],
                'godot': ['godot@4.7.2'], 'unity': ['unity@6000.6.7f1'], 'ue': ['unreal']}.get(SDK, []))
    if 'unreal' in requirements:
        pins = json.loads((ROOT / 'NATIVE-PINS.json').read_text())
        version = (pins.get('host') or {}).get('unreal') or pins['unreal']
        requirements.remove('unreal'); requirements.add('unreal@' + version)
    if (mode == 'gradle' or (mode == 'check' and SDK != 'ue' and 'android' in requirements)
            or (SDK == 'android' and mode == 'sdk' and command in ('check', 'lint', 'api-check', 'providers'))):
        requirements.add('java17')
    if mode == 'test-android-bridge':
        apple = False; requirements = {'android', 'java17'}
    if mode == 'check-android-blueprint':
        serial = option(arguments, '--serial')
        if not serial: raise ValueError('Android device serial is required')
        apple = False; requirements = {'android', 'android-device@' + serial}
    if mode == 'package': apple = True  # This frontend invokes Unreal's Mac BuildPlugin tool.
    if apple: requirements.add('xcode')
    return ('macos' if apple else 'portable'), sorted(requirements)


def dispatch(mode, arguments, *, output=None, command=None, input_files=None, environment=None, selected_platform=None):
    if (os.environ.get('_NUXIE_POOL_NESTED') == '1' or os.environ.get('NUXIE_HOMELAB') == '0'
            or os.environ.get('NUXIE_EXECUTION') == 'local' or os.environ.get('NUXIE_CI_RUNNER_POLICY_VERSION') == '2' or '--help' in arguments or '-h' in arguments): return None
    if mode == 'check' and selected_platform in (None, 'all') and arguments in ([], ['--platform', 'all'], ['--platform=all']):
        for phase in CHECK_PHASES:
            print('SDK check phase: ' + phase, file=sys.stderr, flush=True)
            status = dispatch('check', ['--phase', phase], output=output, command=command,
                              input_files=input_files, environment=environment)
            if status is None or status != 0: return status
        return 0
    helper = Path.home() / '.local/share/nuxie-homelab/sdk-task.py'
    configured = (Path.home() / '.config/nuxie/homelab-cluster.json').is_file()
    if not helper.is_file():
        if configured and os.environ.get('NUXIE_HOMELAB') != '0' and os.environ.get('NUXIE_EXECUTION') != 'local':
            raise RuntimeError('Configured pool needs its SDK task client installed')
        return None
    spec = importlib.util.spec_from_file_location('pool_sdk_task', helper)
    module = importlib.util.module_from_spec(spec); spec.loader.exec_module(module)
    platform, requirements = selection(mode, arguments, command, selected_platform)
    names = {} if mode == 'check-android-blueprint' else {name: ROOT / name for name in OUTPUTS}
    if output is not None:
        names['build/pool-prepared'] = Path(output).resolve()
        names.pop('build/bazel-sdk', None)
    frontend = 'scripts/bazel/sdk.py' if mode == 'sdk' else 'scripts/pool.py'
    args = list(arguments) if mode == 'sdk' else [mode, *arguments]
    if output is not None:
        for index, argument in enumerate(args):
            if argument == '--output' and index + 1 < len(args): args[index + 1] = str(Path(output).resolve())
            elif argument.startswith('--output='): args[index] = '--output=' + str(Path(output).resolve())
    if output is not None and not any(a == '--output' or a.startswith('--output=') for a in args):
        args += ['--output', str(output)]
    if mode == 'test-android-bridge':
        for name in ('.native/maven', 'ThirdParty/Android/maven'):
            selected = ROOT / name
            if selected.is_dir(): input_files = {name: selected, **(input_files or {})}
    if mode == 'package':
        input_files = dict(input_files or {})
        for name in ('ThirdParty/Android/lib', 'ThirdParty/Android/maven', 'ThirdParty/IOS/lib', 'ThirdParty/Notices'):
            if not (ROOT / name).is_dir(): raise ValueError('Prepare native SDK products before packaging: ' + name)
            input_files[name] = ROOT / name
    if mode == 'check-android-blueprint':
        for index, argument in enumerate(args):
            if argument == '--apk' or argument.startswith('--apk='):
                selected = Path(option(args, '--apk')).expanduser().resolve(strict=True)
                input_files = {'.nuxie/sdk-inputs/blueprint.apk': selected}
                if argument == '--apk': args[index + 1] = str(selected)
                else: args[index] = '--apk=' + str(selected)
    if mode == 'test-android-bridge':
        from urllib.parse import urlsplit, unquote
        value = os.environ.get('NUXIE_ANDROID_MAVEN_REPO')
        if value:
            uri = urlsplit(value)
            if uri.scheme in ('https', 'http'):
                args.append('--nuxie-pool-maven-repository=' + value)
            else:
                selected = Path(unquote(uri.path) if uri.scheme == 'file' else value).expanduser()
                if not selected.is_absolute(): selected = ROOT / 'ThirdParty/Android' / selected
                selected = selected.resolve(strict=True)
                input_files = {**(input_files or {}), '.nuxie/sdk-inputs/maven-repository': selected}
                args.append('--nuxie-pool-maven-repository=' + str(selected))
        elif not (ROOT / '.native/maven').is_dir() and (ROOT / 'ThirdParty/Android/maven').is_dir():
            args.append('--nuxie-pool-maven-repository=' + str(ROOT / 'ThirdParty/Android/maven'))
    return module.route(ROOT, args, frontend=frontend, platform=platform,
                        requirements=requirements, outputs=names, input_files=input_files, environment=environment,
                        merge_outputs=[name for name in names if not (SDK == 'react-native' and name == 'dist')])


def main():
    mode, *arguments = sys.argv[1:]
    for value in arguments:
        if value.startswith('--nuxie-pool-maven-repository='):
            os.environ['NUXIE_ANDROID_MAVEN_REPO'] = value.split('=', 1)[1]
    arguments = [value for value in arguments if not value.startswith('--nuxie-pool-maven-repository=')]
    status = dispatch(mode, arguments)
    if status is not None: return status
    if mode == 'test-android-bridge':
        command = ['bash', 'scripts/test-android-bridge.sh', *arguments]
    elif SDK == 'react-native' and mode == 'check':
        # Dependencies belong to the selected host's disposable snapshot.
        subprocess.run(['pnpm', '--ignore-workspace', 'install', '--frozen-lockfile'], cwd=ROOT, check=True)
        command = ['node', 'scripts/check.mjs', *arguments]
    else:
        command = [sys.executable, 'scripts/' + mode + '.py', *arguments]
    return subprocess.run(command, cwd=ROOT, env=dict(os.environ, _NUXIE_POOL_NESTED='1')).returncode


if __name__ == '__main__':
    raise SystemExit(main())
