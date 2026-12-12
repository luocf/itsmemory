#!/usr/bin/env python3
"""Robot tenant / guest privacy policy helpers (Mem0-style scopes)."""

from __future__ import annotations

# Sentinel robot id for host memory shared across all robots in a home.
SHARED_HOST_ROBOT = "*"


def scoped_user_id(
    home_id: str,
    user_id: str,
    *,
    robot_id: str = "robot_sim_01",
    role: str = "host",
    share_host_across_robots: bool = True,
) -> str:
    """Compose storage key: h:{home}|r:{robot}|role:{role}|u:{user}.

    Host memories collapse robot to ``*`` when share_host_across_robots is on,
    so multiple robots in the same home read/write the same host namespace.
    Guest memories stay bound to the concrete robot_id.
    """
    home = home_id or "home_default"
    robot = robot_id or "robot_default"
    r = (role or "host").lower()
    uid = user_id or "robot_user"
    if r == "host" and uid.startswith("guest_"):
        r = "guest"
    if "|u:" in uid and uid.startswith("h:"):
        return uid
    if r == "host" and share_host_across_robots:
        robot = SHARED_HOST_ROBOT
    return f"h:{home}|r:{robot}|role:{r}|u:{uid}"


def is_guest_scoped(user_id: str) -> bool:
    return "|role:guest|" in (user_id or "")


def home_prefix(home_id: str) -> str:
    return f"h:{home_id or 'home_default'}|"
