#!/usr/bin/env python3
"""Iron Horizon: the sim's generated data headers (Gem/Source/Sim/*Data.h, made by Tools/make_line.py and friends) as
JSON for the Rust port (rust/crates/ih-sim/data/), so both games read the same line. Every `inline constexpr T Name[] =
{...};` array and `inline constexpr int Name = n;` becomes an entry: arrays as lists of rows (strings, numbers, bools).

    python3 Tools/sim_data_to_json.py Gem/Source/Sim/TestLineData.h rust/crates/ih-sim/data/test_line.json
"""
import json, re, sys

def tokens(body):
    # strings, numbers, true/false/nullptr, braces and commas
    for m in re.finditer(r'"((?:[^"\\]|\\.)*)"|(-?\d+\.?\d*(?:[eE][-+]?\d+)?)|\b(true|false|nullptr)\b|([{},])', body):
        s, num, word, punct = m.groups()
        if s is not None: yield ('v', bytes(s, 'utf-8').decode('unicode_escape'))
        elif num is not None: yield ('v', float(num) if ('.' in num or 'e' in num.lower()) else int(num))
        elif word is not None: yield ('v', {'true': True, 'false': False, 'nullptr': None}[word])
        else: yield ('p', punct)

def parse(body):
    stack = [[]]
    for kind, v in tokens(body):
        if kind == 'v': stack[-1].append(v)
        elif v == '{': stack.append([])
        elif v == '}':
            top = stack.pop(); stack[-1].append(top)
    return stack[0][0] if stack[0] else []

def main(src, out):
    text = open(src, encoding='utf-8').read()
    text = re.sub(r'//[^\n]*', '', text)
    data = {}
    for m in re.finditer(r'inline\s+constexpr\s+[\w:<>]+\s+(\w+)\s*=\s*(-?[\d.]+)\s*;', text):
        data[m.group(1)] = float(m.group(2)) if '.' in m.group(2) else int(m.group(2))
    for m in re.finditer(r'inline\s+constexpr\s+[\w:<> ]+?\s+(\w+)\s*(\[[^\]]*\])+\s*=\s*\{', text):
        start = m.end() - 1
        depth, i = 0, start
        while True:
            c = text[i]
            if c == '{': depth += 1
            elif c == '}':
                depth -= 1
                if depth == 0: break
            i += 1
        data[m.group(1)] = parse(text[start:i + 1])
    json.dump(data, open(out, 'w'), separators=(',', ':'))
    print(out, {k: (len(v) if isinstance(v, list) else v) for k, v in data.items()})

if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2])
