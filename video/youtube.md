# YouTube kit

## Title

MIDAIR: a snapped power line, dead before it lands

## Description

When a power line snaps, the loose end takes about a second to fall. MIDAIR, a feeder relay designed for QNX 8.0, finds the break and opens the breaker while the wire is still in the air, then keeps the line dead until a check proves it is whole again. The lock survives a crash, a reboot and a power cut.

Every product shot is the real MIDAIR HMI running the host build against a simulated feeder, or the project's own website running the relay's C code in the browser; speed changes are labelled on screen. The bench scene is a drawing of the rig, labelled simulated. The 3D scenes are built in code. No hardware rig footage is shown, and the relay has not been run on a QNX target yet. Every number in the film comes from the evidence files in the repository, measured on test feeders the detector was never tuned on.

Try it: https://midair.prashantthakur.dev/app/
Code, evidence and every number: https://github.com/Prashant-thakur77/midair

Lahaina source: Maui County after-action report, mauicounty.gov/DocumentCenter/View/149693

Chapters:
0:00 The break
0:37 The relay at work, on the real HMI
1:02 The line stays dead until it proves it's whole
1:16 Under the hood: QNX 8.0 processes
1:44 A crash in the worst second
2:00 Feeders we never tuned on
2:14 The storm-maker
2:27 Try it in your browser
2:35 What makes it different
2:46 The landing

## Upload settings

- Visibility: public (Devpost judges need it). Not made for kids.
- File: `out/midair.mp4` (captions burned in). Do not also upload `film.srt` as a caption track.
- Thumbnail: `out/thumb.png`.
