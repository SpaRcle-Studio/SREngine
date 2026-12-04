import argparse
import os
import re
import sys
import zlib


BYTES_PER_LINE = 32

CANONICAL_TOKEN = re.compile(r'''
    (?P<comment>//[^\n]*|/\*.*?\*/)
  | (?P<literal>"(?:\\.|[^"\\\n])*"?|'(?:\\.|[^'\\\n])*'?)
  | (?P<newline>\n)
  | (?P<space>[ \t\f\v]+)
  | (?P<word>[A-Za-z0-9_.]+)
  | (?P<other>.)
''', re.S | re.X)


def normalize_line_endings(text: str) -> str:
    return text.replace('\r\n', '\n').replace('\r', '\n')


def splice_lines(text: str) -> str:
    return text.replace('\\\n', '')


def skip_literal(text: str, start: int) -> int:
    quote = text[start]
    index = start + 1
    while index < len(text):
        ch = text[index]
        if ch == '\\':
            index += 2
            continue
        if ch == quote:
            return index + 1
        # незакрытый литерал в отключенном #if заканчивается на конце строки, как у препроцессора
        if ch == '\n':
            return index
        index += 1
    return len(text)


def strip_source(text: str) -> str:
    text = splice_lines(normalize_line_endings(text))

    out = []
    pending_space = False
    index = 0
    length = len(text)

    while index < length:
        ch = text[index]
        next_ch = text[index + 1] if index + 1 < length else ''

        if ch == '/' and next_ch == '/':
            end = text.find('\n', index)
            index = length if end == -1 else end
            pending_space = True
            continue

        if ch == '/' and next_ch == '*':
            end = text.find('*/', index + 2)
            if end == -1:
                raise ValueError('unterminated block comment')
            index = end + 2
            pending_space = True
            continue

        if ch == '\n':
            out.append('\n')
            pending_space = False
            index += 1
            continue

        if ch in ' \t\f\v':
            pending_space = True
            index += 1
            continue

        if pending_space:
            out.append(' ')
            pending_space = False

        if ch == '"' or ch == "'":
            end = skip_literal(text, index)
            out.append(text[index:end])
            index = end
            continue

        out.append(ch)
        index += 1

    lines = (line.strip() for line in ''.join(out).split('\n'))
    return '\n'.join(line for line in lines if line) + '\n'


def canonical_tokens(text: str) -> list:
    """ Комментарий и пробелы - один разделитель, пустые строки и пробелы у переводов строк не значимы """
    text = splice_lines(normalize_line_endings(text))
    tokens = []

    for match in CANONICAL_TOKEN.finditer(text):
        kind = match.lastgroup
        if kind in ('comment', 'space'):
            if tokens and tokens[-1] not in (' ', '\n'):
                tokens.append(' ')
            continue

        if kind == 'newline':
            if tokens and tokens[-1] == ' ':
                tokens.pop()
            if tokens and tokens[-1] != '\n':
                tokens.append('\n')
            continue

        tokens.append(match.group())

    while tokens and tokens[-1] in (' ', '\n'):
        tokens.pop()

    return tokens


def format_array(name: str, data: bytes) -> str:
    lines = [f'    static const uint8_t {name}[] = {{']
    for offset in range(0, len(data), BYTES_PER_LINE):
        lines.append('        ' + ','.join(str(byte) for byte in data[offset:offset + BYTES_PER_LINE]) + ',')
    lines.append('    };')
    return '\n'.join(lines)


def pack(sources: list[tuple[int, str]]) -> str:
    arrays = []
    cases = []

    for codec, path in sources:
        with open(path, 'rb') as file:
            original = file.read().decode('latin-1')

        stripped = strip_source(original)

        if canonical_tokens(original) != canonical_tokens(stripped):
            raise ValueError(f'{path}: stripped source is not token-equivalent to the original')

        data = stripped.encode('latin-1')
        compressed = zlib.compress(data, 9)

        if zlib.decompress(compressed) != data:
            raise ValueError(f'{path}: compression round trip failed')

        name = f'CompressedSourceBC{codec}'
        arrays.append(format_array(name, compressed))
        cases.append(f'            case {codec}: return {{ {name}, static_cast<uint32_t>(sizeof({name})), {len(data)} }};')

        print(f'pack_opencl_kernels: BC{codec}: {len(original)} -> {len(data)} stripped -> {len(compressed)} compressed')

    return '\n\n'.join(arrays) + '\n\n' + \
        '    static CompressedSource Get(uint32_t codec) {\n' + \
        '        switch (codec) {\n' + \
        '\n'.join(cases) + '\n' + \
        '            default: return { };\n' + \
        '        }\n' + \
        '    }\n'


def main() -> int:
    parser = argparse.ArgumentParser(description='Strip and compress OpenCL kernel sources into a C++ header fragment')
    parser.add_argument('--output', required=True, help='Output file with C++ arrays and Get()')
    parser.add_argument('--sources', required=True, nargs='+', help='codec=path pairs')
    args = parser.parse_args()

    sources = []
    for item in args.sources:
        codec, separator, path = item.partition('=')
        if not separator or not codec.isdigit():
            print(f'pack_opencl_kernels: invalid source "{item}", expected codec=path', file=sys.stderr)
            return 1
        sources.append((int(codec), path))

    try:
        content = pack(sources)
    except (OSError, ValueError) as error:
        print(f'pack_opencl_kernels: {error}', file=sys.stderr)
        return 1

    if os.path.isfile(args.output):
        with open(args.output, 'r', encoding='latin-1', newline='') as file:
            if file.read() == content:
                return 0

    with open(args.output, 'w', encoding='latin-1', newline='') as file:
        file.write(content)

    return 0


if __name__ == '__main__':
    sys.exit(main())
