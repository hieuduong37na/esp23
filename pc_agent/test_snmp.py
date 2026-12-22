"""Kiem thu SNMP: may chu gia lap tra loi dung dinh dang."""
import socket, threading
import snmp_lite as s

VALUES = {  # oid -> (tag, int)
    "1.3.6.1.4.1.2021.11.11.0": (0x02, 78),
    "1.3.6.1.4.1.2021.4.5.0": (0x02, 8388608),
    "1.3.6.1.2.1.31.1.1.1.6.2": (0x46, 12345678901234),
}

def server(sock):
    data, addr = sock.recvfrom(65535)
    _, msg, _ = s._read(data, 0)
    _, _, i = s._read(msg, 0); _, comm, i = s._read(msg, i)
    _, pdu, _ = s._read(msg, i)
    _, rid, j = s._read(pdu, 0); _, _, j = s._read(pdu, j); _, _, j = s._read(pdu, j)
    _, binds, _ = s._read(pdu, j)
    out, k = b"", 0
    while k < len(binds):
        _, vb, k = s._read(binds, k)
        _, ob, _ = s._read(vb, 0)
        oid = s._decode_oid(ob)
        tag, val = VALUES.get(oid, (0x81, 0))
        body = b"" if tag == 0x81 else val.to_bytes(max(1, (val.bit_length() + 8) // 8), "big", signed=tag == 2)
        if tag == 0x81: valtlv = bytes([0x81, 0])
        else: valtlv = s._tlv(tag, body)
        out += s._tlv(0x30, s._tlv(0x30, s._oid(oid) + valtlv)[2:] if False else s._oid(oid) + valtlv)
    pdu_r = s._tlv(0xA2, s._tlv(2, rid) + s._int(0) + s._int(0) + s._tlv(0x30, out))
    sock.sendto(s._tlv(0x30, s._int(1) + s._tlv(4, comm) + pdu_r), addr)

sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
sock.bind(("127.0.0.1", 0))
threading.Thread(target=server, args=(sock,), daemon=True).start()
res = s.get("127.0.0.1", "public", list(VALUES) + ["1.3.6.1.4.1.2021.9.1.9.1"], port=sock.getsockname()[1])
print(res)
assert res["1.3.6.1.4.1.2021.11.11.0"] == 78
assert res["1.3.6.1.4.1.2021.4.5.0"] == 8388608
assert res["1.3.6.1.2.1.31.1.1.1.6.2"] == 12345678901234
assert res["1.3.6.1.4.1.2021.9.1.9.1"] is None
# OID encoding known vector: 1.3.6.1.2.1.1.1.0 -> 06 08 2b 06 01 02 01 01 01 00
assert s._oid("1.3.6.1.2.1.1.1.0").hex() == "06082b06010201010100"
print("SNMP OK")
