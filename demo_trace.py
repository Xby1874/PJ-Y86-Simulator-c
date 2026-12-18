#!/usr/bin/env python3
"""Run the Y86-64 simulator and print a compact trace.

Examples:
    python3 demo_trace.py test/abs-asum-cmov.yo
    python3 demo_trace.py test/abs-asum-cmov.yo --full
"""

import argparse
import json
import shlex
import subprocess
import sys
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description='Run a .yo program and show its PC trace.')
    parser.add_argument('program', help='path to a .yo program')
    parser.add_argument('--bin', default='./cpu', help='simulator command (default: ./cpu)')
    parser.add_argument('--full', action='store_true', help='print one line per cycle')
    args = parser.parse_args()

    command = shlex.split(args.bin)
    if not command:
        parser.error('empty simulator command')

    with Path(args.program).open('rb') as source:
        result = subprocess.run(command, stdin=source, stdout=subprocess.PIPE,
                                stderr=subprocess.PIPE)

    if result.returncode != 0:
        sys.stderr.write(result.stderr.decode('utf-8', errors='replace'))
        print(f'simulator exited with code {result.returncode}', file=sys.stderr)
        return result.returncode

    try:
        states = json.loads(result.stdout)
    except json.JSONDecodeError as error:
        print(f'could not parse simulator output: {error}', file=sys.stderr)
        return 1

    if not states:
        print('simulator produced no states', file=sys.stderr)
        return 1

    stat_names = {1: 'AOK', 2: 'HLT', 3: 'ADR', 4: 'INS'}
    executed = []
    pc = 0
    if args.full:
        print(f"{'cycle':>5}  {'executed':>9}  {'next PC':>9}  {'STAT':<4}  registers")
        for cycle, state in enumerate(states, 1):
            nxt = state['PC']
            regs = {name: value for name, value in state['REG'].items() if value != 0}
            print(f'{cycle:5d}  0x{pc:07x}  0x{nxt:07x}  '
                  f"{stat_names.get(state['STAT'], state['STAT']):<4}  {regs}")
            executed.append(pc)
            pc = nxt
    else:
        for state in states:
            executed.append(pc)
            pc = state['PC']

        pieces = [f'0x{address:03x}' for address in executed]
        line = ''
        for piece in pieces:
            candidate = piece if not line else line + ' -> ' + piece
            if len(candidate) > 78:
                print(line + ' ->')
                line = piece
            else:
                line = candidate
        if line:
            print(line)

    final = states[-1]
    print()
    print(f"cycles: {len(states)}")
    print(f"final PC: 0x{final['PC']:x}")
    print(f"final STAT: {stat_names.get(final['STAT'], final['STAT'])}")
    print(f"final CC: ZF={final['CC']['ZF']} SF={final['CC']['SF']} OF={final['CC']['OF']}")
    regs = {name: value for name, value in final['REG'].items() if value != 0}
    print(f"non-zero registers: {regs}")
    return 0


if __name__ == '__main__':
    sys.exit(main())
