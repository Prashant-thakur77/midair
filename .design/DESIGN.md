# MIDAIR site: design system

The site's one job: show, in the first screen, that a snapped power line can be dead before it lands,
let the visitor drop the wire themselves, then back every claim with its baseline, its misses and
its source file. Primary action: **Drop the wire**.

## 1. Taste (read first; every change is checked against it)

**IS**
- **Decisive**: it acts inside one second. Hard edges, one strong move per screen, cuts not fades,
  one accent that means "acted".
- **Honest**: misses, baselines and the blind zone sit in the same layout as the wins. A source path
  under every number, in mono, small and calm.
- **Engineered**: drawn like a single-line diagram or a relay manual: thin exact rules, grids,
  device numbers in circles, measured spacing. Precision is the decoration.

**NEVER**
- **Alarmist**: no flames, no burning-house photos, no flashing red, no countdown hype.
- **Sci-fi**: no neon, glitch, particle clouds or glowing circuit boards.
- **Corporate utility**: no stock linemen, no blue "smart grid" globes, no lightning-bolt icon tiles.

**Feel in motion**: two tempos and nothing between. *Gravity*: things that fall follow y = ½gt²,
quadratic ease-in, hard stop, no bounce. *Trip*: decisions snap, 60-120 ms, expo-out, no overshoot.
Everything else is still; reveals are ink line draws.

**Material**: drawing paper and black ink, enamel signs, galvanised tags, the phosphor trace of a
scope. Flat; texture only as fine hatching.

**Lines not to cross**: no springs or elastic; no parallax; no number without a source; no
comparison with any other operating system; never "a relay on QNX" or "a lockout" as the headline
(the headline is the falling wire); the rig is low voltage only and is never shown near mains.

**Comfort**: light bulletin-green paper for reading at a desk in daylight; one dark dusk chapter
(the home hero, the menu and the footer) because a falling line at dusk is the scene.

## 2. Tokens (`site/src/styles/base.css`, `:root`)

### Colour
Every colour is sampled from a photographed source (see `world.md`).

| token | value | role | source |
|---|---|---|---|
| `--paper` | #e3ecda | ground | rural-electrification bulletin paper |
| `--paper-raised` | #edf3e6 | raised panels, plays | drawing paper, tinted |
| `--paper-inset` | #d6e1cb | inline code, insets | bulletin paper, darker |
| `--ink` | #141a12 | text, linework | sign black, greened |
| `--ink-quiet` | #4a5644 | secondary text, source lines | ink at reading weight |
| `--enamel` | #8e2f35 | **only** the break, a trip, a miss, live danger | enamel danger sign red |
| `--blueprint` | #2f4a78 | **only** MIDAIR's own results | blueprint line |
| `--steel` | #9fa9a0 | service processes, ground plate | galvanised steel |
| `--open` | #3f7a4a | **only** a breaker that is open (the panel convention: green open, red closed and live) | utility panel lamp |
| `--ink-2` | #34402f | hover fill on ink buttons | ink, one step lighter |
| `--tag` | #f3f6ee | aluminium tags, case tiles | pole tag aluminium |
| `--dusk` | #1d1e1a | dusk chapter ground | scrub at dusk |
| `--dusk-raised` | #262722 | dusk panels | |
| `--dusk-ink` | #eee5e0 | dusk text | dusk sky, low |
| `--dusk-quiet` | #b6ad9f | dusk secondary | enamel cream |
| `--dusk-enamel` | #e0736b | the break on dusk | enamel red, lifted |
| `--dusk-blue` | #9db6dc | MIDAIR results on dusk | dusk sky, high |
| `--dusk-open` | #8fd09b | breaker open, on dusk | panel lamp, lifted |

Proportion: about 70 paper, 20 ink, 10 enamel and blueprint together. Every text colour clears
4.5:1 on every surface it sits on (`palette-check.mjs`; lowest is dusk-enamel on dusk-raised at 4.90).

**Colour meaning is strict.** Enamel never decorates: no red hover, no red current-page marker, no
red focus ring. Hover is ink (a thicker underline, an inset bar, the ink-2 fill); focus is an ink
outline (dusk-ink on dusk). Blueprint is only for MIDAIR's own numbers; a baseline or a neutral
count stays ink. Green appears only on the breaker drawing, when it is open.

