"""Image inputs that can be checked without the QNX SDP: the Pi 5 build-file
edit, the target configuration files and the crew PIN hash."""
import os
import subprocess
import sys

import pytest

from conftest import ROOT
from host.eval import target_conf

sys.path.insert(0, os.path.join(ROOT, "qnx", "image", "rpi5"))
import edit_build  # noqa: E402

BSP = """[image=0x80000]
[virtual=aarch64le,raw] .bootstrap = {
    startup-bcm2712-rpi5 -v
    PATH=/proc/boot procnto-smp-instr -v
}
[+script] .script = {
    slogger2
    wdtkick -W0x24:0x5A028000 # watchdog
    rpi_gpio -v
    io-sock -m phy -m fdt -d cgem
    waitfor /dev/socket/2
    mount -t qnx6 /dev/sd0t178 /data
}
io-sock
libc.so
"""


def test_rpi5_build_edit_orders_the_boot():
    out = edit_build.edit(BSP, open_policy=False).splitlines()
    script = out[out.index("[+script] .script = {"):out.index("}", out.index("[+script] .script = {")) + 1]
    code = [ln.split("#", 1)[0].strip() for ln in script]
    assert not any(c.startswith("io-sock") for c in code)                     # slm starts it, after lockoutd
    assert "on -T rpi_gpio_t rpi_gpio -v" in code
    i_wdt = next(i for i, c in enumerate(code) if c.startswith("wdtkick"))
    i_mount = next(i for i, c in enumerate(code) if c.startswith("mount"))
    i_slm = next(i for i, c in enumerate(code) if "slm" in c and c.startswith("on -T slm_t"))
    assert i_wdt < i_slm and i_mount < i_slm                                  # watchdog kept, /data mounted first
    assert "io-sock" in out                                                    # the binary stays in the image
    assert "/proc/boot/secpolicy.bin=build-image/rpi5/policy.bin" in out
    assert "/proc/boot/secpolicy.bin=build-image/rpi5/policy.bin" not in edit_build.edit(BSP, True)


# the layout of the published Pi 5 board support package: the network comes up in an inline script
BSP_NET = """[virtual=aarch64le,raw -compress] boot = {
    startup-bcm2712-rpi5 -v -u reg -a -W 5000
}
[+script] startup-script = {
    wdtkick -W0x24:0x5A028E4C
    ksh /proc/boot/net_start.sh
    [+session] ksh &
}
net_start.sh = {
#!/bin/sh
gpio-rp1 set 32 op pd dh
io-sock -m phy -m fdt -d cgem
dhcpcd -bqq
}
/sbin/io-sock=io-sock
"""


def test_rpi5_build_edit_starts_midair_before_an_inline_network_script():
    code = [ln.split("#", 1)[0].strip() for ln in edit_build.edit(BSP_NET, True).splitlines()]
    slm = next(i for i, c in enumerate(code) if c.startswith("on -T slm_t"))
    mount = next(i for i, c in enumerate(code) if c.startswith("mount -t qnx6") and c.endswith("/data"))
    assert code.index("gpio-rp1 set 32 op pd dh") < slm and mount < slm < code.index("ksh /proc/boot/net_start.sh")
    assert not any(c.startswith("io-sock -") for c in code)
    assert code.index("waitfor /dev/socket 30") < code.index("dhcpcd -bqq")   # DHCP waits for slm's io-sock
    assert "startup-bcm2712-rpi5 -c prot:0xe -v -u reg -a -W 5000" in code
    assert "/sbin/io-sock=io-sock" in code


def test_rpi5_build_edit_refuses_a_file_without_a_script_block():
    with pytest.raises(ValueError):
        edit_build.edit("[virtual=aarch64le,raw] .bootstrap = {\n}\n", True)


def test_slm_starts_lockoutd_before_io_sock_on_the_pi():
    text = open(os.path.join(ROOT, "qnx", "image", "slm-rpi5.xml")).read()
    assert text.index('name="lockoutd"') < text.index('name="io-sock"') < text.index('name="samplerd"')


def test_pin_hash_matches_lockoutd(tmp_path):
    bkrctl = os.path.join(ROOT, "build", "qnx", "bkrctl")
    if not os.path.exists(bkrctl):
        pytest.skip("needs the host build")
    for cid, pin in [(11, "4821"), (22, "7350"), (4000000000, "000000")]:
        line = subprocess.run([bkrctl, "pinhash", str(cid), pin], capture_output=True, text=True).stdout.split()
        assert int(line[1]) == target_conf.pin_hash(cid, pin)


def test_target_conf_files_load(tmp_path):
    meta = target_conf.write(str(tmp_path))
    assert [s["kind"] for s in meta["slots"]] == ["break", "fault", "quiet"]
    assert all(s["scenario"].startswith("dev-") for s in meta["slots"])        # never held-out data
    edged = os.path.join(ROOT, "build", "qnx", "edged")
    if os.path.exists(edged):
        env = dict(os.environ, MIDAIR_SHM=f"tc{os.getpid()}")
        p = subprocess.run([edged, "--conf", str(tmp_path / "farend.conf"), "--duration", "0.01"],
                           capture_output=True, text=True, env=env)
        assert p.returncode == 0, p.stderr


def test_site_calls_f1_physical_only_with_the_rig(tmp_path):
    import json
    target_conf.write(str(tmp_path / "sim"))
    site = json.load(open(tmp_path / "sim" / "site.json"))
    assert not any(f["physical"] for f in site["feeders"])          # no rig: every feeder is simulated
    target_conf.write(str(tmp_path / "rig"), rig=True)
    site = json.load(open(tmp_path / "rig" / "site.json"))
    assert [f["physical"] for f in site["feeders"]] == [True, False, False]
