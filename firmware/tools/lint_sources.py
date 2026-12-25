#!/usr/bin/env python3
"""Source rules for the hardware-free components. Standard library only.

Usage: lint_sources.py <components dir> [<object dir>]

Checks, for every component that is not vendored:
  1. Only these headers are included: <stdbool.h> <stddef.h> <stdint.h>
     <string.h> <limits.h>, and project headers "sb_*.h" (plus "qrcodegen.h"
     in qrlayout). So no ESP-IDF, FreeRTOS, hardware or stdio header can
     slip in.
  2. No dynamic allocation: malloc, calloc, realloc, free, alloca, strdup.
  3. No floating point: the words float and double do not appear in code.
  4. Every component has a CMakeLists.txt that calls idf_component_register.
For every component, vendored ones too:
  5. No dynamic allocation (rule 2).
With an object dir (the plain build's comp/ folder):
  6. Every external symbol the objects define starts with sb_ (qrcodegen_ in
     the vendored encoder).
  7. No function can reach itself (no recursion), from the call graph that
     gcc writes with -fcallgraph-info. Checked on our components only.
Exit status 0 when clean, 1 with a list of findings otherwise.
"""
import os
import re
import subprocess
import sys

VENDORED = {"qrcodegen"}
ALLOWED_SYSTEM = {"stdbool.h", "stddef.h", "stdint.h", "string.h", "limits.h"}
ALLOC = re.compile(r"\b(malloc|calloc|realloc|free|alloca|strdup|aligned_alloc)\s*\(")
FLOAT = re.compile(r"\b(float|double)\b")
INCLUDE = re.compile(r'^\s*#\s*include\s*([<"])([^>"]+)[>"]')


def strip_comments_and_strings(text: str) -> str:
    """Blank out comments, string and character literals, keeping line breaks."""
    out = []
    i, n = 0, len(text)
    while i < n:
        c = text[i]
        if text.startswith("/*", i):
            j = text.find("*/", i + 2)
            j = n if j < 0 else j + 2
            out.append("".join(ch if ch == "\n" else " " for ch in text[i:j]))
            i = j
        elif text.startswith("//", i):
            j = text.find("\n", i)
            j = n if j < 0 else j
            out.append(" " * (j - i))
            i = j
        elif c in "\"'":
            j = i + 1
            while j < n and text[j] != c:
                j += 2 if text[j] == "\\" else 1
            j = min(j + 1, n)
            out.append(c + " " * (j - i - 2) + c if j - i >= 2 else c)
            i = j
        else:
            out.append(c)
            i += 1
    return "".join(out)


def lint_text(comp: str, path: str, findings: list) -> None:
    with open(path, encoding="utf-8") as f:
        raw = f.read()
    code = strip_comments_and_strings(raw)
    vendored = comp in VENDORED
    for num, (raw_line, line) in enumerate(zip(raw.splitlines(), code.splitlines()), 1):
        if ALLOC.search(line):
            findings.append(f"{path}:{num}: dynamic allocation: {raw_line.strip()}")
        if vendored:
            continue
        m = INCLUDE.match(raw_line)
        if m:
            kind, name = m.group(1), m.group(2)
            ok = (name in ALLOWED_SYSTEM) if kind == "<" else (
                re.fullmatch(r"sb_[a-z0-9_]+\.h", name) is not None
                or (name == "qrcodegen.h" and comp == "qrlayout"))
            if not ok:
                findings.append(f"{path}:{num}: include not allowed here: {name}")
        if FLOAT.search(line):
            findings.append(f"{path}:{num}: floating point: {raw_line.strip()}")


