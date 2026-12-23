# Adding it to your payload

Copy four files from [`stackfix/src`](../src), or add this repository as a
submodule:

| File | What it is |
|---|---|
| `stackfix.h`, `stackfix.c` | The change and the watcher. Plain C99, no console API, no threads, no allocation. |
| `stackfix_ps5.h`, `stackfix_ps5.c` | How they reach the browser with ps5-payload-sdk. |

They are under the MIT license, so they fit into GPL and closed payloads
alike. They need nothing beyond what the SDK links by default.

## A payload that does one thing at a time

```c
#include "stackfix.h"
#include "stackfix_ps5.h"

static stackfix_t fix;            /* about 19 KB: not on a small stack */
static stackfix_ps5_t ps5;

if(stackfix_ps5_needed()) {       /* firmware before 6.00 */
  stackfix_init(&fix, stackfix_ps5_init(&ps5));
  stackfix_enable(&fix, 1);
}
for(;;) {
  int wait = stackfix_tick(&fix, now_ms());   /* a monotonic clock */

  usleep(1000 * wait);         /* or your own work, for about that long */
}
```

Call `stackfix_init()` and `stackfix_ps5_init()` once: they clear what is
known about the running processes.

`payload/main.c` is a complete example. If your loop can take longer than
`wait`, nothing breaks: a page that opens in the meantime may see the old
format until the next tick.

When `stackfix_ps5_needed()` says no, skip `stackfix_init()`: a `stackfix_t`
that is all zeros stays off whatever is asked of it, and a tick does nothing.

## A payload with threads

Give it a thread of its own, and **one mutex for everything that uses the
SDK's kernel access**:

- `stackfix_tick()` and `stackfix_ps5_needed()`
- every `dlopen()`, `dlsym()` and `dlclose()`
- every `kernel_*()` and `mdbg_*()` call of your own

This is not a rule of stackfix but of the SDK, see
[Traps](how-it-works.md#traps). `examples/threaded.c` shows the whole thing.
A stack of 256 KB is plenty for the thread.

If you would rather not hold that mutex for a whole tick (a search in an
unknown engine takes about 35 ms for each), wrap the four functions of
`stackfix_ops_t` and lock inside each of them. Then you need a **second
mutex**, around `stackfix_tick()`, `stackfix_enable()` and everything that
reads `stackfix_t`, because the first one no longer protects it. Take the
second one first, always.

If the payload can end while the thread runs, take the mutex around
`stackfix_tick()` before `_exit()`, and the SDK's as well if that is another
one, and do not give them back. The SDK changes the credentials of your
process for the length of each memory access, and a payload can share them
with the loader that started it; they must not be left like that. And between
its two writes a page has only one of the two bytes. Use `_exit()`, not
`exit()`: that one runs more code first, which may want the same mutex.

## A switch

`stackfix_enable(&fix, 0)` puts the shipped bytes back in every process that
was changed; the next ticks do it. **It is off when `fix.count` is 0**, not
before: a process that cannot be written stays in the list and is tried
again for as long as it runs. From then on a tick does nothing and costs
nothing, so the thread may keep running. `stackfix_enable(&fix, 1)` starts
again.

If your payload exits, switch it off and tick until `fix.count` is 0 if you
want the browser as shipped. Otherwise the open pages keep the change until
they are closed, which is harmless. If you save the setting, save "on"
before you switch and "off" after `count` is 0: a payload that dies in
between then finds its pages again.

## Showing what it did

Read these from `stackfix_t`, with the mutex held that is around
`stackfix_tick()`:

| Field | Meaning |
|---|---|
| `on` | what `stackfix_enable()` set |
| `fixed` | processes changed since the start, without those that had the change already |
| `refixed` | times a process had lost the change and got it again |
| `unsupported` | processes whose engine does not have the code |
| `failed` | processes that could not be read or changed |
| `firmware` | which engine it is: `"4.03, 4.50, 4.51"`, `"found by search"`, or `NULL` before one was seen |
| `list_errors` | failed listings of processes in a row |
| `procs[0..count-1]` | the running ones, each with a `state` |

## Without the SDK's functions

Fill in a `stackfix_ops_t` with your own: list the processes called
`SceNKWebProcess`, say where `libSceNKWebKit.sprx` is mapped, and read and
write memory. Three things matter:

- `read` must return an error when it did not copy everything. A buffer that
  silently keeps its old content could look like code that is already
  changed.
- The start time that `list` gives must stay the same while a process runs.
  The console's own `ki_start` does not: all of them move when the clock is
  set. Use the difference to your own process.
- Do not attach to the process with ptrace for this. See
  [Changing it](how-it-works.md#changing-it).

For a single process you already have a handle on, `stackfix_identify()` and
`stackfix_set()` work without the watcher.

## Testing it

1. Open [the check page](../check/index.html) in the console's browser (put
   it on any web server). It says *Old format*.
2. Switch stackfix on. Within a second the page says *Current format*,
   without a reload.
3. Switch it off. The page goes back to *Old format*.

If you change the library, run `make test sanitize mutants`. The tests run
on a computer, against made-up processes that start late, end early and
fail at random; `mutants` breaks the code in 64 ways and checks that the
tests notice each.

## One at a time

Two payloads that both run stackfix do not harm each other: the second finds
the change in place. But when one of them switches it off, it is off for the
pages that are open, and the other does not notice until a new page process
starts. Tell people to use one.
