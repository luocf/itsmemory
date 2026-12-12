#!/usr/bin/env python3
"""
ROS 2 ↔ NeuroMem embodiment bridge (optional runtime).

Maps common robot middleware signals onto UpdateEmbodimentState gRPC.
Works in two modes:
  - --mock: no rclpy / no server required (CI + laptop)
  - ros2: subscribe to topics when rclpy is installed

Memory layer stays non-actuation (ADR-R01).
"""

from __future__ import annotations

import argparse
import json
import sys
import time
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, Callable, Dict, Optional

ROOT = Path(__file__).resolve().parents[4]
sys.path.insert(0, str(ROOT / "benchmarks"))

TOPIC_MAP = {
    "place": "/neuromem/place_id",
    "battery": "/neuromem/battery_pct",
    "mode": "/neuromem/mode",
    "estop": "/neuromem/emergency_stop",
    "humans": "/neuromem/human_count",
}


@dataclass
class EmbodimentSample:
    place_id: str = "home_unknown"
    battery_pct: float = 50.0
    mode: str = "assisting"
    emergency_stop: bool = False
    human_count: int = 0
    ambient_c: Optional[float] = None
    home_id: str = "home_demo"
    robot_id: str = "robot_sim_01"
    extras: Dict[str, Any] = field(default_factory=dict)

    def to_dict(self) -> Dict[str, Any]:
        payload: Dict[str, Any] = {
            "place_id": self.place_id,
            "battery_pct": float(self.battery_pct),
            "mode": self.mode,
            "emergency_stop": bool(self.emergency_stop),
            "human_count": int(self.human_count),
            "home_id": self.home_id,
            "robot_id": self.robot_id,
        }
        if self.ambient_c is not None:
            payload["ambient_c"] = float(self.ambient_c)
        payload.update(self.extras)
        return payload


def push_sample(
    sample: EmbodimentSample,
    *,
    endpoint: str = "127.0.0.1:50051",
    start_session: bool = False,
    session_id: str = "",
    dry_run: bool = False,
) -> Dict[str, Any]:
    if dry_run:
        return {"dry_run": True, "endpoint": endpoint, "state": sample.to_dict(), "error_code": 0}
    from neuromem_client import NeuroMemClient

    client = NeuroMemClient(endpoint=endpoint, allow_fallback=False)
    kwargs = sample.to_dict()
    kwargs["start_session"] = start_session
    kwargs["session_id"] = session_id
    result = client.update_embodiment_state(**kwargs)
    return result if isinstance(result, dict) else {"result": result, "error_code": 0}


def map_ros_message(topic_key: str, data: Any, sample: EmbodimentSample) -> EmbodimentSample:
    if topic_key == "place":
        sample.place_id = str(data)
    elif topic_key == "battery":
        sample.battery_pct = float(data)
    elif topic_key == "mode":
        sample.mode = str(data)
    elif topic_key == "estop":
        sample.emergency_stop = bool(data)
    elif topic_key == "humans":
        sample.human_count = int(data)
    else:
        sample.extras[topic_key] = data
    return sample


def run_mock_loop(
    *,
    endpoint: str,
    hz: float,
    ticks: int,
    dry_run: bool,
    home_id: str,
    robot_id: str,
    on_tick: Optional[Callable[[EmbodimentSample, Dict[str, Any]], None]] = None,
) -> Dict[str, Any]:
    sample = EmbodimentSample(
        place_id="home_entry",
        battery_pct=95.0,
        mode="patrol",
        home_id=home_id,
        robot_id=robot_id,
    )
    results = []
    period = 1.0 / max(hz, 0.1)
    for i in range(max(1, ticks)):
        sample.battery_pct = max(5.0, sample.battery_pct - 1.5)
        if i == 2:
            sample.place_id = "home_kitchen"
            sample.mode = "assisting"
        if i == 4:
            sample.emergency_stop = True
            sample.mode = "emergency_stop"
        if i == 5:
            sample.emergency_stop = False
            sample.mode = "assisting"
        # Exercise topic mapping helpers (same as ROS callbacks would).
        map_ros_message("battery", sample.battery_pct, sample)
        out = push_sample(sample, endpoint=endpoint, dry_run=dry_run)
        results.append(out)
        if on_tick:
            on_tick(sample, out)
        if i + 1 < ticks and not dry_run:
            time.sleep(period)
    return {
        "mode": "mock_loop",
        "ticks": ticks,
        "dry_run": dry_run,
        "topic_map": TOPIC_MAP,
        "last": results[-1] if results else {},
        "ok": all(int(r.get("error_code", 1)) == 0 for r in results) if results else False,
    }


