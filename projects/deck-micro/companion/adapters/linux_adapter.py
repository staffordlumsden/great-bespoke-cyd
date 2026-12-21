"""Ubuntu Linux action adapter for deck-micro.

Detects Wayland vs X11 session for shortcut injection (ydotool / xdotool)
and dispatches allow-listed commands directly via subprocess.
"""

from __future__ import annotations

import os
import shutil
import subprocess
from typing import Any


class LinuxAdapter:
    def __init__(self) -> None:
        self.session_type = os.environ.get("XDG_SESSION_TYPE", "").lower()
        self.has_ydotool = shutil.which("ydotool") is not None
        self.has_xdotool = shutil.which("xdotool") is not None

    def execute(self, action_id: str, spec: dict[str, Any]) -> tuple[bool, str]:
        kind = spec.get("kind", "command")
        if kind == "command":
            argv = spec.get("argv")
            if not isinstance(argv, list) or not argv or not all(isinstance(x, str) for x in argv):
                return False, "invalid_argv"
            proc = subprocess.run(argv, capture_output=True, text=True, timeout=15, check=False)
            if proc.returncode != 0:
                return False, f"exit_{proc.returncode}"
            return True, ""

        if kind == "key":
            combo = spec.get("key")
            if not isinstance(combo, str) or not combo:
                return False, "invalid_key"
            if self.session_type == "wayland" and self.has_ydotool:
                proc = subprocess.run(["ydotool", "key", combo], capture_output=True, text=True, timeout=5, check=False)
                return (proc.returncode == 0), ("" if proc.returncode == 0 else f"exit_{proc.returncode}")
            if self.has_xdotool:
                proc = subprocess.run(["xdotool", "key", combo], capture_output=True, text=True, timeout=5, check=False)
                return (proc.returncode == 0), ("" if proc.returncode == 0 else f"exit_{proc.returncode}")
            return False, "no_input_tool"

        return False, "unsupported_kind"
