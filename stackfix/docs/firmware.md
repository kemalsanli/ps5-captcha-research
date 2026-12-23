# Firmware

| Firmware | Engine (its Safari version) | `Error.stack` | stackfix |
|---|---|---|---|
| 1.00 | 13.0 | old | offset `0x1265b91` |
| 3.20 | 14.0 | old | offset `0x11a0de` |
| 4.03, 4.50, 4.51 | 14.0 | old | offset `0x12c39ce`, **tested on 4.03** |
| 5.02, 5.10 | 14.0 | old | offset `0x10c1e8e` |
| 5.50 | 14.0 | old | offset `0x10c4fde` |
| other versions before 6.00 | | old, by the published sources | found by a search |
| 6.00, 6.02, 6.50, 7.20, 7.60, 7.61, 8.00, 8.20, 8.40, 8.60 | 15.4 | current | not needed |
| 9.00, 9.05, 9.20, 9.40, 9.60, 10.00, 10.01 | 17.0 | current | not needed |

How this is known:

- **Offsets**: `tools/find_sites.py` on the decrypted
  `libSceNKWebKit.sprx` of each firmware listed. The 72 bytes that stackfix
  compares are there exactly once in each engine before 6.00 and in none
  after. The file of 4.03, 4.50 and 4.51 is the same, byte for byte, and so
  is that of 5.02 and 5.10.
- **Format**: `StackFrame.cpp` in the WebKit sources that Sony publishes for
  5.00, 6.00, 7.00, 8.00 and 9.00.
- **On a console**: only 4.03 was tested. For 4.50 and 4.51 that is the same
  engine. On the others the code is known to be there, but nobody has
  reported yet what the change does; please open an issue with your firmware
  and what the [check page](../check/index.html) says.
- **The search**: tested on 4.03 with the table hidden from it. It found the
  right place; one reading takes 1.4 seconds.

"Not needed" is about `Error.stack` only. It does not say how well those
browsers do on any site.

## Adding an engine

With a decrypted engine of your own:

```sh
python3 tools/find_sites.py libSceNKWebKit.sprx
```

Add the offset to `stackfix_engines` in `src/stackfix.c` and to `PLACES` in
`tests/test_stackfix.c`, then run `make test` and, with a folder of engines,
`make engines DUMPS=<folder>`. An entry only saves the search; stackfix works
without it. Please do not attach Sony's files to an issue or a pull request.
