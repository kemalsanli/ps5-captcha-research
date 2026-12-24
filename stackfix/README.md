# stackfix

The web browser of PS5 firmware 5.50 and earlier writes JavaScript error
traces in a form that WebKit gave up in February 2021. stackfix gives it the
current form, by changing two bytes in the browser's memory while it runs.

| A function without a name | |
|---|---|
| Shipped browser | `https://example.com/a.js:3:14` |
| With stackfix | `@https://example.com/a.js:3:14` |
| WebKit since 2021 | `@https://example.com/a.js:3:14` |

Scripts that take a trace apart at the `@` get wrong results from the old
form.

**This is not a captcha solver.** It was found while looking for the reason
why the console's browser has trouble with Cloudflare's Turnstile check. In
one evening's test the shipped browser never got past the check without a
click, and with stackfix it nearly always did; the next morning both did. On
another page neither did. [The numbers](docs/evidence.md) are few and say
no more than that: it removes one thing that sets this browser apart, and
sometimes that is enough. The whole story is [one folder up](../README.md).

- **Small.** Two bytes in each page process. Nothing is written to disk, no
  file of the console is replaced or shipped here.
- **Light.** 0.13 percent of one core while no page is opened, nothing when
  it is off. [Measured](docs/evidence.md#what-it-costs) for 50 minutes and
  600 pages.
- **Reversible.** Switch it off and the two bytes go back, in the pages that
  are open too. A restart removes every trace.
- **Careful.** 72 bytes of code have to match before anything is written. No
  ptrace, no change of memory protection, and the browser is never paused.
- **No disguise.** It is the change that WebKit itself made. The browser
  still says what it is, and checks that ask for a person still need one.

## Use it

You need a console with an ELF loader on port 9021. Get `stackfix.elf` from
[Releases](https://github.com/kemalsanli/ps5-captcha-research/releases) or
[build](#build) it, and send it:

```sh
nc <the console's address> 9021 < stackfix.elf
```

The console shows *stackfix is on*. It stays in the background until the
console restarts; load it with your other payloads if you want it every
time. Send it again to switch it off.

`nc` stays connected for as long as stackfix is on. Stop it with Ctrl-C;
stackfix goes on.

To see it work, open [`check/index.html`](check/index.html) in the console's
browser, from any web server on your network. It says which form the browser
writes, and notices a change by itself.

[blep](https://github.com/kemalsanli/blep), a package installer for jailbroken
consoles, has the same as a switch on its web page. Use one of the two, not both.

## Which firmware

| Firmware | |
|---|---|
| 1.00 to 5.50 | needs it. Tested on 4.03; 4.50 and 4.51 have the identical engine file; 1.00, 3.20, 5.02, 5.10 and 5.50 have the identical code |
| 6.00 and later | the browser writes the current form already; stackfix says so and does nothing |

Details, and how to add an engine: [docs/firmware.md](docs/firmware.md).

## Add it to your payload

Four files, MIT license, one function to call in a loop:

```c
static stackfix_t fix;
static stackfix_ps5_t ps5;

if(stackfix_ps5_needed()) {
  stackfix_init(&fix, stackfix_ps5_init(&ps5));
  stackfix_enable(&fix, 1);
}
for(;;) {
  usleep(1000 * stackfix_tick(&fix, now_ms()));
}
```

[docs/integration.md](docs/integration.md) has the rest: payloads with
threads (there is one rule you must not miss), a switch for a menu, and what
to show to the user.

## Build

With [ps5-payload-sdk](https://github.com/ps5-payload-dev/sdk) and LLVM:

```sh
cd stackfix
export PS5_PAYLOAD_SDK=/opt/ps5-payload-sdk
make                 # stackfix.elf
make examples        # build/threaded.elf
make test            # needs only a C compiler and Python
```

| Command | What it checks |
|---|---|
| `make test` | the library against made-up processes that start late, end early, get their pid reused and fail at random; every single write is checked. The console part against a made-up console, and the payload itself: on, off, strangers on its port, a network that goes away. `SEED=` and `ROUNDS=` choose the random part |
| `make sanitize` | the same with AddressSanitizer and UndefinedBehaviorSanitizer |
| `make mutants` | breaks the code in 64 ways and expects the tests to notice each |
| `make engines DUMPS=<dir>` | runs the library on decrypted engines of your own: the right place, exactly two bytes changed, all bytes back afterwards |

## Read more

- [How it works](docs/how-it-works.md): the function, the two bytes, the
  watcher, and traps of the SDK that any payload can fall into
- [Integration](docs/integration.md)
- [Firmware](docs/firmware.md)
- [Evidence](docs/evidence.md): what was measured, and what is not known

## Limits

- It changes one difference between this browser and current ones. There are
  many others, and a site may refuse the browser because of any of them.
- What a site checks can change on any day.
- Tested on one console with firmware 4.03: the library for longer, as part of
  another payload; `stackfix.elf` for a few minutes. Rest mode was not tried.

## Credits

The change is Yusuke Suzuki's, for WebKit. The console side stands on John
Törnblom's [ps5-payload-sdk](https://github.com/ps5-payload-dev/sdk).

The source is under the MIT license, see [LICENSE](../LICENSE). A built
`stackfix.elf` also contains parts of ps5-payload-sdk, so that file as a whole
is under the GPL, version 3 or later. Not affiliated with Sony, Apple or
Cloudflare.
