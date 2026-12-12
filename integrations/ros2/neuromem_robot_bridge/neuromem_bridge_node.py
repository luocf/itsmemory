#!/usr/bin/env python3
"""Launcher shim — prefer: ros2 run neuromem_robot_bridge bridge_node"""
from __future__ import annotations

import runpy
from pathlib import Path

runpy.run_path(
    str(Path(__file__).resolve().parent / "neuromem_robot_bridge" / "bridge_node.py"),
    run_name="__main__",
)
