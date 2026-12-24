# Two bytes, sometimes: the PS5 browser and "Verify you are human"

*December 2026. Everything here was measured on one PS5 with firmware 4.03.*

A download page asks you to prove that you are human. On a phone you don't
even notice. On the TV the PS5's browser shows a box, you click it, it
thinks for a while, and then: **error 600010**. You try again. Same thing.

We wanted to know why, and whether a homebrew payload can do something about
it. This is what we tried, what we got wrong, the two bytes we ended up
with, and what we learned about kstuff on the way.

**The short version**

- The browser of firmware 5.50 and earlier writes JavaScript error traces in
  a form that WebKit gave up in 2021. Changing two bytes in memory gives it
  the current form.
- One evening that was the difference between never passing the check and
  nearly always passing it. The next morning the untouched browser passed as
  well. **The other side decides, and it changes its mind.** Often you need
  nothing at all.
- So keep the change as a switch that is off, for the days when you need it.
  It is in this repository as [stackfix](stackfix), a small payload that you can
  use as it is or build into your own ([the code](#the-code)).
- If you load your own modules into a system process and it dies with
  `self_pager_activate ... error 46`, jump to
  [the kstuff part](#the-other-problem-kstuff-and-pages-that-come-late).
- Yes, the browser engine of a newer firmware can run on an older one. We did
  it to find all this out, and [wrote down how](#a-newer-browser-on-an-older-firmware).

**What this is not.** It does not solve captchas and it does not pretend to
be another browser. A check that wants a person still gets one, sitting on
the couch with a controller. We did not take Cloudflare's code apart either,
so everything about *why* it cares is a guess and is marked as one.

## Is it broken, or is it saying no?

The check was Cloudflare's Turnstile. Their documentation lists the 600
family of errors as
["Generic challenge failure"](https://developers.cloudflare.com/turnstile/troubleshooting/client-side-errors/error-codes/):
the browser looked like a bot. That can still mean anything, so we went
through the dull explanations first.

| Suspect | What we saw |
|---|---|
| The clock | 78 minutes fast! With PSN blocked, the console can't set its clock. We set it right. Same error. |
| The DNS blocker | Did not block anything the check needs. |
| A script that crashes | WebKit's own remote inspector showed no error. The page sends its answer, the server replies "200 OK", and *then* the box fails. |

That last row is the interesting one. Nothing in the browser was broken. The
server looked at what it got and said no. And the same console had passed
these checks until about the start of December, as far as we remember, with
no update in between.

Fix your clock anyway. A wrong one is a known way to fail this check, and it
is the easiest thing to rule out. (A payload can do it too: ask an NTP server,
then `settimeofday()`. That works on 4.03.)

## Making a new browser old again

What does the server not like about this browser? It is WebKit from 2020, so
the honest answer is "take your pick". We picked, one by one:

- **Newer encryption.** We got TLS 1.3 to work in the old browser, with the
  network libraries of a newer firmware. Still 600010.
- **A newer version number** in the user agent. Still 600010. (Not something
  to ship anyway: a browser that lies about its age contradicts itself in a
  hundred other places.)
- **The missing JavaScript functions**, written in and running in every
  frame. Still the box.

Then we turned the question around. We got the browser engine of firmware
10.01 to run on the 4.03 console ([how](#a-newer-browser-on-an-older-firmware)).
It passed right away, without a click. So now we had a browser that works, and could make it *worse*
step by step until it failed:

| The new engine, but with... | Passed without a click? |
|---|---|
| nothing changed | yes, every time (6 runs and more) |
| the old user agent | yes |
| the new JavaScript functions removed, the old `navigator` values | yes |
| TLS 1.2, the same handshake as the old browser | yes |
| the old HTTP/2 settings | once the box, then yes |
| the whole network side the same as the old browser's | yes, 2 of 2 |
| all of that, and 27 newer CSS and DOM features off | once yes, once the box |

We had expected one row to say "no". None did. Two things came out of it:

1. The network is not it. A browser with exactly the old one's handshake
   passed.
2. It looks like a score, not a rule. No single thing failed, but with
   everything piled up it became a coin toss.

It also buried a theory. On the first night we had written down that this
browser could *never* pass, because it has no JIT, no WebAssembly and no
WebGL. The engine of 10.01 has none of these either, and it passed. We had
been very sure, too.

## Two bytes

What was left was the engine itself, so we compared what the two of them
*say*. One small thing stood out. Ask both for an error trace from a function
without a name:

```
https://example.com/a.js:3:14        firmware 4.03
@https://example.com/a.js:3:14       firmware 10.01, and every WebKit since 2021
```

In WebKit each line is `name@place`. When there was no name, the old engine
left out the `@` as well. Yusuke Suzuki
[changed that](https://github.com/WebKit/WebKit/commit/f704434fa1f9cc1b06689f9ec926ce5dc02e1975)
in February 2021, so that scripts can simply split a line at the `@`.

You can see why that matters with a file such as
`https://cdn.example/lib@2/a.js:3:14`. Split the old line at the `@` and you
get a function called `https://cdn.example/lib`. A script that sorts browsers
by their traces will find ours odd. Whether Turnstile does that is our guess,
not something we know.

In the old engine, the code is two jumps that skip the `@`:

```
test rax, rax            is there a name?
je   +0x3e               no: skip the '@'      ->  je +0x06
cmp  dword [rax+4], 0    is it empty?
je   +0x38               yes: skip the '@'     ->  je +0x00
...                      append '@'
```

Let both jumps land on "append" and you have the format of 2021. Two bytes.
Each one can be written alone and the code is valid at every moment, so the
browser doesn't have to be paused.

## The evening we were right, and the morning after

We opened Cloudflare's own
[test page](https://debug.challenges.cloudflare.com/) again and again, each
time with a fresh browser. Nobody clicked. Either it passed by itself, or it
showed the box.

| Page | When | Untouched | With the two bytes |
|---|---|---|---|
| Cloudflare's test page | 21 Dec, evening | **0 of 3** | **5 of 6** |
| Cloudflare's test page | 22 Dec, morning | **9 of 10** | **10 of 10** |
| Another site's test page | 22 Dec, morning | 0 of 6 | 0 of 6 |

After the first row we were celebrating. The second row is why this post has
"sometimes" in its title.

Same console, same browser, same address, same page: from 0 of 3 to 9 of 10
overnight, and we had not touched it. On the 23rd it went on like this.
Somebody clicked the box on that other test page with the untouched browser,
and it passed (one try). So did a real page on the download site that had
given us 600010 three days before.

| ![The box](images/box.png) | ![Passed](images/pass.png) |
|---|---|
| 08:14, untouched: the box ("Verify you are human"). The nine untouched runs before it had passed. | 08:16, with the two bytes: passed. |

So here is what we believe, in order of how sure we are:

- **Sure:** the change does what it says. 600 pages in a row got it, and all
  300 of them that could report saw the new format from their very first line
  of script.
- **Sure:** the result depends on the other side as well. With the same
  browser, the time and the site made more of a difference than our two bytes.
  Your address may matter too; we only had the one.
- **Likely:** when the score is close, the two bytes can tip it. 0 of 3
  against 5 of 6 happens by chance about once in 20 times, and the order of
  those runs was not drawn by lot. A hint, not a proof.
- **Not true:** "this fixes captchas on the PS5". Please don't sell it as
  that.

## If you are stuck at the box

1. **Check the clock.** On a console without PSN it drifts, or worse.
2. **Check your blocker.** `challenges.cloudflare.com` has to be reachable.
3. **Just try again**, later, with the browser closed in between. For us,
   waiting until the next morning did as much as all our work.
4. **Open [the check page](stackfix/check/index.html)** on the console, from
   any web server at home (`python3 -m http.server` in that folder will do).
   Does it say *Old format*? Then the two bytes are missing, and it is worth
   trying them.
5. **Compare properly.** Ten times with, ten times without, taking turns. Two
   tries prove nothing. We know.
6. **Still the box, every time?** Then this site does not want this browser.
   An account at the site, or your phone, will get you further than more
   patches.

## The code

[stackfix](stackfix) stays in the background and gives every page the two
bytes. The browser starts a new process whenever you go to another site, and
that one is as shipped again, so something has to keep watching.

`stackfix.elf` is ready to download under [Releases](https://github.com/kemalsanli/ps5-captcha-research/releases). Or build it:

```sh
cd stackfix
export PS5_PAYLOAD_SDK=/opt/ps5-payload-sdk
make
make send PS5_HOST=192.168.1.50      # your console, ELF loader on port 9021
```

The console says *stackfix is on*. Send it again and it puts the bytes back
and ends. After a restart of the console it is gone.

The heart of it is short. It compares 72 bytes of code, and only if all of
them are as expected it writes the ones that differ, each on its own:

```c
for(i = 0; i < 2; i++) {
  unsigned char b = on ? bytes[i].fixed : bytes[i].stock;

  if(buf[bytes[i].at] != b &&
     mem->write(mem->ctx, addr + (uint64_t)bytes[i].at, &b, 1)) {
    return -1;
  }
}
```

No ptrace, no change of memory protection, nothing on disk. While nothing
opens it takes 0.13 percent of one core. Most of the code is about doing it
at the right time and about what can go wrong; that is in
[how it works](stackfix/docs/how-it-works.md).

### In your own payload

Four files from [`stackfix/src`](stackfix/src), MIT license, one function to
call in a loop:

```c
static stackfix_t fix;                           /* static: all zeros is "off" */
static stackfix_ps5_t ps5;

if(stackfix_ps5_needed()) {                      /* firmware before 6.00 */
  stackfix_init(&fix, stackfix_ps5_init(&ps5));
  stackfix_enable(&fix, 1);                      /* better: ask the user */
}
for(;;) {
  usleep(1000 * stackfix_tick(&fix, now_ms()));
}
```

If your payload has threads there is one rule you must not miss. It is in
[the integration guide](stackfix/docs/integration.md).

### Making it fit

**Another firmware.** From 6.00 on the browser writes the new format already.
Below that, the same 72 bytes are in every engine we looked at (1.00, 3.20,
4.03, 4.50, 4.51, 5.02, 5.10 and 5.50), only in other places. stackfix knows
those places, and searches when it meets an engine it doesn't know. We could
only try it on 4.03. If you have another one, please tell us what the check
page says.

**Another old habit of the browser.** The way we got here works for other
things as well:

1. Find something the old and the new engine do differently, on a page that
   shows it.
2. Find the commit in WebKit that changed it. Sony publishes the WebKit
   source of its firmwares, so you can see which ones have it.
3. Find the compiled code by something rare in it. For us that was the
   character `@` (`0x40`) next to two short jumps.
4. Change *one* place and look at your page. We had two matches, and one of
   them did nothing.
5. Compare many bytes before you write, write as few as you can, and make
   sure that the code is valid after each single one.

If it takes more than a few bytes, leave it. A half new browser is odder than
an old one.

**A switch, and off at first.** People who don't need it shouldn't run it.
And when they switch it off, put the bytes back.

**You run the website?** Then you can help without any payload. Read both
forms:

```js
function frame(line) {
  // An old WebKit has no "@" before the address of a function without a name.
  var at = /^[a-z][a-z0-9+.-]*:\/\//i.test(line) ? -1 : line.indexOf("@");
  var m = /^(.*?)(?::(\d+))?(?::(\d+))?$/.exec(line.slice(at + 1));
  return { name: at > 0 ? line.slice(0, at) : "", url: m[1], line: +m[2], column: +m[3] };
}
```

## A newer browser on an older firmware

Can the browser of a newer firmware run on an older one? Yes. This is the
engine of 10.01 on a console with 4.03, in its own words:

```
Mozilla/5.0 (PlayStation; PlayStation 5/4.03) AppleWebKit/605.1.15
(KHTML, like Gecko) Version/17.0 Safari/605.1.15
```

The firmware is still 4.03, the browser is three years younger. It opens on
the TV like the old one, does TLS 1.3, and knows the JavaScript and CSS that
the old one has never heard of. For us it was a measuring device and not a
product, but maybe it saves somebody a week.

**There is nothing to download here.** The files are Sony's, and we won't
share them or say where to get them.

What it took, roughly in the order in which we ran into it:

1. **Start in your own process.** The engine is a stack of 12 modules, from
   the text and image libraries up to WebKit itself. Load them into a payload
   of your own first and run a line of JavaScript. When `[3,1,2].toSorted()`
   answered, we knew that the firmware was no obstacle, and nothing of the
   system was in danger yet.
2. **Tell the loader that it is fine.** Each module says which SDK it was made
   for, and a newer one than the console's is refused. We set the field to
   that of the old module.
3. **Give everything new names.** A process that has the old engine loaded
   gets the old one again if you ask for the same name. So all 12 got other
   names of the same length, inside the files too, and live next to the
   originals.
4. **Connect them yourself.** The loader doesn't bind functions between
   renamed modules. We made a list on the computer and wrote some 850
   addresses by hand in each process.
5. **Bring in the pages while kstuff listens.** The next chapter is about
   that.
6. **Fill the gaps.** The new engine asks for 16 functions that 4.03 doesn't
   have. Fewer than we feared, and only three of them mattered for opening
   pages. One was a memory call that 4.03 has under another name, without its
   last argument.
7. **All three processes, or none.** The browser is a window process, a
   network process and one for the pages. They talk in a format that changes
   with every version. With one of them old, the others hang up: *"Received
   invalid message"*.
8. **The window process is the hard one.** The program around the engine is
   still that of 4.03 and expects the old functions. Between the two we put an
   adapter with 32 of them. An add-on that Sony loads into the page process
   had to stay out, since it calls the old engine and crashes.

After that it was steady enough for an evening of tests, a few minutes at a
time. Each process needs 3 to 4 seconds more to start.

**What it is not:** finished. It has to be put in anew at every start, we never
tried video, long sessions or a game next to it, and it still has no JIT and
no WebGL, because Sony builds the new engine without them as well. We also
froze the console once while working on it. If all you want is to pass a
check, this is a crane to hang a picture. That was the point of looking for
two bytes.

## The other problem: kstuff, and pages that come late

This is the part of that experiment that others will end up in too, whatever
they want to load.

The console only runs signed code. kstuff (ours is
[kstuff-ng](https://github.com/EchoStretch/kstuff-ng)) makes it accept
*fake-signed* files: when the kernel asks the security processor "is this file
fine?", kstuff answers in its place. We wrapped a library that way, put it in
front of a browser process, and got this:

```
ERROR: verifyHeader(359) mail retval err -37
[KERNEL] self_pager_activate:740: sceSblAuthMgrAuthHeader returned unexpected error 46
# signal: 11 (SIGSEGV)
# reason: page fault (user read instruction, page not present)
# fault address: 000000080066ac50 (xotext:"libSceLibreSsl3.sprx"+0x56c50)
```

First we blamed the newer library. Then we wrapped the console's *own*
library, the very same code, and it crashed the same way. So it was the
wrapping.

### Why

kstuff does not listen all the time. In the sources of December 2026 it listens
during five system calls: starting a program (`execve`), loading a module
(`dynlib_load_prx`), and three small ones that ask what a program may do and
which SDK it was made with. That keeps it light.

But the kernel is lazy. It maps a module and reads its pages later, one by
one, when somebody touches them. Each time, the question "is this fine?"
comes up again. By then the system call is long over and nobody answers for
us. The real security processor does, and it says no.

Maksio2019 found and explained this in
[kstuff-lite issue #93](https://github.com/EchoStretch/kstuff-lite/issues/93).
Without that report we would have searched for much longer.

### Do you have this problem?

Probably not, if you just start games and apps. kstuff-ng and kstuff-lite tell
the kernel to bring in all of an app's `eboot.bin` while they are still
listening; kstuff-ng also does it for `eboot2.bin`. You meet it when a payload

- puts its own version of a system library in front of a system process, or
- loads larger modules into a process that is running already.

The mean part: it can work for a while. The pages that were touched in time
are fine. It dies at the first function that nobody has called yet.

### What didn't help

- Keeping the file open in a second process, so that the pages are "there".
  Every process is asked again.
- Loading the module a little later. It loads, it starts, and then it dies in
  some other place.

### What did

Touch every page *while kstuff is listening*. And there is a neat way to do
that from a payload: call `dynlib_load_prx` with the address of the page as
the "path".

```c
for(page = base; page < base + size; page += 0x4000) {
  /* "Load the module whose path is this page." There is none, so the call
     fails. But to find that out, the kernel had to read the page, in the
     middle of a call during which kstuff answers for the check. */
  syscall(594, (const char *)page, 0, &out, 0);
}
```

The first try still crashed, only later. Code on the PS5 is execute-only, so
the kernel couldn't read those pages as a "path" either. They have to be
readable for a moment. With that, the errors stopped: 12 modules, 6,125 pages
(96 MB), in each of the three browser processes, some 3 or 4 seconds for all
the work on one process.

[`kstuff/fself_touch.c`](kstuff/fself_touch.c) has it as one function:

```c
int handle = sceKernelLoadStartModule("/data/my/module.sprx", 0, NULL, 0, NULL, NULL);

if(handle > 0 && fself_touch(handle) < 0) {
  handle = -1;               /* not checked: don't call anything in it */
}
```

**To fit it to your case:**

- *A module in your own process:* as above. The module's own start routine
  runs before you get the handle, so before any of this. All of ours got
  through it; we can't promise that yours does.
- *A module in another process:* the loop has to run in there, since every
  process is asked on its own. Ours was 66 bytes of code, called once.
- *A library that the process loads at its start:* too late, it crashes
  before you can do anything. Let the process start with the original, and
  load yours after that.

**What we don't know:** whether the kernel throws such pages out again when
memory gets tight, and asks once more. In our sessions, minutes and not days,
it didn't. Also, a page that by chance begins with the path of a real module
would load it. We have not seen that, but we did see a page that began with
`/`.

**For those who work on kstuff:** the complete answer is on your side. Listen
in `self_pager_activate` as well, as the issue proposes, or give payloads a
call that says "bring in all of this module now". We have tried neither.

### More things that cost us hours

- **"mount flag / attribute error"** when loading a module: the file isn't
  executable. `chmod 0755`.
- **You load your version and get the old one.** The loader goes by the
  module's name, and there is one with that name already. Give yours another
  name, inside the file too.
- **Signal `0xa0020101`:** something called a function that was never found.
  After renaming, look at the imports first.
- **`mdbg_copyout()` says 0 for memory that isn't there** and leaves your
  buffer as it was. Fill it with a pattern first and check that it's gone.
- **The SDK's kernel functions are not made for two threads at once.**
  `dlopen()` uses them too. One mutex around all of it.
- **Never let a process die while you hold it with ptrace.** We restarted the
  home screen while a stopped browser process was still attached. The console
  waited for that process forever, no app would start, and only a reboot
  helped, jailbreak included. It is why the final code has no ptrace in it.

## How much of this was tested

| | |
|---|---|
| The two bytes, and stackfix's library | on a PS5 with 4.03, as part of [blep](https://github.com/kemalsanli/blep), a package installer: 600 pages, 50 minutes, switched on and off. [The numbers](stackfix/docs/evidence.md) |
| `stackfix.elf`, the payload around it | on a computer, and for a few minutes on 4.03: it found the browser by itself and could be switched off and on with a page open. Not over days, and not through rest mode |
| Touching the pages | on the same console, with kstuff-ng, in our own process and in the browser's |
| `kstuff/fself_touch.c` as it is here | a tidied version of the code that ran. It builds, and passed its tests on a computer. **This file has not been on a console yet.** |
| The new engine | one evening on 4.03, a few minutes at a time |
| Firmwares other than 4.03 | not tested |

Numbers that you measure yourself, with another firmware, country or site,
are welcome as an issue. Also the boring ones. Above all the boring ones.

## Thanks

- [Yusuke Suzuki](https://github.com/WebKit/WebKit/commit/f704434fa1f9cc1b06689f9ec926ce5dc02e1975),
  whose change to WebKit this is.
- [John Törnblom](https://github.com/ps5-payload-dev/sdk) for the payload SDK
  under all of it.
- sleirsgoevy, [EchoStretch](https://github.com/EchoStretch/kstuff-ng),
  drakmor and everybody else behind kstuff, and Maksio2019 for issue #93.

Text and code: [MIT license](LICENSE). There are no files of Sony's in here.
Not affiliated with Sony, Apple or Cloudflare.
