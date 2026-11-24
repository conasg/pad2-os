"""The project's newc initramfs reader/writer (shared with historical129 recipe)."""
def unpack(data):
    entries = []
    i = 0
    while i < len(data):
        header = data[i:i + 110]
        assert header[:6] == b'070701'
        fields = [int(header[6 + k * 8:14 + k * 8], 16) for k in range(13)]
        name = data[i + 110:i + 110 + fields[11] - 1].decode()
        i = (i + 110 + fields[11] + 3) & ~3
        body = data[i:i + fields[6]]
        i = (i + fields[6] + 3) & ~3
        if name == 'TRAILER!!!':
            break
        entries.append((name, fields, body))
    return entries

def pack(entries):
    out = bytearray()
    for name, fields, body in entries + [('TRAILER!!!', [0] * 13, b'')]:
        fields = list(fields)
        encoded = name.encode() + b'\0'
        fields[6], fields[11] = len(body), len(encoded)
        out += b'070701' + ''.join(f'{v:08x}' for v in fields).encode() + encoded
        out += b'\0' * (-len(out) % 4)
        out += body
        out += b'\0' * (-len(out) % 4)
    return bytes(out)
