# Evidence

Everything here was measured on one PS5 with firmware 4.03, on 21, 22 and 24
December 2026, on one home connection. It was the library
inside blep, except in the section [stackfix.elf by itself](#stackfixelf-by-itself).

## That it does what it says

| What was looked at | Result |
|---|---|
| A page that asks for `Error.stack` every second, while stackfix is switched on and off | The format changes within a second, both ways, without a reload |
| Each of the two functions with this code changed alone, in an open page | Only `StackFrame::toString()` changes `Error.stack` |
| 600 pages opened in 40 minutes, each in a new process | All 600 were changed. Every second page could report, and all 300 saw the current format in their very first statement |
| The console's clock set 100 seconds ahead while a page has the change, then switched off at once | The page has the shipped format again |
| blep, which has stackfix built in, ended and started again while a page has the change | It finds the page, and switching off changes it back |
| The table of engines hidden from the watcher | The search found the right place, and no other. One reading of the engine took 1.4 seconds |
| Time between a page process and its change | 130 to 150 ms, of which 120 to 140 ms are the console loading the engine |
| Start times of running processes when the clock is set 10 s ahead | All move by the same 10 s, their differences by less than a microsecond |

## What it costs

Measured on the console, as the time spent in `stackfix_tick()`:

| | Of one core |
|---|---|
| Switched off | nothing; it is not called for |
| On, nothing new opens (30 seconds, twice) | 0.12 and 0.13 percent |
| On, a new page every 1.7 seconds (30 seconds, twice) | 0.60 and 0.62 percent, some 10 ms for each new page |

The longest look took 5.6 ms; while it searches an engine that is not in the
table, 36 ms.

Memory: blep ran with it for 50 minutes and through 600 new pages. It had 304
memory pages (of 16 KB) in use before and 303 after, and never more than 307.

In those 50 minutes no pid was given out that cannot be accounted for, so the
console did not start short-lived processes of its own, which is what a look
could miss. (That run looked at 16 pids ahead; it is 32 since, to be safe.
By calculation that adds about 0.03 percent while nothing opens.)

## Does it help with Cloudflare's check?

**Sometimes, a little, and nobody should count on it.**

Turnstile either lets a browser pass without a click or shows a box to
click. Each run below started the home screen anew, opened the page and
noted which of the two came. Nobody clicked.

Cloudflare's own test page (`debug.challenges.cloudflare.com`):

| When | Shipped browser | With stackfix |
|---|---|---|
| 21 December, 21:30 to 22:00 | passed 0 of 3 | passed 5 of 6 |
| 22 December, 07:45 to 08:17 | passed 9 of 10 | passed 10 of 10 |

A page of a third party (`peet.ws/turnstile-test/managed.html`):

| When | Shipped browser | With stackfix |
|---|---|---|
| 22 December, 08:18 to 08:38 | passed 0 of 6 | passed 0 of 6 |

How to read this:

- The runs of the 22nd were in an order drawn by lot beforehand, and the
  code in the browser's memory was read in each run to be sure which form it
  had. Those of the 21st took turns, but not by lot, and are few. A
  difference like theirs comes up by chance in about 1 of 20 cases.
- On the evening of the 21st the change made a difference. The next morning
  there was none to make: the same shipped browser passed nearly every time.
  What changed in between is not known. Cloudflare weighs many things, and
  not only the browser.
- On the other page the box came every time, with the change and without.
- Why the change would matter to Turnstile is a guess. Its code was not
  taken apart to find out.
- What happens after a click was not measured.

## stackfix.elf by itself

On 24 December, for about ten minutes, with blep's own switch off:

| What was looked at | Result |
|---|---|
| Sent with no page open, then a page opened | It found the browser by itself. The page opened after that one saw the current format in its first statement |
| Sent again with that page open, twice off and twice on | The page saw each change, the two that were timed within a second, without a reload |
| `nc`, which had sent it, stopped with Ctrl-C | stackfix went on |
| Cloudflare's own test page, once | Passed without a click. One run says little, see above |

## What was not measured

- Any firmware other than 4.03.
- Rest mode. `payload/main.c` opens its port anew when the console takes it
  away, but that was only tried on a computer, with a guess at what the
  console does.
- Whether a game notices anything. The numbers above say it should not. The
  one game that was tried brought the console down after a few minutes, and
  did so again at the same place with neither stackfix nor blep running, so
  it says nothing about them.
- Running for days, and `stackfix.elf` for longer than those ten minutes.
