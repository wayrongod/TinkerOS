"""Boot twice on a private disk copy. Use the same serial console as a human."""
import argparse
import os
import selectors
import shutil
import subprocess
import tempfile
import time
from pathlib import Path

USER_PROMPT = b'tinker@tinkeros:~$ '
PROMPT = b'tinker@tinkeros:/# '


def until_prompt(vm, log, timeout, prompt=PROMPT):
    deadline = time.monotonic() + timeout
    output = bytearray()
    with selectors.DefaultSelector() as selector:
        selector.register(vm.stdout, selectors.EVENT_READ)
        while not output.endswith(prompt):
            if not selector.select(max(0, deadline - time.monotonic())):
                raise RuntimeError('timeout waiting for shell')
            chunk = os.read(vm.stdout.fileno(), 4096)
            if not chunk:
                raise RuntimeError('QEMU stopped before prompt')
            log.write(chunk)
            log.flush()
            output.extend(chunk)
            if len(output) > 1024 * 1024 or time.monotonic() > deadline:
                raise RuntimeError('console did not settle')
    return output.decode(errors='replace').replace('\r', '')


def boot(args, folder, log, checks):
    cmd = ['qemu-system-x86_64', '-machine', 'pc,accel=tcg', '-m', args.ram,
           '-display', 'none', '-serial', 'stdio', '-monitor', 'none',
           '-rtc', 'base=2024-02-29T12:00:00,clock=vm', '-nic', 'none', '-no-reboot', '-boot', 'c',
           '-drive', f'if=pflash,unit=0,format=raw,readonly=on,file={args.code.resolve()}',
           '-drive', 'if=pflash,unit=1,format=raw,file=vars.fd',
           '-drive', 'if=ide,format=raw,file=disk.img']
    vm = subprocess.Popen(cmd, cwd=folder, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT, bufsize=0)
    try:
        banner = until_prompt(vm, log, 50)
        if f'TinkerOS {args.version} -' not in banner or 'vfs: mounted ESP' not in banner:
            raise RuntimeError('unexpected kernel version or missing ESP')
        print('PASS  UEFI -> kernel -> FAT32 -> shell', flush=True)
        prompt = PROMPT
        for command, expected in checks:
            ending = '\r' if command in ('diag', 'exit') else '\n'
            vm.stdin.write((command+ending).encode())
            if command == 'user':
                prompt = USER_PROMPT
            elif command == 'exit':
                prompt = PROMPT
            reply = until_prompt(vm, log, 20, prompt)
            if expected not in reply.partition('\n')[2]:
                raise RuntimeError(f'{command!r}: expected {expected!r}, got {reply!r}')
            print('PASS ', command, flush=True)
    finally:
        if vm.poll() is None:
            vm.terminate()
        try:
            vm.wait(timeout=5)
        except subprocess.TimeoutExpired:
            vm.kill()
            vm.wait()
        vm.stdin.close()
        vm.stdout.close()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('image', type=Path)
    parser.add_argument('code', type=Path)
    parser.add_argument('variables', type=Path)
    parser.add_argument('version')
    parser.add_argument('--ram', default='512M')
    args = parser.parse_args()
    logfile = args.image.with_suffix('.serial.log')
    with tempfile.TemporaryDirectory(dir=args.image.parent) as tmp, logfile.open('wb') as log:
        folder = Path(tmp)
        shutil.copyfile(args.image, folder/'disk.img')
        shutil.copyfile(args.variables, folder/'vars.fd')
        print('Serial log:', logfile, flush=True)
        boot(args, folder, log, [
            ('diag', 'ATA: online | FAT32: mounted | TinkFS: mounted'),
            ('date', '2024-02-29 12:'),
            ('memtest', '), freed'),
            ('heaptest', 'writes and frees OK'),
            ('run /bin/hello', 'Hello from ELF!'),
            ('run /bin/forktest', 'forktest: child exit status 42'),
            ('run /bin/pipetest', 'pipetest: 20000 bytes OK'),
            ('run /bin/cowtest', 'cowtest: parent isolated, parent write OK'),
            ('run /bin/sigtest', 'sigtest: OK'),
            ('run /bin/polltest', 'polltest: OK'),
            ('user', 'TinkerOS user shell'),
            ('echo TinkerOS | cat', 'TinkerOS'),
            ('exit', 'tinker@tinkeros:/#'),
            ('write /tinkfs/note hello', 'write: /tinkfs/note (5 bytes)'),
            ('tfs append note -Tinker', 'tinkfs: appended note'),
            ('tfs mv note saved', 'tinkfs: renamed'),
            ('tfs sync', 'tinkfs: synced'),
        ])
        boot(args, folder, log, [
            ('cat /tinkfs/saved', 'hello-Tinker'),
            ('tfs append saved -again', 'tinkfs: appended saved'),
            ('tfs sync', 'tinkfs: synced'),
            ('tfs mount', 'tinkfs: mounted'),
            ('tfs cat saved', 'hello-Tinker-again'),
            ('tfs rm saved', 'tinkfs: removed'),
            ('tfs list', 'TinkFS: 0 files'),
        ])


if __name__ == '__main__':
    main()
