# How it works

## The difference

`Error.stack` is text. In WebKit every line is a function's name, an `@`
and where the function is:

```
load@https://example.com/a.js:3:14
```

A function without a name has nothing to put before the `@`. Until 2021
WebKit then left out the `@` as well:

| Engine | The line of a function without a name |
|---|---|
| WebKit before February 2021 | `https://example.com/a.js:3:14` |
| WebKit since then | `@https://example.com/a.js:3:14` |

WebKit changed it in commit
[`f704434fa1f9`](https://github.com/WebKit/WebKit/commit/f704434fa1f9cc1b06689f9ec926ce5dc02e1975)
(1 February 2021, [bug 221184](https://bugs.webkit.org/show_bug.cgi?id=221184))
"to make the format simple for parsing in JS (splitting with '@' to extract
URL and function name)". The browser of firmware 5.50 and earlier is built
from older WebKit. Sony publishes its source, and `StackFrame.cpp` in
`WebKit-500.zip` still has the old code while `WebKit-600.zip` has the new.

## What is changed

`JSC::StackFrame::toString()`, in `libSceNKWebKit.sprx`:

```cpp
traceBuild.append(functionName);
if (!sourceURL.isEmpty()) {
    if (!functionName.isEmpty())
        traceBuild.append('@');
    traceBuild.append(sourceURL);
```

The inner `if` became two conditional jumps, one for a string that is not
there and one for an empty string:

```
+27  48 85 c0        test rax, rax            functionName
+30  74 3e           je   +0x3e  -> +94       no string
+32  83 78 04 00     cmp  dword [rax+4], 0
+36  74 38           je   +0x38  -> +94       an empty string
+38  80 7d c8 00     cmp  byte [rbp-0x38], 0  append('@')
...
+94                                           append(sourceURL)
```

stackfix changes where the two jumps go, one byte each:

| Byte | Shipped | Changed | The jump then goes to |
|---|---|---|---|
| +31 | `3e` | `06` | +38 |
| +37 | `38` | `00` | +38 |

So the `@` is always appended. The first jump still skips the `cmp` that
would read a string that is not there.

What upstream does is slightly more: it also writes the `@` when there is no
URL. stackfix leaves those lines as they are (`name` instead of `name@`).

There is a second function with the same shape, `StackVisitor::Frame::
toString()`. It belongs to the engine's own debugging output and upstream
did not change it, so stackfix does not either. Changing it alone was tried
on a console and does nothing to `Error.stack`.

## Finding it

The 72 bytes around the jumps (from 27 before the first one shown above to
45 after it) are the same in all five engine builds of firmware 1.00 to
5.50, and occur exactly once in each. stackfix looks at the places it knows
([firmware.md](firmware.md)) and compares all 72 bytes. When none matches,
it reads the engine's code from start to end, twice, and uses the place only
if there is exactly one: a process that is just ending must not pass for a
short engine. One reading takes about 1.4 seconds on a console and does not
stop the browser. With an engine smaller than the known ones it waits 10
seconds first, in case the rest is still being mapped. The next process
finds the place at once.

It never writes unless all 72 bytes are as expected. On any other engine it
does nothing.

## Changing it

The browser runs pages in processes called `SceNKWebProcess`. Pages that
apps show inside themselves run in processes of the same name and get the
change as well. Each process has its own copy of a changed page of code, so
the change is made in each of them, and is gone when the process ends.

A new one starts often: at least whenever the console opens a link in the
browser. On firmware 4.03 the engine is in its memory 120 to 140 ms after
the process appears, and stackfix looks every 10 ms while one is starting.
In a test with 600 new processes, the first statement of every page that could
report (300 of them) already saw the change ([evidence.md](evidence.md)).

It uses the memory calls of ps5-payload-sdk (`mdbg_copyout` and
`mdbg_copyin`):

- **No ptrace.** The process is never stopped or attached to. A browser
  process that ends while something is attached to it can hang the
  console's process manager, and with it the home screen, until a restart.
- **No change of memory protection.** `kernel_mprotect` writes to kernel
  structures of a process that keeps running. It is not needed: the calls
  above reach code that is execute-only.
- **One byte at a time.** Between the two writes the code is valid, and does
  one of the two behaviours for each of the two cases. No thread can see
  half an instruction.

After a change, the code is read back and compared, and looked at again
0.1, 0.5 and 2 seconds later, also at another address if the console has
loaded the engine anew by then. Writes that fail are tried 8 times, further
and further apart, and then that process is left alone. Switching off is
different: a process that has the change is tried again until it is as
shipped or has ended.

## Finding a new process with little work

It has to be cheap, because it runs for as long as the console does, next to
a game. It looks 10 times a second. That is enough: the engine is in a new
process only after 120 to 140 ms, and once the process is seen, stackfix
waits for the engine in short steps. Measured with pages from the local
network, a look every 200 ms was still in time for the first statement of
each page, one every 400 ms was not.

Pids are given out in order, so a look asks for the names of the 32 pids
after the one given out last, and of those that are less than a second old
(a process gets its name some milliseconds after its pid). That is a
microsecond or two for each. Which pid was the last, it knows from the start
times: the highest pid in use can be far lower (the browser used a hundred
and was closed) or higher (pids start again at the bottom after 99999).

Listing every process takes about 3 milliseconds. That happens every 10
seconds, for what the short looks miss, and whenever the last look is more
than half a second ago. They miss a page when more than 32 processes came
and went before it without being seen, and when the pids start again: that
page can get the change up to 10 seconds late, the next one is in time.

What it comes to is in [evidence.md](evidence.md#what-it-costs).

## Traps

Found while writing this, and worth knowing for any payload:

- `mdbg_copyout()` returns 0 for memory that is not mapped, and leaves the
  buffer as it was. `stackfix_ps5.c` fills the buffer with a pattern first
  and checks that it is gone.
- The SDK's kernel access (`kernel_copyin`, `kernel_copyout` and everything
  built on them, `mdbg_*` and `dlopen()` included) works in several steps on
  one pipe. Two threads that do it at once can read or write the wrong
  kernel address. Use one mutex for all of it.
- `kernel_get_proc()`, and with it `kernel_dynlib_*`, remembers where it
  found the last 100 pids and does not notice that one of them belongs to
  another process by now. That takes a full round of all pids.
  `stackfix_ps5.c` compares the pid in the record before it uses it, and
  leaves the page alone when it is another one. A record that nobody uses at
  that moment still has the old pid and cannot be told apart.
- `mdbg_*` give the calling process other credentials for a moment, and a
  process that ends in that moment leaves them behind where they are shared.
  The console's package installer was asked with and without them on firmware
  4.03, and answered the same.
- A process's start time (`ki_start`) is worked out from the clock: when the
  clock is set, the start times of all running processes move with it. So a
  pid and a start time that were saved do not match any more. Differences
  between start times, or to `kern.boottime`, stay the same to the
  microsecond.
