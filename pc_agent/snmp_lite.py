"""SNMP v2c GET toi gian (khong can thu vien ngoai)."""
import random
import socket


def _len(n):
    if n < 128:
        return bytes([n])
    raw = n.to_bytes((n.bit_length() + 7) // 8, "big")
    return bytes([0x80 | len(raw)]) + raw


def _tlv(tag, body):
    return bytes([tag]) + _len(len(body)) + body


def _int(v):
    size = max(1, (v.bit_length() + 8) // 8)
    return _tlv(0x02, v.to_bytes(size, "big", signed=True))


def _oid(text):
    parts = [int(x) for x in text.strip(".").split(".")]
    body = bytearray([40 * parts[0] + parts[1]])
    for p in parts[2:]:
        chunk = [p & 0x7F]
        p >>= 7
        while p:
            chunk.append(0x80 | (p & 0x7F))
            p >>= 7
        body += bytes(reversed(chunk))
    return _tlv(0x06, bytes(body))


def build_get(community, oids, request_id, pdu_tag=0xA0):
    varbinds = b"".join(_tlv(0x30, _oid(o) + b"\x05\x00") for o in oids)
    pdu = _tlv(pdu_tag, _int(request_id) + _int(0) + _int(0) + _tlv(0x30, varbinds))
    return _tlv(0x30, _int(1) + _tlv(0x04, community.encode()) + pdu)


def _read(data, i):
    tag = data[i]
    length = data[i + 1]
    i += 2
    if length & 0x80:
        n = length & 0x7F
        length = int.from_bytes(data[i:i + n], "big")
        i += n
    return tag, data[i:i + length], i + length


def _decode_oid(body):
    parts = [body[0] // 40, body[0] % 40]
    value = 0
    for b in body[1:]:
        value = (value << 7) | (b & 0x7F)
        if not b & 0x80:
            parts.append(value)
            value = 0
    return ".".join(map(str, parts))


def _decode_value(tag, body):
    if tag == 0x02:
        return int.from_bytes(body, "big", signed=True)
    if tag in (0x41, 0x42, 0x43, 0x46):
        return int.from_bytes(body, "big")
    if tag == 0x04:
        text = body.decode("latin-1").strip()
        try:
            return float(text)
        except ValueError:
            return text
    return None   # noSuchObject / noSuchInstance / endOfMibView ...


def parse_response(data):
    """Tra ve (request_id, {oid: value})."""
    _, msg, _ = _read(data, 0)
    _, _, i = _read(msg, 0)          # version
    _, _, i = _read(msg, i)          # community
    _, pdu, _ = _read(msg, i)
    _, rid, j = _read(pdu, 0)
    _, status, j = _read(pdu, j)
    _, _, j = _read(pdu, j)
    if int.from_bytes(status, "big"):
        raise RuntimeError("SNMP error status %d" % int.from_bytes(status, "big"))
    _, binds, _ = _read(pdu, j)
    out, k = {}, 0
    while k < len(binds):
        _, vb, k = _read(binds, k)
        _, oid_body, m = _read(vb, 0)
        tag, val, _ = _read(vb, m)
        out[_decode_oid(oid_body)] = _decode_value(tag, val)
    return int.from_bytes(rid, "big", signed=True), out


def get(host, community, oids, port=161, timeout=2.0):
    request_id = random.randint(1, 0x7FFFFFFF)
    packet = build_get(community, oids, request_id)
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
        sock.settimeout(timeout)
        sock.sendto(packet, (host, port))
        while True:
            data, _ = sock.recvfrom(65535)
            rid, values = parse_response(data)
            if rid == request_id:
                return values
