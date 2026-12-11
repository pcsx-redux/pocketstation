# buttons

Five 8x8 boxes in the shape of the keys: Up, Down, Left, Right, and Fire in the middle. A box
is filled while its button is held.

The buttons are read as live levels from INT_INPUT (0x0A000004) bits 0-4: Fire, Right, Left,
Down, Up. The loop polls them; an app that cares about the battery would sleep between frames.

Check: the core's button input (`PocketStation::setButtons`) presses each key in turn and two
together; each time the frame must show exactly the held boxes filled.
