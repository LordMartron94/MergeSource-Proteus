"""Fresh-process native loader regression; mutation occurs at an explicit pipe barrier."""
import argparse
import json
import os
import pathlib
import selectors
import shutil
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('manifest')
    parser.add_argument('--baseline-library-dir')
    args = parser.parse_args()
    manifest = json.loads(pathlib.Path(args.manifest).read_text())
    env = os.environ.copy()
    env['LD_PRELOAD'] = manifest['interposer']
    if args.baseline_library_dir:
        env['LD_LIBRARY_PATH'] = args.baseline_library_dir + ':' + env.get('LD_LIBRARY_PATH', '')
    cases = ['normal', 'rename', 'symlink', 'overwrite', 'hardlink', 'truncate', 'grow',
             'remove', 'split', 'reject', 'invalid', 'signature', 'map', 'load', 'close',
             'probe', 'unmap', 'file-close', 'callback', 'callback-close', 'cache',
             'pinned', 'origin', 'absolute', 'inspection', 'alias', 'pinned-loader', 'pinned-callback', 'oversize', 'noexec', 'noexec-allowed', 'measure', 'measure-large']
    if args.baseline_library_dir:
        cases = ['baseline-rename', 'measure', 'measure-large']
    barrier_cases = {'rename', 'symlink', 'overwrite', 'hardlink', 'truncate', 'grow', 'remove', 'split', 'baseline-rename'}
    results = []
    for case in cases:
        with tempfile.TemporaryDirectory(prefix='proteus-toctouc-') as scratch:
            candidate = pathlib.Path(scratch) / 'candidate.so'
            reference = manifest['a']
            if case in ('callback', 'callback-close'):
                reference = manifest['fail']
            elif case in ('pinned', 'origin', 'absolute'):
                reference = manifest[case]
            elif case == 'pinned-loader':
                reference = manifest['pinned']
            elif case == 'pinned-callback':
                reference = manifest['pinned_fail']
            elif case == 'measure-large':
                reference = manifest['large']
            shutil.copyfile(reference, candidate)
            if case == 'reject':
                shutil.copyfile(manifest['b'], candidate)
            elif case == 'invalid':
                candidate.write_bytes(b'Not ELF')
            if case in ('origin', 'absolute'):
                shutil.copyfile(manifest['dependency'], pathlib.Path(scratch) / pathlib.Path(manifest['dependency']).name)
            command = [manifest['driver'], case, str(candidate), reference, manifest['b']]
            child = subprocess.Popen(command, env=env, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                     stderr=subprocess.PIPE)
            try:
                if case in barrier_cases:
                    with selectors.DefaultSelector() as selector:
                        selector.register(child.stdout, selectors.EVENT_READ)
                        if not selector.select(15):
                            raise RuntimeError(f'{case}: barrier timeout')
                    marker = child.stdout.read(1)
                    if marker != b'R':
                        raise RuntimeError(f'{case}: child exited before admission barrier: {marker!r}')
                    if case in ('rename', 'baseline-rename'):
                        replacement = pathlib.Path(scratch) / 'replacement.so'
                        shutil.copyfile(manifest['b'], replacement)
                        os.replace(replacement, candidate)
                    elif case == 'symlink':
                        candidate.unlink()
                        candidate.symlink_to(manifest['b'])
                    elif case in ('overwrite', 'hardlink'):
                        target = candidate
                        if case == 'hardlink':
                            target = pathlib.Path(scratch) / 'hardlink.so'
                            os.link(candidate, target)
                        # r+b preserves the existing inode, unlike rename.
                        with target.open('r+b') as out:
                            out.write(pathlib.Path(manifest['b']).read_bytes())
                            out.truncate()
                    elif case == 'truncate':
                        with candidate.open('r+b') as out:
                            out.truncate(0)
                    elif case == 'grow':
                        with candidate.open('ab') as out:
                            out.write(b'changed source' * 4096)
                    else:
                        candidate.unlink()
                    child.stdin.write(b'C')
                    child.stdin.flush()
                stdout, stderr = child.communicate(timeout=30)
                if child.returncode:
                    raise RuntimeError(f'{case}: exit {child.returncode}\n{stdout.decode(errors="replace")}\n{stderr.decode(errors="replace")}')
                results.append({'case': case, 'exit': child.returncode, 'output': stdout.decode()})
                print(f'PASS {case}', flush=True)
                if stdout:
                    print(stdout.decode(), end='', flush=True)
            finally:
                if child.poll() is None:
                    child.kill()
                    child.communicate()
    report = {'manifest': manifest, 'baseline_library_dir': args.baseline_library_dir,
              'platform': os.uname()._asdict() if hasattr(os.uname(), '_asdict') else list(os.uname()),
              'results': results}
    destination = os.environ.get('PROTEUS_TOCTOUC_REPORT')
    if destination:
        pathlib.Path(destination).write_text(json.dumps(report, indent=2) + '\n')


if __name__ == '__main__':
    main()
