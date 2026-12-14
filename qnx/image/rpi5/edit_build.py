"""Edit a copy of the Pi 5 BSP build file for MIDAIR (scripts/build-rpi5-image.sh).

Usage: python3 qnx/image/rpi5/edit_build.py BSP_BUILD OUT_BUILD OPEN(0|1)
  - io-sock start lines in the boot script are commented out (slm starts io-sock after lockoutd),
  - the GPIO server is started with the security type rpi_gpio_t,
  - qnx/image/rpi5/midair-start.build goes at the end of the boot script,
  - qnx/image/rpi5/midair-files.build is appended to the file list,
  - unless OPEN, the compiled policy is added to the image.
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))


def edit(text: str, open_policy: bool) -> str:
    lines = text.splitlines()
    out, in_script, inserted = [], False, False
    start = open(os.path.join(HERE, "midair-start.build")).read().splitlines()
    for ln in lines:
        code = ln.split("#", 1)[0]
        if re.match(r"\s*\[\+script\]", code):
            in_script = True
        if in_script and re.search(r"(^|\s|/)io-sock(\s|$)", code):
            out.append("# MIDAIR: started by slm after lockoutd: " + ln.strip())
            continue
        if in_script and re.search(r"(^|\s|/)rpi_gpio(\s|$)", code) and "on -T" not in code:
            ln = re.sub(r"^(\s*)", r"\1on -T rpi_gpio_t ", ln, count=1)
        if in_script and code.strip() == "}" and not inserted:
            out.extend(start)
            inserted = True
            in_script = False
        out.append(ln)
    if not inserted:
        raise ValueError("could not find the end of the boot script block")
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
