# FRAMELIMIT — the scalar stack-frame limit

Status: investigation, 2026-11-30.  The word/byte frame-entry bug found
here was fixed in `lib/libc/csv.s` on 2026-11-30.  `c0` still caps the
scalar area at 120 bytes; raising that cap is not part of the fix.  All
measurements were made with host-built passes from this tree; the
experimental `c0` and patched assembly used for the probes were kept
outside the tree.

## The short version

`c0` refuses a function whose scalar-local area passes **120 bytes**
(`ER_D_FL`, "locals too large").  That number is a conservative guard
around several byte-sized fields and one older helper, not a single
architectural limit.  The real boundaries are:

| Boundary | Limit | Why |
|---|---:|---|
| `c0` scalar-frame check | **120 bytes** | `regalloc.c`, `off > 120` |
| `savebase` in the AST | **255 bytes** | emitted and read as one byte |
| Scalar locals in one function | **127** | 128 locals desynchronise the AST stream; the function after it is lost |
| Callee-save restore | not the limit | `fex*` helpers use full 16-bit `iy + offset` arithmetic |
| `(iy+d)` addressing | not the limit | `c1` already has far-frame-slot paths for slots outside the 7-bit window |

The old word/byte frame-entry helpers had a further 128-byte limit.  That
was a real bug, not a design boundary; it is fixed (see below).

So the existing 120 is the safe value for all functions, but it is not
the value the code generator is fundamentally stuck with.  A safe raise to
124 is nearly free; 128 needs a `c1` diagnostic removed; 129–255 needs
that plus the `c0` cap raised and the local count kept at 127 or below;
anything above 255 needs the AST format widened.

## Where 120 comes from

`c0` lays scalar locals out downward from `IY`:

```
iy-1                 first scalar byte
...
iy-savebase          last scalar byte
iy-savebase-2        saved BC
iy-savebase-4        saved IX
...                  a four-byte gap, then arrays
```

The check is in `libexec/c0/regalloc.c`, `assignFrmOff()`:

```c
off = maxoff;
frameSaveBase = off;
if (off > 120)
        gripe(ER_D_FL);
```

The `120` keeps both callee saves inside the signed 7-bit `(iy+d)` window
(`-128..127`) with four bytes of margin.  It also happened to keep callers
below the old 128-byte word/byte frame-entry helper boundary described
below; that helper bug is fixed, so this is no longer a reason for the
number.

Arrays are not part of this sum.  They are placed after the scalar area
and the four-byte save gap, and a frame with a large array already runs to
thousands of bytes.  Register allocation can also move locals out of the
frame, and static locals are no longer given frame slots at all, so 120 is
a maximum for locals that actually stay on the stack, not a count of
declarations.

## The former 128-byte helper boundary — fixed

`c1` emits `fentnw`, `fentbw`, `fentxw` or `fentbxw` when the first
parameter is a word or a byte.  Those helpers used to read only the low
byte of the scalar-area word after the call and sign-extend it:

```asm
ld      a,(de)          ; -savebase, the low byte says it all
inc     de
inc     de              ; de = the body
...
ld      l,a
add     a,a
sbc     a,a
ld      h,a             ; hl = -savebase, sign extended
add     hl,sp
ld      sp,hl
```

That was correct only while `-savebase` fits in a signed byte, i.e. while
`savebase <= 128`.  At 129 the low byte is `0x7f`, which sign-extends to
**+127**, and the helper moved the stack pointer the wrong way.  The
function could still appear to work if it made no call between building
the frame and returning, because the locals remained addressable through
`IY` and the epilogue restored `SP` from `IY`.  It corrupted whatever sat
above the frame, usually the caller's locals.

This was a dormant interface bug: `c0`'s 120-byte cap was the only thing
keeping callers inside the precondition, and `c1`'s save-offset `.error`
checks did not protect `fentnw`, which has no saves to check.  The helper
was fixed on 2026-11-30 to read both bytes of the word into `HL`; it no
longer depends on the `c0` cap and works for any 16-bit offset.  The fix
is backward compatible for every value the compiler emitted before, and
it is one byte smaller than the sign-extension sequence.

The `q` variants (long first parameter) never had the problem: they spill
their two words and jump into the plain `fent*` bodies, which already read
the whole 16-bit word.

## Why not add a short-immediate `fent*` variant?