def try_run_ros2(args: argparse.Namespace) -> int:
    try:
        import rclpy
        from rclpy.node import Node
        from std_msgs.msg import Bool, Float32, Int32, String
    except ImportError:
        print("rclpy not installed — use --mock", file=sys.stderr)
        return 2

    class NeuroMemBridgeNode(Node):
        def __init__(self) -> None:
            super().__init__("neuromem_robot_bridge")
            self.sample = EmbodimentSample(home_id=args.home, robot_id=args.robot)
            self.endpoint = args.endpoint
            self.dry_run = args.dry_run
            self.create_subscription(String, args.topic_place, self._on_place, 10)
            self.create_subscription(Float32, args.topic_battery, self._on_battery, 10)
            self.create_subscription(String, args.topic_mode, self._on_mode, 10)
            self.create_subscription(Bool, args.topic_estop, self._on_estop, 10)
            self.create_subscription(Int32, args.topic_humans, self._on_humans, 10)
            self.create_timer(1.0 / max(args.hz, 0.1), self._flush)

        def _on_place(self, msg: Any) -> None:
            map_ros_message("place", msg.data, self.sample)

        def _on_battery(self, msg: Any) -> None:
            map_ros_message("battery", msg.data, self.sample)

        def _on_mode(self, msg: Any) -> None:
            map_ros_message("mode", msg.data, self.sample)

        def _on_estop(self, msg: Any) -> None:
            map_ros_message("estop", msg.data, self.sample)

        def _on_humans(self, msg: Any) -> None:
            map_ros_message("humans", msg.data, self.sample)

        def _flush(self) -> None:
            out = push_sample(self.sample, endpoint=self.endpoint, dry_run=self.dry_run)
            self.get_logger().info(
                f"pushed error_code={out.get('error_code')} place={self.sample.place_id}"
            )

    rclpy.init()
    node = NeuroMemBridgeNode()
    try:
        rclpy.spin(node)
    finally:
        node.destroy_node()
        rclpy.shutdown()
    return 0


def parse_args(argv: Optional[list] = None) -> argparse.Namespace:
    p = argparse.ArgumentParser(description="ROS2 NeuroMem embodiment bridge")
    p.add_argument("--endpoint", default="127.0.0.1:50051")
    p.add_argument("--home", default="home_demo")
    p.add_argument("--robot", default="robot_sim_01")
    p.add_argument("--hz", type=float, default=2.0)
    p.add_argument("--dry-run", action="store_true", help="Do not call gRPC")
    p.add_argument("--mock", action="store_true", help="CI mock loop without rclpy")
    p.add_argument("--mock-live", action="store_true", help="Mock loop but call real gRPC")
    p.add_argument("--ticks", type=int, default=6)
    p.add_argument("--topic-place", default=TOPIC_MAP["place"])
    p.add_argument("--topic-battery", default=TOPIC_MAP["battery"])
    p.add_argument("--topic-mode", default=TOPIC_MAP["mode"])
    p.add_argument("--topic-estop", default=TOPIC_MAP["estop"])
    p.add_argument("--topic-humans", default=TOPIC_MAP["humans"])
    return p.parse_args(argv)


def main(argv: Optional[list] = None) -> int:
    args = parse_args(argv)
    if args.mock or args.mock_live:
        report = run_mock_loop(
            endpoint=args.endpoint,
            hz=args.hz,
            ticks=args.ticks,
            dry_run=not args.mock_live,
            home_id=args.home,
            robot_id=args.robot,
        )
        print(json.dumps(report, ensure_ascii=False, indent=2))
        return 0 if report.get("ok") else 1
    return try_run_ros2(args)


if __name__ == "__main__":
    raise SystemExit(main())
