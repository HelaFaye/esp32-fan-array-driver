#!/usr/bin/env python3
"""Boot a controller-enabled hub image in qemu_esp32 and check the control-task Task Watchdog.

usage: check_controller.py MERGED_FLASH.bin WORKDIR {run|hang}

run:  the watchdog is armed, the control loop keeps feeding it past several timeouts, and
      nothing panics.
hang: (image built with CONFIG_FAN_CONTROLLER_TWDT_SELFTEST_HANG) the task stops feeding it,
      and the Task Watchdog reports fan_rt_ctrl and panics.

QEMU shows the watchdog and panic path only. It does not show what the PWM pins or fans do
through the reset.
"""
from __future__ import annotations
import os
import re
import sys
import time
ROOT=os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0,os.path.join(ROOT,"qemu_esp32","firmware"))
from boards import boot  # noqa: E402
PANIC=r"Guru Meditation|Backtrace:|assert failed|abort\(\) was called"
TWDT_FIRED=r"Task watchdog got triggered"
def fail(node,msg):
    print(node.log()[-8000:],file=sys.stderr); print(node.qemu_output()[-4000:],file=sys.stderr)
    raise AssertionError(msg)
def main() -> int:
    if len(sys.argv)!=4 or sys.argv[3] not in ("run","hang"):
        print(__doc__,file=sys.stderr); return 2
    flash=os.path.abspath(sys.argv[1]); workdir=os.path.abspath(sys.argv[2]); mode=sys.argv[3]
    os.makedirs(workdir,exist_ok=True)
    node=boot("esp32s3-supermini",flash,workdir,name=f"fan-hub-{mode}",no_reboot=True)
    try:
        m=node.wait_for(r"FAN_CONTROL_TWDT armed timeout_ms=(\d+) panic=1",timeout=45)
        if m is None: fail(node,"control task did not arm the Task Watchdog")
        timeout_s=int(m.group(1))/1000
        if node.wait_for(r"FAN_HUB_READY channels=4 outputs=controller-gated",timeout=10) is None:
            fail(node,"hub did not report controller-gated outputs")
        if mode=="run":
            if node.wait_for(r"FAN_CONTROL ch=3 status=",timeout=15) is None:
                fail(node,"control loop did not report status")
            # Stay up for several watchdog periods; the loop must keep feeding it.
            time.sleep(max(4*timeout_s,4.0))
            log=node.log()
            if re.search(TWDT_FIRED,log) or re.search(PANIC,log,re.IGNORECASE):
                fail(node,"Task Watchdog fired or firmware panicked while the loop was running")
            if len(re.findall(r"FAN_CONTROL ch=0 status=",log))<3:
                fail(node,"control loop stopped reporting")
            print("controller Task Watchdog run check passed")
        else:
            if node.wait_for(r"FAN_CONTROL_TWDT_SELFTEST hanging control task",timeout=15) is None:
                fail(node,"self-test hang was not reached")
            if node.wait_for(TWDT_FIRED,timeout=4*timeout_s+10) is None:
                fail(node,"Task Watchdog did not fire for the hung control task")
            if node.wait_for(r"fan_rt_ctrl",timeout=5,after=0) is None:
                fail(node,"Task Watchdog report does not name fan_rt_ctrl")
            if node.wait_for(PANIC+r"|Rebooting",timeout=10) is None:
                fail(node,"Task Watchdog did not panic")
            print("controller Task Watchdog hang check passed")
        print("\n".join(node.log().splitlines()[-25:])); return 0
    finally: node.stop()
if __name__=="__main__": raise SystemExit(main())
