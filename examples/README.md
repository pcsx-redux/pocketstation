# PocketStation examples

Small PocketStation applications. Each one is an ordinary memory card file in the
PocketStation executable format (title sector with "SC" and "MCX0", icons, entrypoint at
0x02000000 + offset), so it shows up in the PocketStation menu and starts with Fire.

    make -C examples          # build/<name>.bin (raw file) and build/<name>.mcd (card image)
    make -C examples check    # run each one headless on the core

| Example | What it does | Check |
|---|---|---|
| `hello/` | draws a border and "HELLO" | the LCD read back after one second matches the picture |
| `buttons/` | five boxes laid out like the keys, filled while held | each button combination fills exactly its boxes |
| `exchange/` | answers a PS1 program through a two-sector mailbox | the reply the PS1 side reads back is the app's answer |

`common/` holds what every app shares: `psk_app.h` (header layout, helpers), `crt0.S`,
`app.ld` and the icon regions. Register names come from `../openpsk/hardware.h`.
`tools/mkmcd.cc` packs `.bin` files into a card image.

## The test launcher

OpenPSK cannot start an application yet: it has no menu and SWI 09h is a stub. The checks
therefore boot `launcher/`, which is OpenPSK's own vectors, SWIs and card-link engine with a
loader in place of OpenPSK's clock demo. It finds the first executable on the card, maps its
blocks at 0x02000000 through F_BANK_VAL/F_BANK_FLG, sets dir_index and jumps to the entrypoint
in User mode with r0 = 0. It also replaces SWI 03h and 10h, which in OpenPSK take a byte address
while applications pass a sector number. The apps themselves do not depend on the launcher.

Each check is `build/check <name> build/launcher.bin build/<name>.mcd`.

## On the retail kernel

    make -C examples check-retail KERNEL=/path/to/kernel.bin [FRAMES=dir]

runs the same checks on the retail kernel. That kernel is not in this tree or in CI. The device
boots undocked and the check walks the menu with the buttons: Fire at the boot screen, Up and
Fire to accept the date, Right to open the application menu, Fire to start the app. The
exchange example is docked after it starts. Every step's LCD is written to `FRAMES/<name>/`.
On this kernel the FUNC 80h check is a plain check, and passes.
