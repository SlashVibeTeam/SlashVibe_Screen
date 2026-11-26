import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

DEVICE_TOOLS = Path(__file__).resolve().parents[2] / "creator_tools" / "device"


def lock_state_from_another_process(path):
    probe = """
import fcntl, sys
with open(sys.argv[1], "r+") as handle:
    try:
        fcntl.lockf(handle, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except BlockingIOError:
        print("busy")
    else:
        print("available")
"""
    return subprocess.check_output(
        [sys.executable, "-c", probe, str(path)], text=True, timeout=5
    ).strip()


@unittest.skipUnless(os.name == "posix", "POSIX record locks")
@unittest.skipUnless((DEVICE_TOOLS / "send_usb_ota.py").is_file(), "Requires local maintainer device tools")
class PortLeaseTest(unittest.TestCase):
    def test_local_conflict_preserves_kernel_lock_until_owner_releases(self):
        sys.path.insert(0, str(DEVICE_TOOLS))
        from send_usb_ota import OtaPortBusyError, PortLease

        with tempfile.TemporaryDirectory() as directory:
            port = str(Path(directory) / "screen")
            with PortLease(port, directory) as owner:
                with self.assertRaises(OtaPortBusyError):
                    PortLease(port, directory).acquire()
                self.assertEqual(lock_state_from_another_process(owner.path), "busy")
            self.assertEqual(lock_state_from_another_process(owner.path), "available")


if __name__ == "__main__":
    unittest.main()
