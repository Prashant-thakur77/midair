"""The security policy and SLM files encode the four refusals (static check),
and the checker really catches a policy that breaks each one."""
import subprocess
import sys

import pytest

from conftest import ROOT

sys.path.insert(0, ROOT + "/tools")
import policy_check  # noqa: E402


def test_policy_and_slm_pass():
    r = policy_check.run()
    failed = [c for c in r["checks"] if not c["pass"]]
    assert not failed, failed
    assert r["total"] >= 21


def test_slm_files_are_generated_from_the_script():
    p = subprocess.run([sys.executable, ROOT + "/qnx/image/gen_slm.py", "--check"], capture_output=True, text=True)
    assert p.returncode == 0, p.stdout


BREAKS = [
    ("refusal 1", "channel_connect:slogger_t,devb_t\n};\n\n# === slm",
     "channel_connect:slogger_t,devb_t,midair_lockout_t\n};\n\n# === slm"),
    ("refusal 2", "u:2001:rw u:2002:rw } /dev/bpf", "u:2001:rw u:2002:rw u:2007:rw } /dev/bpf"),
    ("refusal 3", "u:2001:rw u:2002:rw } /dev/bpf", "u:2001:rw u:2002:rw u:2004:rw } /dev/bpf"),
    ("refusal 4", "type rpi_gpio_t;", "type rpi_gpio_t;\nallow user_root_t self:ability { channel_connect:midair_lockout_t };"),
]


@pytest.mark.parametrize("which,old,new", BREAKS, ids=[b[0] for b in BREAKS])
def test_checker_catches_a_broken_policy(tmp_path, monkeypatch, which, old, new):
    text = open(policy_check.POLICY).read()
    assert old in text
    bad = tmp_path / "bad.policy"
    bad.write_text(text.replace(old, new, 1))
    monkeypatch.setattr(policy_check, "POLICY", str(bad))
    r = policy_check.run()
    failed = [c["check"] for c in r["checks"] if not c["pass"]]
    assert any(c.startswith(which) for c in failed), failed


def test_refusal_4_against_a_system_policy(tmp_path):
    sysp = tmp_path / "system.policy"
    sysp.write_text("type user_root_t;\nallow user_root_t self:ability {\n    channel_connect:slogger_t,devb_t\n};\n")
    assert all(c["pass"] for c in policy_check.run(str(sysp))["checks"])
    sysp.write_text("type user_root_t;\nallow user_root_t self:ability {\n    channel_connect:midair_lockout_t\n};\n")
    r = policy_check.run(str(sysp))
    assert [c for c in r["checks"] if c["check"].startswith("refusal 4") and not c["pass"]]
