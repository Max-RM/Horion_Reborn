"""Masked byte patterns used by both x86 profile checkers."""

import re


def signature_hits(data, tokens, start, end):
    checks = []
    anchor_at = 0
    anchor = bytes()
    run = bytearray()
    for index, token in enumerate(tokens):
        if not re.fullmatch(r"[0-9A-F?]{2}", token):
            raise ValueError(f"invalid signature byte {token!r}")
        mask = (0xF0 if token[0] != "?" else 0) | (0x0F if token[1] != "?" else 0)
        value = int(token.replace("?", "0"), 16)
        checks.append((mask, value))
        if mask == 0xFF:
            run.append(value)
            if len(run) > len(anchor):
                anchor = bytes(run)
                anchor_at = index + 1 - len(anchor)
        else:
            run.clear()
    if not checks:
        raise ValueError("empty signature")
    if not anchor:
        for position in range(start, end - len(checks) + 1):
            if all(data[position + i] & mask == value for i, (mask, value) in enumerate(checks)):
                yield position
        return

    hit = data.find(anchor, start + anchor_at, end)
    while hit != -1:
        position = hit - anchor_at
        if position + len(checks) <= end and all(data[position + i] & mask == value for i, (mask, value) in enumerate(checks)):
            yield position
        hit = data.find(anchor, hit + 1, end)
