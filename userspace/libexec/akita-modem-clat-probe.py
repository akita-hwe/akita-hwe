#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""NAT64 prefix discovery / probing helpers for mobile-clat.

Subcommands:
  probe PREFIX TARGET_V4 [TARGET_V4 ...]
      Embed each target IPv4 in PREFIX (RFC 6052), send a DNS query through
      the NAT64 and print PREFIX if any target answers.
  rfc7050 SERVER [SERVER ...]
      Query AAAA ipv4only.arpa (RFC 7050) at the given DNS servers and print
      the discovered prefix on success.
  dns4 [--dev DEV] SERVER_V4 [SERVER_V4 ...]
      Ordinary IPv4 DNS query to each server. With --dev (e.g. clat) the
      socket is pinned to that device; used to verify the CLAT end to end.
  embed PREFIX IPV4
      Print the IPv6 address formed by embedding IPV4 in PREFIX.
"""
import ipaddress
import random
import socket
import struct
import sys

PLENS = (32, 40, 48, 56, 64, 96)
V4ONLY = ("192.0.0.170", "192.0.0.171")


def embed(prefix, ipv4):
    net = ipaddress.IPv6Network(prefix, strict=False)
    plen = net.prefixlen
    if plen not in PLENS:
        raise ValueError("unsupported prefix length %d" % plen)
    p = int(net.network_address)
    v4 = int(ipaddress.IPv4Address(ipv4))
    if plen == 96:
        w = v4
    elif plen == 64:
        w = v4 << 24
    elif plen == 56:
        w = ((v4 >> 24) << 64) | ((v4 & 0xFFFFFF) << 32)
    elif plen == 48:
        w = ((v4 >> 16) << 64) | ((v4 & 0xFFFF) << 40)
    elif plen == 40:
        w = ((v4 >> 8) << 64) | ((v4 & 0xFF) << 48)
    else:  # /32
        w = v4 << 64
    return str(ipaddress.IPv6Address(p | w))


def extract_prefix(raw16):
    """Reverse of embed(): recover the prefix from an ipv4only.arpa AAAA."""
    ai = int(ipaddress.IPv6Address(raw16))
    full = (1 << 128) - 1
    for plen in PLENS:
        pmask = full ^ ((1 << (128 - plen)) - 1)
        cand = "%s/%d" % (ipaddress.IPv6Address(ai & pmask), plen)
        for t in V4ONLY:
            if int(ipaddress.IPv6Address(embed(cand, t))) == ai:
                return cand
    return None


def dns_query(server, name, qtype, timeout=4.0, dev=None):
    fam = socket.AF_INET6 if ":" in server else socket.AF_INET
    s = socket.socket(fam, socket.SOCK_DGRAM)
    try:
        if dev:
            s.setsockopt(socket.SOL_SOCKET, 25, dev.encode() + b"\0")
        s.settimeout(timeout)
        tid = random.randrange(0, 65536).to_bytes(2, "big")
        q = tid + b"\x01\x00\x00\x01\x00\x00\x00\x00\x00\x00"
        for label in name.split("."):
            q += bytes([len(label)]) + label.encode()
        q += b"\x00" + struct.pack(">HH", qtype, 1)
        s.sendto(q, (server, 53))
        while True:
            data, _ = s.recvfrom(4096)
            if data[:2] == tid:
                break
        ancount = struct.unpack(">H", data[6:8])[0]
        answers = []
        if ancount:
            off = 12
            while data[off] != 0:
                off += data[off] + 1
            off += 5
            for _ in range(ancount):
                if data[off] & 0xC0 == 0xC0:
                    off += 2
                else:
                    while data[off] != 0:
                        off += data[off] + 1
                    off += 1
                rtype, _rclass, _ttl, rdlen = struct.unpack(
                    ">HHIH", data[off:off + 10])
                off += 10
                if rtype == qtype:
                    answers.append(data[off:off + rdlen])
                off += rdlen
        return answers
    finally:
        s.close()


def main():
    args = sys.argv[1:]
    if not args:
        sys.stderr.write(__doc__)
        return 2
    cmd = args.pop(0)
    dev = None
    if args and args[0] == "--dev":
        if len(args) < 2:
            return 2
        dev = args[1]
        args = args[2:]

    if cmd == "probe" and len(args) >= 2:
        prefix, targets = args[0], args[1:]
        for t in targets:
            try:
                addr = embed(prefix, t)
                dns_query(addr, "example.com", 1, dev=dev)
                print(prefix)
                return 0
            except Exception:
                continue
        return 1
    if cmd == "rfc7050" and args:
        for srv in args:
            try:
                for raw in dns_query(srv, "ipv4only.arpa", 28):
                    if len(raw) == 16:
                        p = extract_prefix(raw)
                        if p:
                            print(p)
                            return 0
            except Exception:
                continue
        return 1
    if cmd == "dns4" and args:
        for srv in args:
            try:
                dns_query(srv, "example.com", 1, dev=dev)
                print(srv)
                return 0
            except Exception:
                continue
        return 1
    if cmd == "embed" and len(args) == 2:
        print(embed(args[0], args[1]))
        return 0
    sys.stderr.write(__doc__)
    return 2


if __name__ == "__main__":
    raise SystemExit(main())
