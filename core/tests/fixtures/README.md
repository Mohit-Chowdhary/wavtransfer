# Real over-air recordings (T04)

Each `<name>.wav` (48 kHz mono 16-bit, ≤ 10 s, FAST) has a `<name>.txt` holding the exact message it
carries, with no trailing newline. `wt-tests-cli` decodes every pair and checks the text matches.

How to make one (two devices, or one laptop with its speaker and built-in mic, headphones unplugged):

    wtx record -o core/tests/fixtures/room1.wav --seconds 8 --device array
    wtx send -t "hello world" --device speaker        # on the sending side, while recording runs
    printf 'hello world' > core/tests/fixtures/room1.txt
