# Brief: MIDAIR site

## Subject
MIDAIR is a protection relay for overhead distribution feeders, built on QNX 8.0. When a conductor
snaps, its free end falls from a 9 m pole in about 1.37 s. MIDAIR sees the break in the first
cycles, opens the breaker while the wire is still falling, and refuses every reclose until a line
check proves each phase reaches the far end again. The refusal survives a process crash, a reboot
and a power cut. Every number it shows comes from a script on held-out feeders, written to
`evidence/` and checked by `tools/check_claims.py`.

## Audience
- **Hackathon judges** (QNX engineers and embedded people): they open the home page and maybe one
  more. They must get "the wire is dead before it lands" in five seconds, then see where QNX does
  the load-bearing work (processes, priorities, the resource manager, the lock that survives).
- **Protection and distribution engineers**: they read relay manuals, single-line diagrams and
  COMTRADE plots for a living. They trust a page that shows its baselines, its misses and its
  blind zone.
- **Wildfire and utility-safety people**: they care about the second between the snap and the
  ground, and what happens after (no reclose onto a wire lying in grass).

## The one job of the site
Show, in the first screen, a wire falling and the relay beating it to the ground, then let the
visitor check every claim behind that: the held-out results with baselines, the crash campaign,
the lock that survives, the storm-maker that tries to fool it.

**Primary CTA:** "Watch it beat the fall" (plays the hero drop; lands on the fall clock).
**Secondary CTA:** "Read the evidence" (the Evidence page) and "Run it yourself" (repo, host demo).

## The subject's world (full board in `world.md`)
Wooden and steel poles with aluminium tags, porcelain and glass insulators, crossarms, the sag of a
span, danger signs in enamel, single-line diagrams in thin black ink, ANSI device numbers in
circles (51, 46, 79, 86), relay front panels with LED rows and target flags, oscilloscope and
COMTRADE traces, red/green breaker position lamps (red = closed, green = open in North American
practice), lock-out tags with a padlock and a name, the hot stick, dusk. Things here move by falling
(gravity, quadratic), tripping (a spring-charged snap, 60 ms), sampling (4,000 per second),
locking (a hasp closing), and waiting (a line check). Sounds: the arc crack, a breaker's thunk, the
hum of a transformer, the click of a relay contact.

## Dials
| | Story pages | Control-room views embedded in pages |
|---|---|---|
| CRAZINESS | 8 | 3 |
| MOTION | 8 | 3 |
| DENSITY | 4 | 6 |
| ART | 7 | 2 |
| PLAY | 8 | 3 |
| CALM | 7 | 8 |

## Hard constraints
- Static site, built in the repo (`site/`), deployable anywhere. No server.
- Every number comes from the claim keys (`tools/check_claims.py` reads `evidence/`); the site
  imports a JSON generated from them at build time. Nothing typed by hand. Estimates labelled.
- No other operating system named or compared. No third-party logos. No credits anywhere.
- No faked rig footage or photos of a rig that does not exist yet; simulated content labelled.
- Headline is the falling wire, never "a relay on QNX" or "a lockout".
- Detection methods are prior art: claim as ours only the crash-contained architecture, the lock
  that survives, the storm-maker and the evidence method.
- Low voltage only; never suggest connecting to mains.
- Mobile first down to 360 px, keyboard usable, reduced motion respected, Lighthouse mobile 85+.
- Deadline: the hackathon closes 15 Dec 2026, 14:00 EST.

## Sitemap draft (finalised after the main reference is chosen)
| page | one job |
|---|---|
| Home | The fall, the beat, the proof in one scroll; every other page in brief |
| How it works | Follow one break from the first sample to the open breaker and the refused close |
| Evidence | Every result with its baseline, its misses and the blind zone; link to each file |
| Survives | The crash campaign: isolated vs our monolith build, the lock through a power cut |
| Storm-maker | The AI that tries to fool the relay: cases found, fixed, still failing |
| Under the hood | Processes, priorities, cores, the resource manager, the security policy, where the QNX code is |
| Run it | Host demo commands, QEMU and Pi 5 steps, the rig and its safety rules, status |
| 404 | A wire that is not there: "No line reaches this page" |
