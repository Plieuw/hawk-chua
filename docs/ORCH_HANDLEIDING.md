# ORCH op de FM-1 — handleiding (beta 0.3.0)

ORCH is een virtueel orkest voor de M-VAVE FM-1. Deze build (`FELUCCA_ORCH=1`, branch `orch/beta-0.3.0`)
draait de canonieke ORCH-engine uit [Plieuw/orch](https://github.com/Plieuw/orch) (ongewijzigd meegenomen in
`firmware/src/orch/`, zie `VENDORED`) op het Felucca-platform van deze repository.

> **Nog niet op hardware getest.** De build is in CI gecompileerd en op de host volledig doorgespeeld (alle
> instrumenten, toetsen, SEQ, ARP, kanaal-10-kit, MIDI CC, alle pagina's, ook onder ASan/UBSan), maar CPU-belasting,
> RAM en timing op een echte FM-1 zijn niet gemeten. Probeer hem op één FM-1, met een FM-1 Transporter bij de hand.

## Het orkest

Acht partijen, standaard bezet als:

| Partij | Instrument | Sectie |
|---:|---|---|
| 1 | Violin | strijkers |
| 2 | Cello | strijkers |
| 3 | Flute | houtblazers |
| 4 | Clarinet | houtblazers |
| 5 | French Horn | koper |
| 6 | Trombone | koper |
| 7 | Harp | slagwerk/tokkel |
| 8 | Orchestral Kit | slagwerk (MIDI-kanaal 10) |

Elke partij kan elk van de 34 instrumenten krijgen (strijkers, pizzicato, 8 houtblazers, 5 koper, harp,
klavecimbel, pauken, snare, bass drum, bekken, triangel, tamtam, tamboerijn, woodblock, glockenspiel, xylofoon,
marimba, vibrafoon, buisklokken en de complete Orchestral Kit).

## Spelen

- **De toetsen** spelen de geselecteerde partij (HOME, knop 1, of SELECT draaien). Een noot buiten het register
  van het instrument wordt per octaaf in het register gevouwen, zodat elke toets klinkt.
- **PRESET** (de grote knop) kiest op elke ORCH-pagina het instrument van de geselecteerde partij. Klinkt de
  partij nog, dan wacht de wissel tot de noten uit zijn ("NEXT: …").
- **SEQ**: houd een akkoord vast (of LATCH): het orkest speelt een Tonnetz-akkoordenreeks (8 stappen, P/L/R) in
  de toonsoort van jouw akkoord. Bas → cello, tenor → hoorn, alt → klarinet, sopraan → viool; het slagwerkpatroon
  speelt mee op partij 8. SEQ start bij het openen van de pagina.
- **ARP** tijdens SEQ: het akkoord wordt gearpeggieerd (Tonnetz-akkoord-ARP). **ARP alleen**: je vastgehouden
  toetsen worden gearpeggieerd op de geselecteerde partij.
- **PLAY** buiten de SEQ/ARP-pagina's stopt wat loopt.
- Tempo: de MIDI-clock heeft altijd voorrang; anders de BPM van de ARP.

## Pagina's en knoppen

| Knop | Pagina | Knop 1 | Knop 2 | Knop 3 | Knop 4 |
|---|---|---|---|---|---|
| HOME | Het orkest | partij | instrument | pan | sectie |
| EDIT | Partij | partij | sectie | laagste noot (lane) | hoogste noot (lane) |
| ENV | Envelope | attack | decay | sustain | release |
| LFO | Performance | CC11 sectie | CC2 adem/streek | frasering | dynamiek |
| SEQ | Tonnetz SEQ | grondtoon | beweging (HOLD/P/L/R) | velocity | gate |
| ARP | ARP | patroon | snelheid | octaven | gate |
| FX | Space (zaal) | room | decay | damping | wet |
| SCL | Percussie | patroon | onderverdeling | gate | swing |

- **SELECT** draaien: SEQ → stap, Percussie → stap, Space → wisselt zaal/sectie-sends, elders → partij.
- **ALGO** draaien: SEQ → lane (SEQ ingedrukt + rechtsom: lane aan/uit op deze stap), Percussie → hit aan/uit,
  elders → partij.
- REC, MOD ENV, MOD FX, tape en de oude CHUA-pagina's zijn in ORCH niet beschikbaar.

## MIDI

| Bericht | Werking |
|---|---|
| Noot (ontvangstkanaal) | de geselecteerde partij (MULTI B: de partij erna) |
| Noot kanaal 10 | Orchestral Kit op partij 8 (GM-indeling: 36 bass drum, 38/40 snare, 41–50 pauken, 49/51/57/59 bekken, 52/55 tamtam, 54 tamboerijn, 76/77 woodblock, 80/81 triangel, 82–86 glockenspiel, xylofoon, marimba, vibrafoon, buisklokken) |
| Program change 0–33 | instrument van de partij |
| CC 11 | expressie (sectieniveau via de dirigent) |
| CC 2 | adem / strijkdruk / lipdruk |
| CC 74 | helderheid (timbre-scan) |
| CC 91 | galm (wet van de zaal) |
| CC 120 / 123 | alles uit |

Er zit geen limiter op de uitgang.

## Bekend / nog te doen

- Hardware: CPU, RAM, DMA-timing en het aantal stemmen (16) op een echte FM-1 meten en beluisteren.
- ORCH-scènes worden nog niet opgeslagen (SAVE bewaart alleen de platforminstellingen).
- BLE-MIDI zit niet in deze build (die zit op `feature/ble-midi-felucca`).
- Harp en klavecimbel zijn one-shots: loslaten dempt ze niet.

## Bouwen en testen

```
FELUCCA_ORCH=1 ./build.sh            # build/hawk-chua.fwsc (de ORCH-build; de packagenaam blijft)
tests/run_tests.sh                   # o.a. tests/orch_fw_test.c: het hele ORCH-pad, wav + schermen in build/host/orch
tools/vendor_orch.sh ../orch         # de engine bijwerken vanuit een Plieuw/orch-checkout
```
