#!/usr/bin/env python3
"""Boot the ESP32-S3 hub firmware in qemu_esp32 and check its startup diagnostics."""
from __future__ import annotations
import os
import re
import sys
ROOT=os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0,os.path.join(ROOT,"qemu_esp32","firmware"))
from boards import boot  # noqa: E402
def main() -> int:
    if len(sys.argv)!=3:
        print("usage: python3 qemu/check.py MERGED_FLASH.bin WORKDIR",file=sys.stderr); return 2
    flash=os.path.abspath(sys.argv[1]); workdir=os.path.abspath(sys.argv[2])
    os.makedirs(workdir,exist_ok=True)
    node=boot("esp32s3-supermini",flash,workdir,name="fan-hub",no_reboot=True)
    try:
        if node.wait_for(r"FAN_HUB_READY channels=4 outputs=disabled",timeout=45) is None:
            print(node.log()[-8000:],file=sys.stderr); print(node.qemu_output()[-4000:],file=sys.stderr)
            raise AssertionError("hub firmware did not reach FAN_HUB_READY")
        log=node.log()
        phases=re.findall(r"FAN_PHASE_PLAN channel=(\d+) phase_q16=0x([0-9a-fA-F]{4})",log)
        expected=[(str(i),f"{(i*65536//4):04x}") for i in range(4)]
        # UART0 and USB serial may mirror the same ESP-IDF console output.
        # Collapse exact duplicate records before checking the four-channel plan.
        phases=list(dict.fromkeys(phases))
        if phases!=expected: raise AssertionError(f"phase plan mismatch: {phases!r} != {expected!r}")
        if "outputs=disabled reason=hardware-profile-pending" not in log:
            raise AssertionError("firmware did not report output hardware gate")
        # Run past the 5 s Task Watchdog timeout in emulated time (heartbeat
        # uptime >= 10,000 ms) and check for panics. From qemu_esp32 patch 0045
        # the emulator can fire the watchdog, so this also catches a false
        # trigger; qemu/check_controller.py's hang mode checks that it fires.
        if node.wait_for(r"FAN_HUB_HEARTBEAT uptime_ms=\d{5,}",timeout=120) is None:
            print(node.log()[-8000:],file=sys.stderr); print(node.qemu_output()[-4000:],file=sys.stderr)
            raise AssertionError("firmware did not report a heartbeat past the task-watchdog timeout")
        log=node.log()
        if re.search(r"Guru Meditation|Backtrace:|assert failed|Task watchdog got triggered",log,re.IGNORECASE):
            raise AssertionError("firmware reported panic or assertion")
        print("ESP32-S3 fan hub QEMU boot smoke test passed")
        print("\n".join(log.splitlines()[-30:])); return 0
    finally: node.stop()
if __name__=="__main__": raise SystemExit(main())
