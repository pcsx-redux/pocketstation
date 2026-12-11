# exchange

The app and a PS1 program talk through a mailbox in the app's own file, over the standard
memory card commands, so the PS1 side needs nothing PocketStation-specific.

- Sector 62 of the file (inbox): the PS1 writes the request.
- Sector 63 (outbox): the app writes the reply with SWI 03h.

Request: `"PS1>"`, a sequence number 1..255, 123 payload bytes. When a new sequence number
appears the app writes the reply: `"PSK<"`, the same number, each payload byte XORed with 5Ah,
and adds a pixel to the bar on the LCD.

What a PS1 program sends, with the file starting at block B (from the card directory):

    81 57 00 00 MSB LSB <128 bytes> CHK 00 00 00   write sector B*64+62, ends 5C 5D 47
    ...give the app time to poll its inbox...
    81 52 00 00 MSB LSB 00...                      read sector B*64+63: 5C 5D MSB LSB, data, CHK, 47

(CHK = MSB ^ LSB ^ every data byte.) There is no MIPS toolchain here, so the check plays the
PS1 side from the host through the core's card-link calls, two round trips with different data.

A started app has the card link off, so the app turns it on with SWI 11h and calls SWI 05h
every loop to follow docking.

The app also lists FUNC 80h in its function table, returning the last reply, for a PS1 that
uses command 5Bh. The retail kernel serves it; OpenPSK only serves its own FUNC 00h, so on
the launcher that part of the check is an expected failure for now.
