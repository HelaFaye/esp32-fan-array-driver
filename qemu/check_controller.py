#!/usr/bin/env python3
"""Boot a controller-enabled hub image in qemu_esp32 and check the Core 1 control task runs.

usage: check_controller.py MERGED_FLASH.bin WORKDIR [run|hang]

run (default): the image is built with qemu/sdkconfig.controller-fixture (synthetic profile,
all targets 0 RPM). The check passes when the control task initializes LEDC and tach without
errors, subscribes to the Task Watchdog, keeps reporting status past the 5 s watchdog
timeout, and nothing panics.

hang: the image also has qemu/sdkconfig.controller-hang-fixture. Three seconds into the loop
the control task stops feeding the watchdog; the check passes when the Task Watchdog reports
fan_rt_ctrl and the firmware panics. This needs qemu_esp32 with patch 0045 (ESP32-S3 MWDT
stages take effect without CONF_UPDATE_EN).

Neither mode says anything about PWM waveforms, fan response or pin states through reset.
"""
from __future__ import annotations
import os
import re
import sys
ROOT=os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0,os.path.join(ROOT,"qemu_esp32","firmware"))
from boards import boot  # noqa: E402
TWDT_FIRED=r"Task watchdog got triggered"
PANIC=r"Guru Meditation|Backtrace:|assert failed|abort\(\) was called|"+TWDT_FIRED
INIT_ERRORS=(r"profile rejected|initialization failed|could not establish zero-duty outputs|"
             r"LEDC duty update failed|task watchdog subscription failed|controller time error")
def fail(node,msg):
    print(node.log()[-8000:],file=sys.stderr); print(node.qemu_output()[-4000:],file=sys.stderr)
    raise AssertionError(msg)
def main() -> int:
    if len(sys.argv) not in (3,4) or (len(sys.argv)==4 and sys.argv[3] not in ("run","hang")):
        print(__doc__,file=sys.stderr); return 2
    flash=os.path.abspath(sys.argv[1]); workdir=os.path.abspath(sys.argv[2])
    mode=sys.argv[3] if len(sys.argv)==4 else "run"
    os.makedirs(workdir,exist_ok=True)
    node=boot("esp32s3-supermini",flash,workdir,name=f"fan-hub-controller-{mode}",no_reboot=True)
    try:
        if node.wait_for(r"FAN_HUB_READY channels=4 outputs=controller-gated",timeout=45) is None:
            fail(node,"hub did not report controller-gated outputs")
        if node.wait_for(r"real-time controller running on CPU 1",timeout=10) is None:
            fail(node,"Core 1 control task did not start")
        if node.wait_for(r"FAN_CONTROL ch=3 status=",timeout=15) is None:
            fail(node,"control loop did not report status")
        if mode=="hang":
            if node.wait_for(r"FAN_CONTROL_TWDT_SELFTEST hanging control task",timeout=15) is None:
                fail(node,"self-test hang was not reached")
            # 5 s Task Watchdog timeout, with margin for emulation.
            if node.wait_for(TWDT_FIRED,timeout=30) is None:
                fail(node,"Task Watchdog did not fire for the hung control task")
            if node.wait_for(r"task_wdt:\s+- fan_rt_ctrl \(CPU 1\)",timeout=5) is None:
                fail(node,"Task Watchdog report does not name fan_rt_ctrl on CPU 1")
            if node.wait_for(r"Backtrace:|Rebooting",timeout=15) is None:
                fail(node,"Task Watchdog did not panic")
            print("ESP32-S3 fan hub controller Task Watchdog hang check passed")
            print("\n".join(node.log().splitlines()[-20:])); return 0
        # Run past the 5 s Task Watchdog timeout, as qemu/check.py does.
        if node.wait_for(r"FAN_HUB_HEARTBEAT uptime_ms=\d{5,}",timeout=120) is None:
            fail(node,"firmware did not stay up for 10 s")
        log=node.log()
        if re.search(INIT_ERRORS,log):
            fail(node,"control task reported an initialization or runtime error")
        if re.search(PANIC,log,re.IGNORECASE):
            fail(node,"firmware panicked or the Task Watchdog fired")
        # Status is logged once a second; the loop must still be reporting after 10 s.
        if len(re.findall(r"FAN_CONTROL ch=0 status=",log))<8:
            fail(node,"control loop stopped reporting before 10 s")
        print("ESP32-S3 fan hub controller QEMU check passed")
        print("\n".join(log.splitlines()[-20:])); return 0
    finally: node.stop()
if __name__=="__main__": raise SystemExit(main())