def lint_symbols(obj_dir: str, findings: list) -> None:
    for root, _dirs, files in os.walk(obj_dir):
        for name in sorted(files):
            if not name.endswith(".o"):
                continue
            path = os.path.join(root, name)
            comp = os.path.relpath(path, obj_dir).split(os.sep)[0]
            prefix = "qrcodegen_" if comp in VENDORED else "sb_"
            res = subprocess.run(["nm", "-g", "--defined-only", path],
                                 capture_output=True, text=True, check=True)
            for line in res.stdout.splitlines():
                parts = line.split()
                sym = parts[-1]
                if not sym.startswith(prefix):
                    findings.append(f"{path}: external symbol without {prefix} prefix: {sym}")


def lint_recursion(obj_dir: str, findings: list) -> None:
    """Find cycles in the call graph from gcc's .ci files (VCG format)."""
    edges = {}
    titles = {}
    node_re = re.compile(r'node:\s*\{\s*title:\s*"([^"]+)"\s*label:\s*"([^"\\]+)')
    edge_re = re.compile(r'edge:\s*\{\s*sourcename:\s*"([^"]+)"\s*targetname:\s*"([^"]+)"')
    seen_ci = False
    for root, _dirs, files in os.walk(obj_dir):
        comp = os.path.relpath(root, obj_dir).split(os.sep)[0]
        if comp in VENDORED:
            continue
        for name in files:
            if not name.endswith(".ci"):
                continue
            seen_ci = True
            with open(os.path.join(root, name), encoding="utf-8", errors="replace") as f:
                text = f.read()
            for m in node_re.finditer(text):
                titles[m.group(1)] = m.group(2)
                edges.setdefault(m.group(1), set())
            for m in edge_re.finditer(text):
                edges.setdefault(m.group(1), set()).add(m.group(2))
    if not seen_ci:
        findings.append(f"{obj_dir}: no .ci call-graph files found; recursion not checked")
        return
    # Iterative depth-first search for a back edge.
    WHITE, GREY, BLACK = 0, 1, 2
    colour = {n: WHITE for n in edges}
    for start in sorted(edges):
        if colour[start] != WHITE:
            continue
        stack = [(start, iter(sorted(edges[start])))]
        colour[start] = GREY
        path = [start]
        while stack:
            node, it = stack[-1]
            nxt = next(it, None)
            if nxt is None:
                colour[node] = BLACK
                stack.pop()
                path.pop()
                continue
            if nxt not in edges:
                continue  # external function (memcpy, a callback)
            if colour[nxt] == GREY:
                cyc = path[path.index(nxt):] + [nxt]
                findings.append("recursion: " + " -> ".join(titles.get(c, c) for c in cyc))
            elif colour[nxt] == WHITE:
                colour[nxt] = GREY
                stack.append((nxt, iter(sorted(edges[nxt]))))
                path.append(nxt)


def main() -> int:
    if len(sys.argv) not in (2, 3):
        print(__doc__, file=sys.stderr)
        return 2
    comp_dir = sys.argv[1]
    findings = []
    files = 0
    for comp in sorted(os.listdir(comp_dir)):
        cdir = os.path.join(comp_dir, comp)
        if not os.path.isdir(cdir):
            continue
        cmake = os.path.join(cdir, "CMakeLists.txt")
        if not os.path.isfile(cmake):
            findings.append(f"{cdir}: no CMakeLists.txt")
        else:
            with open(cmake, encoding="utf-8") as f:
                if "idf_component_register" not in f.read():
                    findings.append(f"{cmake}: does not call idf_component_register")
        for root, _dirs, names in os.walk(cdir):
            for name in sorted(names):
                if name.endswith((".c", ".h")):
                    files += 1
                    lint_text(comp, os.path.join(root, name), findings)
    if len(sys.argv) == 3:
        lint_symbols(sys.argv[2], findings)
        lint_recursion(sys.argv[2], findings)
    for f in findings:
        print("LINT:", f)
    print(f"[lint] {files} source files checked, {len(findings)} findings: "
          f"{'PASS' if not findings else 'FAIL'}")
    return 1 if findings else 0


if __name__ == "__main__":
    sys.exit(main())
