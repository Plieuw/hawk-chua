# ORCH op de FM-1 — handleiding (beta 0.5.0)

ORCH is een eigen instrument: een virtueel orkest dat speelt wat jij dirigeert. Deze build
(`FELUCCA_ORCH=1`, branch `orch/beta-0.5.0`) bevat alleen het Felucca-platform (opstarten, vangnetten, audio,
toetsen, scherm, USB/TRS-MIDI, flash, update) en ORCH. Er zit niets van HAWK CHUA in: geen synth, geen KARMA,
geen HAWK-ARP, geen HAWK-pagina's. De engine is de canonieke ORCH uit
[Plieuw/orch](https://github.com/Plieuw/orch) (`firmware/src/orch/`, zie `VENDORED`); het instrument zelf staat in
`firmware/src/orch_app.c`. De doelstelling en afbakening staan in Plieuw/orch `docs/SCOPE.md`.

> **Niet op hardware getest.** De build compileert in CI en het hele instrument is op de host doorgespeeld
> (alle instrumenten, toetsen, SEQ, ARP, LATCH, kit, MIDI-clock, CC, scène opslaan/laden, alle pagina's, ook
> onder ASan/UBSan). Opstarten, RAM, CPU en klank op een echte FM-1 zijn niet gemeten. Probeer hem op één
> FM-1, met een FM-1 Transporter bij de hand: een mislukte start kost een Transporter en wat tijd.

## Het idee: SEQ = harmonie, ARP = figuratie, één klok

- **SEQ** speelt de harmonie: een Tonnetz-pad (8 stappen, P/L/R/HOLD) als akkoorden, standaard één per halve
  noot. Elk akkoord wordt over vier lanes verdeeld en door hun partijen **aangehouden** (bas: cello, tenor:
  hoorn, alt: klarinet, sopraan: viool).
- **Dirigeren**: met SEQ aan zijn de **onderste 12 toetsen** (MIDI: onder C4) je dirigeerstok. Het akkoord dat
  je vasthoudt is vanaf het volgende akkoord de harmonie; laat je los, dan loopt het pad vanaf daar verder. De
  **toetsen erboven** spelen de geselecteerde partij als solo over het orkest.
- **ARP** is geen vervanging van de harmonie maar één extra speler op zijn eigen partij (standaard 7, harp): hij
  loopt door het akkoord dat nu klinkt (het SEQ-akkoord, of zonder SEQ het akkoord dat je vasthoudt), in zijn
  eigen tempo (1/64 … 1/4), binnen het register van zijn instrument.
- **Slagwerk** is een raster van 16 zestienden (één maat) op partij 8, onafhankelijk van de akkoordlengte.
- **LATCH** (REC): het akkoord blijft staan als je loslaat.
- Tempo: de MIDI-clock leidt als die loopt (START/STOP/CONTINUE starten en stoppen de SEQ), anders de BPM op de
  SETUP-pagina.

Zonder SEQ en ARP spelen alle toetsen de geselecteerde partij.

## Het orkest

8 partijen, 34 instrumenten (strijkers, pizzicato, 8 houtblazers, 5 koper, harp, klavecimbel, pauken, snare,
bass drum, bekken, triangel, tamtam, tamboerijn, woodblock, glockenspiel, xylofoon, marimba, vibrafoon,
buisklokken en de complete Orchestral Kit). Standaard: viool, cello, fluit, klarinet, hoorn, trombone, harp, kit.
Een partij volgt de sectie van zijn instrument (strijkers, hout, koper, slagwerk) voor dirigent en zaal. Een noot
blijft op de partij waar je hem speelt; andere partijen nemen alleen over als die partij vol is.

Klank: gemeten aan opnames van echte instrumenten (de samples van het Philharmonia Orchestra; alleen de metingen
zitten in de firmware, geen audio). Per instrument en register zijn er twee golftabellen, een zachte (pp) en een
luide (ff) laag; hoe harder je speelt (velocity × adem/streek, CC 2; CC 74 helderder), hoe meer de luide laag
meedoet, zodat koper en riet opengaan zoals echt. Vibrato (diepte en snelheid), ademruis, aanzet en uitklank en de
uitklinktijden van het slagwerk komen uit dezelfde metingen. Cello, contrabas en piccolo lenen de metingen van
altviool en fluit; fagot is nog gemodelleerd. Zie Plieuw/orch `docs/SOUND_FROM_SAMPLES.md`.

## Knoppen

| Knop | Werking |
|---|---|
| HOME, EDIT, ENV, LFO, FX, SCL, GLO | pagina's: Orkest, Partij, Envelope, Performance, Zaal, Slagwerk, Setup (nog eens: terug naar HOME) |
| SEQ | naar de SEQ-pagina; op die pagina: SEQ aan/uit |
| ARP | naar de ARP-pagina; op die pagina: ARP aan/uit |
| PLAY | SEQ starten/stoppen (stoppen zet ook de ARP uit) |
| REC | LATCH aan/uit |
| SAVE | de hele scène opslaan in flash (wordt bij het opstarten geladen) |
| OCT− / OCT+ | octaaf van de toetsen; samen 5 s: update-modus |
| PRESET (grote knop) | instrument van de geselecteerde partij, op elke pagina |
| SELECT | partij; SEQ-pagina: stap; slagwerk: stap; zaal: zaal ↔ sectie-sends |
| ALGO | partij; SEQ: lane (SEQ ingedrukt: lane aan/uit op deze stap); slagwerk: hit aan/uit; ARP: ARP-partij |
| Knoppen 1–4 | de vier waarden onderaan het scherm |

| Pagina | Knop 1 | Knop 2 | Knop 3 | Knop 4 |
|---|---|---|---|---|
| Orkest | partij | instrument | pan | sectie |
| Partij | partij | sectie | laagste noot lane | hoogste noot lane |
| Envelope | attack | decay | sustain | release |
| Performance | CC11 sectie | CC2 | frasering | dynamiek |
| SEQ | grondtoon | beweging | velocity | gate |
| ARP | patroon | snelheid | octaven | gate |
| Zaal | room | decay | damping | wet |
| Slagwerk | patroon | onderverdeling | gate | swing |
| Setup | tempo | MIDI-kanaal | akkoordlengte | ARP-partij |

LEDs: de knop van de pagina brandt; PLAY knippert op de tel; ARP, SEQ en LATCH branden als ze aan zijn. Met SEQ
aan gloeien de dirigeertoetsen zacht en lichten de toetsen van het klinkende akkoord op.

Het scherm tekent alleen wat verandert, in vaste vlakken (transport, pagina, knoppen, partij); een stilstaand
scherm stuurt niets meer naar het LCD.

## MIDI

| Bericht | Werking |
|---|---|
| Noot (ontvangstkanaal, Setup: OMNI of 1–16) | als de toetsen (onder C4 dirigeert met SEQ aan) |
| Noot kanaal 10 | Orchestral Kit op partij 8 (36 bass drum, 38/40 snare, 41–50 pauken, 42/44/46 tamboerijn, 49/51/57/59 bekken, 52/55 tamtam, 76/77 woodblock, 80/81 triangel, 82–86 glockenspiel, xylofoon, marimba, vibrafoon, buisklokken) |
| Program change 0–33 | instrument van de geselecteerde partij |
| CC 1 / 2 / 74 | vibrato / adem-strijkdruk / helderheid |
| CC 7 / 10 / 11 | volume / pan / expressie (sectieniveau via de dirigent) |
| CC 64 | sustainpedaal |
| CC 91 | galm |
| CC 120 / 123 | alles uit |
| Clock, start, stop, continue | tempo en transport |

Gespeelde toetsen gaan ook als noten naar USB-MIDI uit. Er zit geen limiter op de uitgang: elke stem zit ~9,5 dB
lager in de mix (ruimte voor het hele orkest) en de uitgang gebruikt de volle schaal van de DAC; alleen op die grens stopt
het signaal (anders zou het 24-bit-woord omklappen).

## Nog niet in deze beta

- BLE-MIDI.
- Meerdere scènes.

## Bouwen en testen

```
FELUCCA_ORCH=1 ./build.sh            # build/hawk-chua.fwsc is dan de ORCH-firmware (de packagenaam blijft)
tests/run_tests.sh                   # o.a. tests/orch_fw_test.c: wav + schermen in build/host/orch
tools/vendor_orch.sh ../orch         # de engine bijwerken vanuit een Plieuw/orch-checkout
```
