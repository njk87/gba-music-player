"""Measure the score in m4a ticks. Timing follows waits, including pattern calls."""
import math
import struct

BASE = 0x08000000
WAITS = (*range(25), 28, 30, 32, 36, 40, 42, 44, 48, 52, 54, 56, 60,
         64, 66, 68, 72, 76, 78, 80, 84, 88, 90, 92, 96)

def pointer(data, at):
    return struct.unpack_from("<I", data, at)[0] - BASE

def part(data, pc, tempos):
    ticks = running = 0
    returns = []
    jumps = {}
    memory = {}
    for _ in range(200_000):
        if not 0 <= pc < len(data):
            break
        op = data[pc]
        if op < 128:
            op = running
        else:
            pc += 1
            if op >= 0xbd:
                running = op
        if 0x80 <= op <= 0xb0:
            ticks += WAITS[op - 0x80]
        elif op == 0xb1:
            return ticks, 0
        elif op == 0xb2:
            # Two visits to the same unconditional branch reveal the period,
            # including any intro played before the first branch.
            state = (pc, tuple(returns), running, tuple(sorted(memory.items())))
            if state in jumps:
                period = ticks - jumps[state]
                if period > 0:
                    return max(0, jumps[state] - period), period
                break
            jumps[state] = ticks
            pc = pointer(data, pc)
        elif op == 0xb3 and len(returns) < 3:
            returns.append(pc + 4)
            pc = pointer(data, pc)
        elif op == 0xb4:
            if returns:
                pc = returns.pop()
        elif op == 0xb9:
            kind, address, value = data[pc:pc+3]
            pc += 3
            if kind == 0:
                memory[address] = value
            elif address in memory and kind == 2:
                memory[address] = (memory[address] - value) & 255
            elif address in memory and 6 <= kind <= 11:
                current = memory[address]
                take = (current == value, current != value, current > value,
                        current >= value, current <= value, current < value)[kind - 6]
                pc = pointer(data, pc) if take else pc + 4
            else:
                break
        elif op == 0xbb:
            tempos[ticks] = 2 * data[pc]
            pc += 1
        elif 0xba <= op <= 0xc5 or op == 0xc8:
            pc += 1
        elif op == 0xcd and data[pc] in (8, 9):
            pc += 2
        elif op >= 0xce:
            for _ in range(1 if op == 0xce else 3):
                if data[pc] >= 128:
                    break
                pc += 1
        else:
            break
    raise ValueError("undetermined sequence")

def ending(data, header, fallback):
    """Use music ticks for native endings and frames for display and seeking."""
    offset = header - BASE
    try:
        tempos = {0: 150}
        parts = [part(data, pointer(data, offset + 8 + 4*i), tempos) for i in range(data[offset])]
        cycles = [period for _, period in parts if period]
        intro = max(start for start, _ in parts)
        end = intro + 2 * math.lcm(*cycles) if cycles else intro
        changes = sorted((tick, tempo) for tick, tempo in tempos.items() if tick < end)
        frames = sum((b-a)*150/speed for (a, speed), (b, _) in
                     zip(changes, changes[1:]+[(end, 0)]))
        return ("LOOP" if cycles else "NATURAL", end, max(1, round(frames)))
    except (IndexError, struct.error, ValueError, ZeroDivisionError):
        return "TIMED", 0, fallback
