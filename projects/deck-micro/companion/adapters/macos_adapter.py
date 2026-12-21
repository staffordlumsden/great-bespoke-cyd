"""macOS action adapter for deck-micro.

Dispatches allow-listed actions directly via subprocess/exec (never via
AppleScript routed through Terminal, avoiding AppleEvents error -1743).
"""

from __future__ import annotations

import subprocess
from typing import Any


class MacOSAdapter:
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

        if kind == "open_app":
            app = spec.get("app")
            if not isinstance(app, str) or not app:
                return False, "invalid_app"
            proc = subprocess.run(["/usr/bin/open", "-a", app], capture_output=True, text=True, timeout=10, check=False)
            return (proc.returncode == 0), ("" if proc.returncode == 0 else f"exit_{proc.returncode}")

        return False, "unsupported_kind"
