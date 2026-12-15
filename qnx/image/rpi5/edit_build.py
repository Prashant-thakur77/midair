"""Edit a copy of the Pi 5 BSP build file for MIDAIR (scripts/build-rpi5-image.sh).

Usage: python3 qnx/image/rpi5/edit_build.py BSP_BUILD OUT_BUILD OPEN(0|1)
  - io-sock start lines are commented out (slm starts io-sock after lockoutd),
  - the GPIO server, if the file starts one, gets the security type rpi_gpio_t,
  - cores 1-3 are declared as one cluster (-c prot:0xe), so the protection run masks are accepted,
  - qnx/image/rpi5/midair-start.build goes into the boot script before the network, or at its end,
  - qnx/image/rpi5/midair-files.build is appended to the file list,
  - unless OPEN, the compiled policy is added to the image.
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))


def edit(text: str, open_policy: bool) -> str:
    """Two BSP layouts: io-sock started in the boot script itself, or by an inline net_start.sh the boot
    script calls (the Pi 5 BSP). In the second, MIDAIR starts before that call and net_start.sh waits for
    the io-sock that slm brings up after lockoutd."""
    lines = text.splitlines()
    out, block, inserted = [], None, False          # block: None, "boot" (the boot script) or "inline" (a file)
    start = open(os.path.join(HERE, "midair-start.build")).read().splitlines()
    boot_image = False
    if not re.search(r"^[^#\n]*\bmount\b.*\s/data\b", text, re.M):
        start.insert(0, "mount -t qnx6 /dev/sd0t179 /data      # MIDAIR's data partition: programs, settings, the lock")
    net = re.search(r"^net_start\.sh\s*=\s*\{(.*?)^\}", text, re.M | re.S)
    if net:     # the Ethernet PHY's reset pin must be set before slm starts io-sock
        start[0:0] = [x.strip() for x in net.group(1).splitlines() if x.strip().startswith("gpio-rp1 ")]
    for ln in lines:
        code = ln.split("#", 1)[0]
        if re.match(r"\s*\[\+script\]", code):
            block = "boot"
        elif block is None and re.match(r"\s*(\[[^\]]*\]\s*)?[\w./-]+\.sh\s*=\s*\{", code):
            block = "inline"
        if re.search(r"(^|\s)startup-bcm2712\S*\s", code) and "-c prot:" not in code:
            # cores 1-3 for the protection processes' run masks (rt.h)
            ln = re.sub(r"(startup-bcm2712\S*)", r"\1 -c prot:0xe", ln, count=1)
            boot_image = True
        if block and re.search(r"(^|\s|/)io-sock\s+-", code):
            out.append("# MIDAIR: started by slm after lockoutd: " + ln.strip())
            if block == "inline":
                out.append("waitfor /dev/socket 30")
            continue
        if block == "boot" and re.search(r"(^|\s|/)rpi_gpio(\s|$)", code) and "on -T" not in code:
            ln = re.sub(r"^(\s*)", r"\1on -T rpi_gpio_t ", ln, count=1)
        if block == "boot" and not inserted and (code.strip() == "}" or re.search(r"/net_start\.sh\b", code)):
            out.extend(start)
            inserted = True
        if code.strip() == "}":
            block = None
        out.append(ln)
    if not inserted:
        raise ValueError("could not find the end of the boot script block")
    if not boot_image:
        raise ValueError("no startup-bcm2712 line: this is not a Raspberry Pi 5 boot image")
    out.extend(open(os.path.join(HERE, "midair-files.build")).read().splitlines())
    if not open_policy:
        out.append("/proc/boot/secpolicy.bin=build-image/rpi5/policy.bin")
    return "\n".join(out) + "\n"


if __name__ == "__main__":
    src, dst, op = sys.argv[1], sys.argv[2], sys.argv[3] == "1"
    try:
        result = edit(open(src).read(), op)
    except ValueError as e:
        sys.exit(f"build-rpi5-image: {e}")
    open(dst, "w").write(result)