The `.dw -savebase` after the call is already a short (16-bit) immediate.
The `w` and `b` helpers read only its low byte and sign-extended it because
`c0` had always kept the value below 128; the high byte was dead.

A new one-byte-immediate variant would have saved one byte per call site,
but it would also have frozen the 128-byte ceiling in place, added another
set of helper names for every save/argument combination, and required
matching changes in `c1`'s suffix selection and the peephole's `r_hlarg`
name list.  That was the wrong trade.

The fix reads the whole word with two `ld a,(de)` loads:

```asm
ld      a,(de)
inc     de
ld      l,a
ld      a,(de)
inc     de
ld      h,a
```

That is six bytes against the seven the low-byte sign-extension took
(`ld a,(de)`, two `inc de`, then `ld l,a / add a,a / sbc a,a / ld h,a`),
so the fix is also one byte smaller and needs no call-site change.  The
call sites keep emitting `.dw -savebase`; only the `fent*w`/`fent*b`
bodies changed.  A one-byte immediate remains worth considering only as a
later size optimisation if profiling ever shows that one byte per
parameter-bearing function matters.

## What was measured

Host `mxccc` from this tree, compiling small probes with the normal
include paths.  Structural cases were linked and run under
`src/usersim/sim`; exit status was compared with the expected value.
For probes past the `c0` check, a host `c0` built from the same sources
with only the `off > 120` test raised was placed in front of the real
`c1`, assembler and linker.  For probes past `c1`'s save diagnostics,
the `.error scalar frame too large ...` lines were removed from the
generated assembly before assembling.

### Baseline and the `c0` check

| Probe | Frame | Result |
|---|---:|---|
| 60 address-taken `int` locals | 120 | compiles |
| 61 address-taken `int` locals | 122 | `c0`: `locals too large` |

### No-parameter functions, check raised

All of these are far-addressed scalars, because their addresses are taken.

| Probe | Frame | Result |
|---|---:|---|
| 100 `int` locals | 200 | links and runs, exit value correct |
| 124 `int` locals | 248 | links and runs, exit value correct |
| 127 `int` locals | 254 | links and runs, exit value correct |
| 63 `long` locals | 252 | links and runs, exit value correct |
| 64 `long` locals | 256 | links and runs; `savebase` wrapped to 0, but no saves were needed |
| 63 `long` + 3 `char` locals, BC and IX saves | 255 | links and runs after removing the `.error` lines, caller's BC preserved |
| 63 `long` + 3 `char` locals, BC only | 255 | links and runs after removing the `.error` lines, caller's BC preserved |

### Parameter functions, where the 128-byte helper used to matter

Before the `csv.s` fix:

| Probe | Frame | Result |
|---|---:|---|
| `int` first parameter + 63 `int` locals | 126 | runs correctly |
| `int` first parameter + 64 `int` locals | 128 | runs correctly; caller's array intact |
| `int` first parameter + 65 `int` locals | 130 | **wrong**; caller's array corrupted |
| `int` first parameter + 64 `int` locals + BC save | 128 | runs correctly after removing the `.error` line |
| `int` first parameter + 64 `int` + 64 `long` locals, BC and IX saves | 254 | hangs/crashes; the `w` helper allocates the wrong amount |

The 130-byte case was the instructive one: without a call between frame
setup and return it produced the right answer.  With the caller holding a
200-byte array across the call, two words of that array were overwritten
and the process returned 188 instead of 244.  That was a silent
miscompile, not a diagnostic.

After the fix:

| Probe | Frame | Result |
|---|---:|---|
| `int` first parameter + 65 `int` locals | 130 | runs correctly; caller's array intact |
| `char` first parameter + 65 `int` locals | 130 | runs correctly; caller's array intact |
| `int` first parameter + 64 `int` locals + BC save | 128 | runs correctly after removing the `.error` line |
| pointer first parameter + 63 `long` + 2 `char` locals, BC and IX saves | 254 | runs correctly after removing the `.error` lines |
| direct `call fentnw` + `.dw -2048`, then a 2400-byte callee frame | 2048 | marker at `iy-2048` survives the callee; old helper overwrote it |
| same direct test with the old helper | 2048 | marker overwritten; returned 180 instead of 90 |

The last two rows are a direct assembly test, not a `c0`-generated frame:
`c0` still caps the scalar area at 120 and `savebase` is still one byte, so
nothing in the current compiler emits `-2048`.  The test establishes that
the helper itself now honors the full 16-bit word.

