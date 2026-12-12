#!/usr/bin/env python3
"""Minimal JUnit XML writer for CI."""

from __future__ import annotations

import html
from pathlib import Path
from typing import Any, Dict, List


def write_junit(path: Path, suite_name: str, cases: List[Dict[str, Any]]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    failures = sum(1 for c in cases if not c.get("passed", False))
    lines = [
        '<?xml version="1.0" encoding="UTF-8"?>',
        f'<testsuite name="{html.escape(suite_name)}" tests="{len(cases)}" failures="{failures}">',
    ]
    for c in cases:
        name = html.escape(str(c.get("name", "case")))
        lines.append(f'  <testcase classname="robot.automock" name="{name}">')
        if not c.get("passed", False):
            msg = html.escape(str(c.get("message", "failed")))
            lines.append(f'    <failure message="{msg}">{msg}</failure>')
        lines.append("  </testcase>")
    lines.append("</testsuite>")
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")
