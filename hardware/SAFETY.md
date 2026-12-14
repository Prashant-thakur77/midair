# Safety notes for the table-top rig

- **Low voltage only.** The only energy source is a 24 V DC supply with a current
  limit and a fuse on its output. The three-phase line peaks at about 12 V. Never
  connect any part of the rig, the boards or the sensing circuits to mains, and
  never use a mains transformer as the source.
- Fuse the DC input (3 A or the supply's limit, whichever is lower). Set the bench
  supply's current limit before connecting the DRV8313.
- The DRV8313 has its own over-current protection; leave it enabled and do not
  bypass its nFAULT handling.
- The ground plate sits on a ceramic tile with a 47 ohm resistor to neutral; the
  LED strip shows when it is energised. Nothing on the table is ever earthed
  through a person.
- The breakable span is released by a solenoid or servo. Keep hands and the camera
  out of the span's fall path while the latch is armed.
- Shunts, resistors and the probe resistors get warm under fault tests: use parts
  rated for at least twice the expected dissipation and keep them off the table
  surface.
- The rig is a model of a distribution feeder for showing behaviour; it is not a
  protection device, and nothing it does is a statement about real-grid equipment.