### Type
Archivo variable (width 62-125, weight) for display; JetBrains Mono for labels, numbers in prose,
code and source lines. Both OFL, self-hosted, Latin subset, licence kept in the font's name table.

| role | family | weight / width | size (360 → 1440) | line height | case |
|---|---|---|---|---|---|
| hero | Archivo | 850 / 62% | `clamp(58px, 7.4vw, 150px)` 58 → 107 | 0.9 | upper |
| h1 | Archivo | 850 / 62% | `clamp(52px, 8vw, 148px)` 52 → 115 | 0.9 | upper |
| h2 | Archivo | 850 / 62% | `clamp(36px, 5vw, 84px)` 36 → 72 | 0.92 | upper |
| h3 | Archivo | 700 / 75% | `clamp(22px, 2vw, 30px)` 22 → 29 | 1.1 | sentence |
| lead | Archivo | 400 / 100% | `clamp(19px, 1.5vw, 23px)` 19 → 22 | 1.4 | sentence |
| body | Archivo | 400 / 100% | `clamp(16px, 1.15vw, 18px)` 16 → 17 | 1.55 | sentence |
| numbers | Archivo | 800 / 70%, tabular | `clamp(40px, 4.6vw, 76px)` | 1 | — |
| label | JetBrains Mono | 400, +0.06em | 12px | 1.4 | upper |
| source line | JetBrains Mono | 400 | 12-13px, prefixed "src" | 1.5 | as file |
| button, nav | JetBrains Mono | 500 | 13-14px | 1 | sentence |

Nothing under 12px. Body lines at 55-75 characters. Headings use `text-wrap: balance`.

### Space, grid, layers
Spacing `--s1`…`--s10`: 4, 8, 12, 16, 24, 32, 48, 72, 112, 160. The page is a drawing sheet: a
four-column grid (two on phones) with hairline column rules drawn behind the content, gutter
`clamp(16px, 2.2vw, 32px)`. Corners are square everywhere except the low-voltage sign (10px, as an
enamel sign). Header 52px. Layers: grid, content, header, menu, page wipe, self-test.

## 3. Motion system

| name | value | use |
|---|---|---|
| `--dur-snap` | 90 ms | trip, press, tab underline, dot pop |
| `--dur-ui` | 260 ms | button fill, header hide, menu link stretch |
| `--dur-draw` | 820 ms | line draws, mask reveals |
| gravity | real time, √(2h/g) | the hero fall, the 404 span, the rig latch, the tag |
| `--ease-trip` | cubic-bezier(.16,1,.3,1) | every entrance and decision |
| `--ease-exit` | cubic-bezier(.7,0,.84,0) | exits, faster than entrances |
| `--ease-draw` | cubic-bezier(.65,0,.35,1) | ink strokes |
| `--ease-fall` | cubic-bezier(.55,0,1,.45) / power2.in | anything that falls |

- Staggers 40-110 ms. Reveals play once. Nothing a visitor is reading moves.
- Scroll: Lenis on fine pointers only, synced to ScrollTrigger; native scroll on touch. No pinning
  except the How it works diagram (sticky, lit by the step in view). No scrub.
- Page transition: an ink sheet wipes down (380 ms, exit ease), the next page lifts it (550 ms, trip
  ease). Skipped under reduced motion.
- Reduced motion: no smooth scroll, no wipe, no self-test, no shake; plays jump to their end states;
  content and state changes stay.
- Start states are set by script, so the page reads fully with JavaScript off.

## 4. The signature moment: the falling wire (home hero)

