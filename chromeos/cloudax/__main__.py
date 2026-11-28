"""Entry point:  cloudax            -> desktop app (GTK 4)
               cloudax --headless -> sharing/agent only, no window (e.g. as a systemd --user service)
"""

import signal
import sys
import threading

from .core import Core


def main() -> int:
    core = Core()
    if "--headless" in sys.argv:
        core.start()
        if not core.store.get("sharing"):
            core.set_sharing(True)
        print(f"CloudAx sharing on port {core.agent.port or '-'} · key {core.identity.fingerprint}", flush=True)
        stop = threading.Event()
        signal.signal(signal.SIGTERM, lambda *_: stop.set())
        signal.signal(signal.SIGINT, lambda *_: stop.set())
        stop.wait()
        core.stop()
        return 0
    try:
        from .ui import App
    except (ImportError, ValueError) as e:
        print("CloudAx needs GTK 4 and libadwaita: sudo apt install python3-gi gir1.2-gtk-4.0 gir1.2-adw-1\n" + str(e), file=sys.stderr)
        return 1
    core.start()
    return App(core).run([a for a in sys.argv if a != "--headless"])


if __name__ == "__main__":
    sys.exit(main())
