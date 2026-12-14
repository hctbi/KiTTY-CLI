"""Regras de realce do KiTTY, independentes da interface de terminal."""

import re

# A ordem corresponde a kitty_syntax.c: regras posteriores têm precedência.
RULES = (
    ("ERROR", 31, True), ("down", 31, False), ("FATAL", 31, True),
    ("FAILED", 31, True), ("CRITICAL", 31, True),
    ("err-disabled", 31, False), ("disabled", 31, False),
    ("WARNING", 33, True), ("WARN", 33, True), ("notconnect", 33, False),
    ("SUCCESS", 32, False), ("PASSED", 32, False), ("OK", 32, False),
    ("up", 32, False), ("connected", 32, False), ("INFO", 36, False),
    ("trunk", 35, False),
)

PORT = re.compile(r"(?:Gi|GigabitEthernet|Fa|FastEthernet|Te|Eth)[0-9]+(?:/[0-9]+)+", re.I | re.ASCII)


def spans(text):
    """Retorna intervalos (início, fim, cor ANSI, negrito) de texto simples.

    As posições são índices de caracteres Python, não colunas de terminal.
    O chamador deve separar as sequências de controle antes de usar a função.
    """
    styles = [None] * len(text)
    for keyword, color, bold in RULES:
        pattern = r"(?<![A-Za-z0-9_])" + re.escape(keyword) + r"(?![A-Za-z0-9_])"
        for match in re.finditer(pattern, text, re.IGNORECASE | re.ASCII):
            styles[match.start():match.end()] = [(color, bold)] * len(match.group())
    for match in PORT.finditer(text):
        styles[match.start():match.end()] = [(36, False)] * len(match.group())
    result = []
    start = 0
    while start < len(styles):
        style = styles[start]
        end = start + 1
        while end < len(styles) and styles[end] == style:
            end += 1
        if style is not None:
            result.append((start, end, *style))
        start = end
    return result