### Locals count

| Probe | Result |
|---|---|
| 127 locals in a function | the following function is emitted and links |
| 128 locals in a function | `c1` loses the following function; link fails with `undefined symbol: _main` |

This is independent of the frame size: a function with 128 one-byte
locals (frame 128) already shows it.  The AST local count is a byte, and
something in the local scan desynchronises at 128.  The practical maximum
today is therefore 127 locals, regardless of how the frame is raised.

### `savebase` wrap

A no-parameter function with 64 `long` locals and a register `int` has a
256-byte scalar area.  Because `savebase` is emitted as one byte, `c1`
received 0, emitted `.dw 0`, and placed the BC save over the top of the
locals.  The function itself still returned the right value, but the
caller's register variable was corrupted: the probe returned 249 instead
of 242.  This is why 255, not 256, is the encoding boundary.

## What is *not* the limit

The following looked like plausible causes but are not:

- **Callee-save restore.**  `fexbx`, `fexx` and `fexb` in `csv.s` form
  the save address with `push iy / pop hl / add hl,bc`.  They handle
  offsets well past `-128`; a 255-byte frame with both saves restored
  correctly.  The `.error scalar frame too large for BC/IX restore` checks
  in `c1/parseast.c` are left over from an earlier helper design.
- **Far scalar access.**  `c1/lower.c`'s `farslot()` and the
  far-`LOCALVAR` path in `c1/rewrite.c` already form frame addresses with
  16-bit arithmetic.  Probes with far `int`, `long` and `char` locals,
  increments, compound assignment, conditions and ternaries all ran
  correctly at frames of 190 to 255 bytes.  Far scalar access has
  historically been exercised mainly by array bases, so it still wants
  regression coverage before it is relied on at scale.

## Options

### 1. Raise to 124 only

Change the constant in `c0/regalloc.c` from 120 to 124.  This keeps both
saves at `-126` and `-128` and does not trip the `c1` `.error` checks.
Gain: two `int` locals.

### 2. Raise to 128

Change `c0` to 128 and remove or relax the `c1` save-offset `.error`
checks.  A frame of 128 puts the saves at `-130` and `-132`, which the
existing helpers already handle.  A parameter function at 128 with a BC
save was verified.  Gain: four `int` locals.

### 3. Raise to 255

The frame-entry helper fix needed for this is already in `csv.s`; what
remains is policy and encoding:

- Raise the `c0` check to 255.
- Remove or relax the `c1` save-offset `.error` checks.
- Keep the scalar area at or below 255, because `savebase` remains a
  one-byte field.  255 was verified with both BC and IX saves.
- Keep the local count at or below 127, or widen the AST local count.
- Add regression probes for: word parameter, byte parameter, long
  parameter, no parameter; no save, BC only, IX only, both; far `int`,
  `long`, `char`; a caller with live locals across the call.

This doubles the practical scalar capacity from 60 to 127 `int` locals.

### 4. Go beyond 255

Widen `savebase` in the AST and local count in the AST, or move to a
different header encoding.  `framesize` is already a 16-bit word.  The
passes should also agree on a policy cap: arrays can already build very
large frames, but the machine has one 64K address space and no stack
guard, so "unlimited" is not a useful target.

## Workarounds today

For a function that hits `locals too large` now:

- Reduce the number of stack-resident scalars, or split the function.
- Move a group of scalars into an array; arrays are outside the 120-byte
  sum and already use the far-slot paths.
- Make large or long-lived locals `static`; they are excluded from the
  frame, at the cost of recursion and reentrancy.
- Mark hot word locals `register` so `c0`'s allocator can move them into
  BC or IX.

## References

- `libexec/c0/regalloc.c` — `assignFrmOff()`, the 120-byte check and the
  scalar/array layout.
- `libexec/c0/outfn.c` — function header; `emit1((unsigned char)frameSaveBase)`.
- `libexec/c1/parseast.c` — reads the header; save-offset `.error` checks.
- `libexec/c1/lower.c` — `farslot()`.
- `libexec/c1/rewrite.c` — far-`LOCALVAR` address arithmetic.
- `lib/libc/csv.s` — `fent*` frame setup and `fex*` callee-save restore.
- `docs/CCC_LIMITS.md` — user-facing summary, currently says 60 `int`
  locals / 120-byte frame.
