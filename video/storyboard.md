# Storyboard (as built)

Generated from `film/film.json` and `narration.json` after the voice was placed. Every number in the narration and on
screen is filled from a claim key or `film/public/figures.json` (see `build_narration.py`); none is typed here.

Voices: A (female) and B (male), alternating by beat. Sound: D-minor pad; the clock tick slows to a stop at each
freeze; percussion only in the recap; a swell into the end card (`audio/compose.py`).

| Scene | Start | Length | Kind | Narration (caption spelling) | Picture |
|---|---|---|---|---|---|
| S1 | 0:00.0 | 5.6 s | world | (A) When a power line snaps, the loose end takes a little over a second to hit the ground. | Built 3D night feeder. Phase A snaps at the left pole; the fall clock runs from -1.2 s and freezes at 0 ms (the break). Camera pushes in. |
| S1b | 0:05.6 | 3.6 s | screen | (A) MIDAIR switches the line off before it lands. | The real HMI fall clock, zoomed on the banner: decided / dead / lands. Label: host build, simulated feeder. |
| S2 | 0:09.2 | 12.1 s | world | (B) A wire on dry ground can draw so little current that ordinary protection never notices. (B) On feeders we never tuned on, plain overcurrent made none of 481 falling wires dead before landing. | Frozen world, wire mid-fall. Fall clock held at 40 ms. Camera drifts along the hanging end. |
| S3 | 0:21.3 | 10.2 s | world | (A) And switching a broken line back on starts fires. In Lahaina, the official report found that broken lines, switched back on, threw the sparks. | Frozen world from the far side; far-end node LEDs; why ordinary protection misses it. |
| S4 | 0:31.5 | 6.3 s | world | (B) So the wire has to be dead before it lands, and stay dead until the line proves it's whole. | Zoom into the frozen break: what the relay sees (the far-end nodes and the phasors). |
| S5 | 0:37.8 | 16.6 s | screen | (A) Here's MIDAIR's control room, on a simulated feeder. It reads four thousand samples a second from the substation, and listens to nodes at the far end of the line. (B) The wire breaks. Phase A goes missing at the far end. The relay trips, and the breaker opens. | The real HMI, one continuous take: network screen, the break, the trip. Zooms on the decision and the trip line. Callout: feederd decides, lockoutd trips. |
| S6 | 0:54.5 | 3.6 s | world | (no voice: the world moves) | World resumes: clock 40 to 500 ms; at 92 ms the wire turns from live amber to dead grey. |
| S6b | 0:58.1 | 4.1 s | screen | (B) The line was dead more than a second before the wire hit the ground. | The real HMI fall screen, replayed 4x slower: decided, dead, lands. |
| S7 | 1:02.2 | 9.4 s | screen | (A) Now the crew wants the power back. Two people confirm. (B) Refused. The line check finds phase A still missing, and names it. | The real HMI lockout screen (sped up 2x): two crews type their IDs; lockoutd refuses because the line check found a phase missing. |
| S8 | 1:11.6 | 4.6 s | units | (A) Pull the power, and the lock is still there: 50 times out of 50. | Dot grid: power pulled while locked; every dot is one run, lock held. |
| S9 | 1:16.2 | 28.0 s | processes | (B) Under the hood, it's QNX 8.0: every job is its own process, with a fixed priority. (A) samplerd takes in the samples. A feederd per feeder decides. lockoutd, at the highest priority, owns the breaker and the lock. (B) The breaker is a QNX resource manager under a security policy: the crew screen can only ask. (A) If a feederd dies, the kernel tells lockoutd at once, and the launch manager starts it again. | Under the hood, 3D: each process is a pillar, height = SCHED_FIFO priority; protection cores vs core 0; a sample packet goes samplerd to feederd to lockoutd to /dev/breaker; resource manager + security policy. |
| S10 | 1:44.3 | 11.5 s | processes | (B) So we crashed it on purpose, 50 times per fault, just before the wire breaks. (A) Kill the crew screen's server, and the isolated build still gets the line dead in time, every time. | Same stack: crewd is killed (null dereference) in the worst second; the packet still trips the breaker; crewd comes back. |
| S10b | 1:55.8 | 4.2 s | units | (B) With everything in one process: 44 times out of 50. | Isolated vs monolith, one dot per run: HMI crash 2 s before the break. |
| S11 | 2:00.0 | 14.9 s | units | (A) On two feeder models we never tuned on, 312 of 481 breaks were dead in the air. The best baseline we built: 124. (B) That's every break with a far-end node beyond it. The other 169, we publish as misses. | Held-out feeders: one dot per break; bars for 51, 46BC, station-only and MIDAIR. |
| S12 | 2:14.9 | 12.9 s | storm | (A) Then we built an attacker. The storm-maker uses AI to invent grid events that fool the relay. (B) It found 14. We fixed 7 and published the rest. The AI never touches the trip path. | The storm-maker: 14 cases it found, teal when fixed, amber when published as known misses. |
| S12c | 2:27.8 | 7.8 s | screen | (A) Try it yourself: the relay's own code runs in your browser, and gives the host build's answer in 24 of 24 runs. | The real workspace (`capture/ws_take.mjs`): Run the relay's code on the recorded break, zoom on the answer, "Same answer as the host build" and the labeller's advice-only box; then the bench, labelled simulated, where the latch is released and the box locks out. |
| S13 | 2:35.6 | 10.9 s | checklist | (B) A crash in the screen can't stop the trip. (A) The lock survives a power cut. (B) An attacker hunts for its blind spots. (A) And every number comes from a script. | Title on screen: What makes it different. Four kinetic lines, each with its evidence file. |
| S14 | 2:46.5 | 7.6 s | world | (B) The clock runs again. (A) It lands on a line that's already dead. MIDAIR, on QNX 8.0. | World runs to 1,313 ms: the wire lands on a line that is already dead. |
| S15 | 2:54.1 | 4.6 s | endcard | (no voice: the world moves) | End card: MIDAIR, the tagline, the site address and the link line. |

Total: 178.7 s.
