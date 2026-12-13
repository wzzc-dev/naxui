#!/usr/bin/env python3
"""Query the live NaxUI GTK X11 a11y JSON property for smoke assertions."""

import ast
import json
import re
import subprocess
import sys


def load(window):
    result = subprocess.run(
        ["xprop", "-id", str(window), "_NAXUI_A11Y"],
        capture_output=True,
        text=True,
        check=False,
    )
    match = re.search(r'= (".*")\s*$', result.stdout, re.S)
    if result.returncode != 0 or not match:
        raise SystemExit(
            f"cannot read _NAXUI_A11Y from window {window}: "
            f"{result.stdout.strip() or result.stderr.strip()}"
        )
    return json.loads(ast.literal_eval(match.group(1)))


def find(node, path):
    if node["path"] == path:
        return node
    for child in node["children"]:
        found = find(child, path)
        if found is not None:
            return found
    return None


def main():
    if len(sys.argv) < 3:
        raise SystemExit(
            "usage: linux_a11y_query.py <window> "
            "status|rooty|focused|bounds <path>|json"
        )
    window = sys.argv[1]
    command = sys.argv[2]
    root = load(window)
    if command == "status":
        lines = []
        def visit(node):
            if node["label"].startswith("state inner"):
                lines.append(node["label"])
            for child in node["children"]:
                visit(child)
        visit(root)
        print(lines[0] if lines else "")
    elif command == "rooty":
        node = find(root, "0.5")
        if node is None:
            raise SystemExit("root scroll filler path 0.5 is missing")
        print(node["y"])
    elif command == "focused":
        labels = []
        def visit(node):
            if node.get("focused"):
                labels.append(node["label"])
            for child in node["children"]:
                visit(child)
        visit(root)
        print("\n".join(labels))
    elif command == "bounds":
        if len(sys.argv) != 4:
            raise SystemExit("usage: linux_a11y_query.py <window> bounds <path>")
        node = find(root, sys.argv[3])
        if node is None:
            raise SystemExit(f"a11y path {sys.argv[3]} is missing")
        print(node["x"], node["y"], node["w"], node["h"])
    elif command == "json":
        print(json.dumps(root))
    else:
        raise SystemExit(f"unknown command {command!r}")


if __name__ == "__main__":
    main()
