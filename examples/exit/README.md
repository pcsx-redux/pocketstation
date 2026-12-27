# exit

Shows the state the kernel started it in, one value per LCD row (bit 0 = left-most pixel), and
goes back to the menu when Fire is pressed and released:

    SWI 08h  PrepareExecute(1, 0, GetDirIndex() + 30h)
    SWI 09h  DoExecute(0)

as psx-spx describes under "Returning to the GUI". The rows are listed in `exit.c`. DoExecute does
nothing while the device is docked with the card link on. The app then goes on, and Fire works
again after undocking.

The file is two blocks long. The second one holds the IRQ callback, which fills a row at the first
tick of the clock.

Check: the card holds `hello` in block 1, `exit` in blocks 2 and 3, and `buttons` in block 4. The
rows are compared after each start; the app is docked, asked to exit, and undocked; then it exits
and is started again 12 times. At the end Right and Fire start `buttons`, and its own check runs.