Trigger: **Drop the wire**, a click on any conductor, or Enter on the button. Timeline in real time
from the committed host demo (`evidence/demo/host.json`): the conductor parts where it was clicked;
the two halves hang from their insulators and the free ends fall at ½gt²; the relay trips at the
demo's trip time (header lamp: closed → tripped); the breaker opens (phase goes dashed, "dead");
the wire lands at √(2h/g); the verdict reads "Dead before ground · 1.234 s to spare" (from the claim),
the DANGER tag hangs, the header shows "F1 locked · tagged". **Try to close F1** is refused with the
reason; **Repair the span, then close** closes it. **Replay 20× slower** runs the same timeline
stretched. A height slider (3-15 m; arrows move 0.1 m, Shift or Page keys 1 m, so the run's own 8.46 m stays reachable) changes the fall and the verdict; at the run's height the clock uses the run's own landing time, so it matches the claims to the millisecond. The breaker drawing (52 · F1, top left) moves CLOSED → TRIP SENT → OPEN · DEAD, its blade swinging 30° on the trip ease; the payoff (the margin in 56px display type, blueprint; enamel when the wire lands live) is one row along the top of the scene, centred over the break but clear of the breaker panel, with **Try to close F1** at its end, so it never covers a conductor. Phones: only the button sits on the scene (top right); the clock line already states the margin, and "break 0 ms" sits one row above "trips".

State colour: the headline's "it lands." is ink at rest, enamel while the wire falls live, and blueprint once MIDAIR has made it dead (enamel stays if the wire lands live). When the breaker opens, every conductor in the span turns dashed ink, not only the broken phase, so the live-to-dead change at T+80 ms is visible at full speed. The broken phase is A, as in the run; a lock set earlier in the visit is restored on return (sessionStorage), with the clock and payoff it had. The clock under the scene has a
broken axis so the first 100 ms gets 40% of the width.

Multiple exposure: while the wire falls, a faint copy of both halves is left every 150 ms (dusk ink, 22%), like a
physics plate, and the copy at the breaker's open time is marked in blueprint on a short leader: "dead at T+80 ms ·
still 8.43 m up" (h − ½g·T_open², from the run's own times; "dead · 8.43 m up" on phones). As the free ends near the
ground the halves slump: the curve's control point moves to the ground, so the landed conductor drapes along it
instead of forming a V. A few ink hatch strokes kick sideways at touchdown (no spark: the line is dead). Each cut end carries a small enamel
ring, so phase A stays the broken one after every phase has gone dashed, and the two ends rest apart on the ground.
On phones the DANGER tag is a small "DANGER / LOCKED" tag tied low on the left pole, and the open label keeps clear of
it and of the crossarms at every height; the breaker panel is drawn last, so tall poles pass behind it. Reduced
motion draws the exposures at once and skips the dust. A shared drop (`?h=12`) opens the scene at that height;
**Copy a link to this drop** (or L) copies it. Keys: D drop, S slow, C close then repair, L link. While the wire falls the height slider and the slow button are locked, the drop button reads **Skip to the end**, and Esc (or D) jumps to the landed state; finishing unlocks them. Mobile: the same scene, smaller, the clock
stacked. Reduced motion: the timeline jumps to its states in order.

## 5. Home motion score

| region | entrance | scroll | idle | response | exit |
|---|---|---|---|---|---|
| self-test (first visit) | five checks tick ok, 110 ms apart, "Armed" | — | — | — | sheet lifts, 420 ms exit ease |
| header | present | hides on scroll down, returns on up (260 ms) | status lamp | tab underline draws (260 ms) | — |
| hero | headline lines rise from masks; art draws | — | sample counter ticks at the real rate | the fall (above) | — |
| §01 the second | lines rise from masks | — | — | numbered steps | — |
| §02 held-out | numbers count once to the source text | — | — | — | — |
| §03 survives | 100 trial squares pop in, 4 ms apart (snap) | — | — | links to the fault picker | — |
| §04 storm-maker | 14 case tiles | — | — | tile lifts 3px on hover (snap) | — |
| §05 under the hood | the ladder bars draw | — | — | — | — |
| footer (dusk) | wordmark's broken I drops on enter (gravity) | — | — | press the broken I: a line check reads phase A ok · B ok · C ok · whole, and the I is mended | — |

## 6. Art system

Line-construction unit drawings on a drawing sheet: one stroke weight per role (1.4 ink, 0.8
hairline), device numbers in circles with leader lines, unit codes in a box (strip at the top of each
page: "§ 03 · Sheet 4 of 7 · Unit SV-1"). Fill only for meaning: enamel for the break and a miss,
blueprint for MIDAIR's results, hatching for a miss or a blind span, steel for service processes.

Motif kit: pole and crossarm; insulator; three-phase span; parted conductor (two hanging halves);
DANGER tag; breaker 52 cabinet with handle; process box; lock-file copies; far-end node; ground
plate; trial square (filled, hatched); case tile; coverage one-line (solid, dashed, dotted, hairline).
One full scene per site (the hero span); everything else is a motif. No art behind body text, none
in tables. All art is SVG drawn in code from tokens, so a palette change recolours it.

## 7. Plays

| play | page | trigger | response | keyboard / touch | teaches |
|---|---|---|---|---|---|
| Drop the wire | home | button or click a conductor | the fall and the trip in real time | Enter; tap | the trip beats gravity |
| Height slider | home | range input | fall time and verdict update | arrows; drag | the margin depends on height |
| Follow one break | how it works | scroll | the diagram lights the process for the step in view | scroll | the path from sample to breaker |
| Pick a fault | survives | 10 buttons | 50+50 trial squares redraw | Tab/Enter; tap | isolation in numbers |
| Hang the tag | survives | kill, corrupt, power, close, repair | the tag stays; each answer names its check | buttons | the lock outlives a crash |
| Knock on the gate | under the hood | 6 caller/request buttons | the asking caller's wire lights; a packet passes, or stops on that wire at /dev/breaker | buttons | one door to the breaker |
| Release the latch | run it | button | the span parts onto the plate | button | what the bench does |
| Line check | 404, footer | button / the broken I | phases probed in turn | button | the close rule |
| Margin calculator | tools | sliders, numbers, m/ft, 50/60 Hz, presets | margin, time bar, lowest height beaten, sweep; a link keeps the numbers | all native inputs | will it beat the wire on my poles |
| Node planner | tools | click a junction, Suggest, Tested, Clear; IEEE 34/123 | covered spans turn ink, share of line covered, warning past the node limit | Tab between spots, Enter; on phones the map scrolls sideways at full size | where the far end has to see |
| Share a drop | home | Copy a link to this drop, or L | the link holds the conductor height; opening it sets the slider | L; tap | a result someone else can open |
| Turn the sheets | every page | [ and ], ? for the list | previous or next sheet in drawing-set order; a keys card lists the page's own keys | keys only | the site is one drawing set |
| Record viewer | tools | pick break or motor start; pointer over the plot; CSV | readout of every channel at the pointer; the samples as a file | buttons; tap | what the relay saw, and when it decided |

### Print
The Datasheet prints on three A4 pages with the rating plate in the header's top right; downloads and drawings are
left off the paper.

### Downloads
Every number as JSON (Evidence, Datasheet), the hazard log and requirements matrix as CSV (Safety), the BOM as CSV
(Datasheet). They are built from the same data files the pages read (`site/vite.config.ts`, `downloads()`), so a download
cannot disagree with the page.

### Control room
The HMI (`hmi/`) uses the same dusk, type and square edges as the site: enamel for live and alarm, green for a breaker
open, blueprint blue for dead in the air, and the crew ticket printed on the site's paper.

## 8. Components

Header (logo, numbered tabs above 1360px, Search with its / key, status lamp, Run it CTA, Menu always).
Menu: full-screen dusk index in four named groups (The story 00-01; The proof 02-04, 08; The build
05-06; For engineers 07, 09, 10) plus Search; clip-path wipe down, links in display type stretch on
hover, the current page marked "· here" with an ink bar, focus trapped, Esc closes. Search: / or
Ctrl/Cmd+K anywhere; one dialog indexing pages, tools, glossary terms, requirements, hazards, storm
cases and every claim; arrow keys, Enter, Esc; matches marked. Footer: dusk; CTA "Stays dead until
the line proves it's whole."; rows Story and proof, Build with For engineers, Sheet (with Search),
Not claimed; the oversized wordmark. Filter chips (`.fchip`, 44px, ink when pressed), search fields,
accordions (`details`, plus/minus drawn in ink), the requirements table that stacks on phones. Title strip per page. Section head (§ number + right
label). Tables with the MIDAIR row marked by a blueprint bar. Stat strip. Trial squares. Case tiles
and the case list. Command block with copy. Low-voltage sign. Page wipe. Self-test loader.

## 9. Sitemap

| page | job | sections | motion |
|---|---|---|---|
| Home | the whole story in one scroll | hero fall · the second · held-out · survives · storm-maker · under the hood · two commands | the fall; masks; count once |
| How it works | follow one break from the first sample | sticky one-line + 8 steps · control-room screens · the detector is not new | diagram lit by scroll |
| Evidence | every number with its baseline | held-out table · blind zone + coverage maps · quiet when it should be · method | numbers count once |
| Survives | isolation, proven by breaking it | fault picker · hang the tag · power cut · 29 checks · known gaps | squares pop; tag gravity |
| Storm-maker | the search that tries to fool the relay | loop · every case · the fixes · held-out before/after | loop draws |
| Under the hood | the QNX system | the gate · priorities and cores · if it dies · one sample's path · every QNX call | packet snaps |
| Run it | try it | two commands · QNX steps · the bench · status · not claimed | latch drop |
| Tools | check it against your own line | fall-time margin calculator · far-end node planner · event record viewer | bar and sweep redraw; suggested node snaps in |
| Safety case | what could go wrong and what stops it | hazard log (H1-H13, accordions) · requirements matrix with filters · policy and lock checks | accordions open on the trip ease |
| Datasheet | one printable sheet for an evaluation file | function · interfaces · capacity · performance · processes · hardware · limits · evidence index | none; prints clean |
| FAQ | the questions a utility asks first | scope · detection · failures · fitting it in · glossary with filter | accordions |
| 404 | get back | no line reaches this page · line check · live feeders | probe snaps |

### First screens
Each inner page opens with the title strip, the headline (span 3), the lead and its `src` line. At 1200px and wider the
fourth column carries a small drawing of that page's own subject, drawn at true size from the same data the page reads
below, with a one-line `src` caption: Evidence, the IEEE 123 coverage map; Survives, every fault trial (one row per fault,
red where the wire landed live); Storm-maker, the case tiles (filled fixed, open still failing); Under the hood, the eight
processes by priority with only lockoutd reaching the breaker; Run it, the three places one source tree runs (host build today, QEMU and Pi 5 pending); How it works, the host run
to scale in time (break, trip and open in the first few percent, then the dead fall); Datasheet, a riveted rating plate
with the run's figures; Safety, the hazard log as a row of tags, one per hazard, H1 filled enamel; Tools, the fall time
at six heights with the run's time to open in red at the head of each bar. Below 1200px the same drawing follows the
lead at the column's width (How it works keeps only its sticky strip). Where the right
column is a contents list (Tools, FAQ), the lead follows straight on from the headline.

### Phones
One column, so the grid rules are the sheet's two outer edges only; no rule runs through text. Sticky drawings pin
from the top edge with the header's height as paper (How it works: the one-line is a 36svh strip, and the step being
read is the one just below it). Keyboard hints ("Press /", "Esc", arrow keys) are replaced by plain words on touch. The header keeps the status lamp
("F1 LOCKED", without "tagged") pushed to the right edge beside Find and Menu, so the lock is visible on every page.

### Drawing at true size
Every diagram with text is laid out so one SVG unit is one CSS pixel (viewBox width = the drawn width),
so labels are never under 12px. A drawing too wide for a phone goes in `.dwg.scroll` with `--dwg-w`
and scrolls sideways under a "swipe sideways" hint, rather than shrinking. Narrow layouts shorten
labels and thin ticks instead of scaling type down.

### Data on the page
No figure is typed. Results come from `claims.json` (`{{claim:KEY}}`, unknown keys fail the build);
structure (processes, requirements, hazards, BOM, limits such as nodes per feeder and the sample rate)
comes from `site.json`, which `scripts/export_data.py` reads from the docs and the C headers.

## 10. Logo

"The broken I": MIDAIR set in Archivo 850 at 62% width; the first I is a top bar plus a segment in
enamel rotated 9° and dropped, the second I whole. Header: static. Footer: oversized; the broken
segment drops in on enter (gravity, hard stop); pressing it runs a line check and mends it.
Favicon: the broken I alone on dusk. Reduced motion: the still mark.
