# Retail title compatibility

Which PocketStation retail games download to, and start on, this core, under
the retail kernel and under OpenPSK.

## How it was measured

- PCSX-Redux `main` at `b411b10e9` (merge of #2902) plus three GPU-only
  commits, driven headless from Lua with frame-scheduled pad input and
  screenshots. The PocketStation core is `142d2999b`, the `src/pocketstation`
  pin at that revision.
- PS1 BIOS: SCPH-5500 (Japan). All titles are NTSC-J.
- Kernel: the retail `kernel.bin` (not redistributable, not included) and
  OpenPSK built from `openpsk/` at the same revision.
- Download: the game's download menu is walked on the PS1 side, then the
  PocketStation flash that Redux writes back to `card1.mcd` is inspected. It
  passes when the card has a file whose title sector carries `MCX0` or `MCX1`
  at 0x52.
- Run: the downloaded card is booted on the core directly. It is docked, sent
  BU command 59h (start file), undocked, and given Fire and Right presses.
  It passes when the kernel starts the file, the LCD changes in response to the
  presses and the core does not abort. Redux has no Lua route to the
  PocketStation LCD or buttons, so this step uses a small harness built from the
  same core source.
- Exchange: whether the PS1 game reads PocketStation data back. Not reached for
  any title yet.

Verdicts: PASS, FAIL, NOT DRIVEN (not attempted or not reached within the
per-title budget), `-` (not reachable because the step before it did not pass).
Run and exchange are only tried on a card the kernel downloaded.

## Matrix

| Title | Serial | Retail download | Retail run | OpenPSK download | OpenPSK run |
|---|---|---|---|---|---|
| Pocket Tuner | SLPS-02218 | PASS | FAIL (1) | PASS | FAIL (2) |
| Pocket Dungeon | SCPS-10075 | PASS | PASS | FAIL (3) | - |
| DigimonTamers PocketCulumon | SLPS-03211 | PASS | FAIL (1) | PASS | FAIL (2) |
| Street Fighter Zero 3 (Pocket Zero) | SLPS-01777 | PASS | PASS | FAIL (4) | - |
| Pocket Jiman | SCPS-10104 | NOT DRIVEN (a) | - | NOT DRIVEN (a) | - |
| Pocket DigimonWorld | SLPS-02800 | NOT DRIVEN (a) | - | NOT DRIVEN (a) | - |
| Pocket Zanmai (PAQA trial) | PAPX-90094 | NOT DRIVEN (a) | - | NOT DRIVEN (a) | - |
| Doko Demo Issho | SCPS-10092 | NOT DRIVEN (a) | - | NOT DRIVEN (a) | - |
| Pocket Family | SLPS-02134 | NOT DRIVEN (b) | - | NOT DRIVEN (b) | - |
| Uchi ni Pochi ga Yattekita in my Pocket | SLPM-86190 | NOT DRIVEN (b) | - | NOT DRIVEN (b) | - |
| Doko Demo Hamster 2 | SLPS-02819 | NOT DRIVEN (a) | - | NOT DRIVEN (a) | - |
| One Piece Tobidase Kaizokudan (PocketStation Doukon) | SLPS-03251 | NOT DRIVEN (a) | - | NOT DRIVEN (a) | - |
| Pocket MuuMuu | SCPS-10076 | NOT DRIVEN (c) | - | NOT DRIVEN (c) | - |
| Final Fantasy VIII (Chocobo World) | SLPS-01880 | NOT DRIVEN (c) | - | NOT DRIVEN (c) | - |
| Seiken Densetsu Legend of Mana (Ring Ring Land) | SLPS-02170 | NOT DRIVEN (c) | - | NOT DRIVEN (c) | - |
| Armored Core Master of Arena | SLPS-01855 | NOT DRIVEN (c) | - | NOT DRIVEN (c) | - |
| Saru! Get You! | SCPS-10091 | NOT DRIVEN (d) | - | NOT DRIVEN (d) | - |
| R4 Ridge Racer Type 4 | SLPS-01800 | NOT DRIVEN (c) | - | NOT DRIVEN (c) | - |
| Tokimeki Memorial 2 | SLPM-86355 | NOT DRIVEN (c) | - | NOT DRIVEN (c) | - |
| Monster Farm 2 | SLPS-01906 | NOT DRIVEN (c) | - | NOT DRIVEN (c) | - |

## Notes

1. Retail run, Tuner and Culumon: BU 59h is accepted and the minigame is
   launched, then the core aborts with `[FATAL] User mode STM`. The kernel
   executes `stmia r0!, {sp, lr}^` (store the user-bank sp and lr) in SVC mode,
   and `ARM_handleSTM` panics on the S bit before its user-bank switch.
   Pocket Dungeon and Pocket Zero do not reach that path. This is an open gap in
   the core.
2. OpenPSK run: OpenPSK has no BU 59h (it answers FLAG 08 and never acks the
   next byte), and its SWI 09h (DoExecute, listed as "Terminate/suspend
   application" in the kernel's SWI table) is the default handler, so no file
   can be started. The LCD keeps OpenPSK's own demo frame. Open gap.
3. OpenPSK download, Pocket Dungeon: the game reports that no PocketStation is
   in slot 1 and writes nothing. The same input sequence under the retail kernel
   writes all 15 blocks. Which command the game rejects has not been isolated.
4. OpenPSK download, Pocket Zero: the game asks for the PocketStation to be put
   back on clock screen A/B and stays there. Which reply OpenPSK gets wrong has
   not been isolated. Under the retail
   kernel the same input sequence downloads an 11-block MCX0 file.

(a) The menu path was partly found, but the PocketStation transfer was not
reached within the per-title budget.
(b) The PocketStation feature needs a save of the main game first, and none was
available.
(c) The PocketStation option sits deep in the game, behind story progress or
in-game menus. Not attempted beyond the title screen.
(d) The game does not start without an analog controller in port 1. The
driver used the default digital pad.

Pocket Dungeon's adventure record checks the PocketStation and then asks for a
memory card in slot 1. Exchange there needs a mid-game swap of the
PocketStation for a memory card. The headless driver cannot do that yet.

SaGa Frontier 2 (Japan) is a known PocketStation title. It was not tested.

## Title list

The list is not from a published catalogue. It was cross-checked by scanning
each disc image for a title sector with `SC` and `MCX0`/`MCX1` at 0x52, which
every listed title except Pocket MuuMuu contains. MuuMuu is a known
PocketStation title, so the missing hit means the file may be packed, not that
the game lacks the feature. Crash Bandicoot (USA) and Klonoa (Japan) were
scanned as negative controls and had no hit.
