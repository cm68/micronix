# PROC — a process-handle device, and ptrace as ioctls

Status: **implemented**, 2026-11-30.  The interface is a `/dev/proc`
character device, served by `proc.mod`; an open file is a process handle
and `PIOCATTACH` is the association.  There is no `/proc/<pid>`
namespace and no procfs.

## The question

A `/proc` namespace with `/proc/<pid>/mem` looks like the natural way to
expose process memory and replace `ptrace(2)` with ioctls.  The first
question is not what the driver does; it is what `/proc` is.

In this kernel a "driver" is a character or block device reached through
`ciosw[]` or `biosw[]`.  A path such as `/proc/123/mem` is a filesystem
namespace, and the VFS has no way to synthesize it:

- `iname()` resolves each component through `dlook()`, which reads real
  directory blocks from a mounted filesystem (`sys/name.c`).
- there are no symlinks (`cmd/ln` says so);
- `mount()` accepts only a block device with a superblock
  (`sys/mount.c`);
- a directory entry must already exist before `open()` can resolve it.

So `/proc/<pid>` cannot be produced by a char driver alone.  Either the
entry exists as a real node, or the VFS grows a pseudo-filesystem / namei
hook.  That is a larger change than the driver.

## What the device numbers allow

`struct stat` keeps a 16-bit device number: one byte of major and one of
minor (`include/sys/stat.h`, `include/sys/con.h`).  `NPROC` is 20, so a
proc-table index fits in the minor with room to spare.  A PID does not:
`newpid()` counts to 30000 (`sys/fork.c`).  That is why the earlier idea
of using the proc-table index as the minor is the right one for a
device-number encoding.

But the index names a **slot**, not a process.  A slot is reused after a
process exits.  A device node with minor 7 can mean "slot 7", but an open
descriptor to it must not silently start reading whichever process next
occupies slot 7.  The open file needs its own target identity and
lifetime, which is what a handle table gives it.

## Recommended shape: `/dev/proc` process handles

Use a single character device, not a directory tree:

```
fd = open("/dev/proc", O_RDWR);
ioctl(fd, PIOCATTACH, &pid);    /* bind this handle to the process */
lseek(fd, addr, 0);
read(fd, buf, n);               /* target memory */
ioctl(fd, PIOCGETREGS, &regs);
ioctl(fd, PIOCSTEP, 0);
ioctl(fd, PIOCDETACH, 0);
close(fd);
```

The node has one minor (say 0).  `procopen()` allocates a handle from a
small table in the driver page and sets `u.fdev = (PROC_MAJOR << 8) | handle`;
`iopen()` copies that into `struct file.f_dev`, exactly as net's clone
open does (`sys/net.c`, `netopen`).  Every later read, write and ioctl
arrives with the handle in the minor, not the node's minor.

Why a handle rather than minor = slot directly:

- `f_dev` must identify the open target, not just the slot.  An fd can
  outlive the process in that slot, or be passed through `fork`/`dup`.
- A handle can carry the target pid, owner slot and attach state
  without changing `struct file`.
- Closing is unambiguous: `cclose()` receives the handle and frees it.
- The handle table is the same pattern already used for `jctl[]` and the
  network sockets.

A handle table of 32 entries is used: `NFILE` is 60, so 32 is more than
a debugger needs, and the table lives in the driver page rather than in
resident bss.  The per-process trace state is in `struct proc`
(`trace`, `tracer`, `tracemask`); there is no slot-indexed side array.

## Where the code lives

The trace state and the hooks `trap()`, `fork()` and `exit()` call stay
in the resident kernel (`sys/ptrace_core.c`), because those callers
cannot reach a module without an `ovlcmap`/`ovlcall` detour.  The cdev
itself is `proc.mod` (`sys/proc.c` and `sys/prochdr.c`), so its handle
table and the memory-copy work cost no resident bytes.  Its ioctl
handler reaches the request handlers in the separate ptrace service
module through the resident `ptrace_call()` wrapper.

The cdev module is linked at `OVLBASE` with char major `PROC_MAJOR`.
`ciosw[]` points at the ordinary `ovlc` trampolines; `ovlplace()`
registers the module's `cvec` at boot, exactly as for any other driver.

## Memory access

The target's user address space is the first sixteen entries of
`struct proc.mem[17]`; entry 16 is the u page.  For a byte offset
`0..0xffff`, the page is `off >> 12` and the segment is
`p->mem[page].seg`:

- `per == NONE` means the address is not mapped: fail rather than invent
  bytes.
- `per == FULL` or `GROW` is readable.  A GROW page may share the grow
  segment; that is still the process's memory and is addressable through
  `IY` in the target's own task.
- entry 16, the u page, is not part of the user 64K and should not be
  exposed by `/proc`; `ptrace` already has `PT_READ_U`/`PT_WRITE_U` for
  it.

A clean copy path is the fake-buffer-header idiom already used by
`exec.c`:

```c
static struct buf procmem;

procmem.xmem = segment;
procmem.data = (UINT8 *) BUFWIN;
b = bhold(&procmem);
iomove(READ, b + (off & 0xfff), chunk);   /* or WRITE */
brel();
```

`bhold()` maps the target segment at `BUFWIN` (0xe000); `iomove()` copies
to or from the caller's buffer through the scratch window (0xc000).
Those are different windows, so the two do not collide.  The transfer is
one page at a time, and no sleep can occur while the buffer is held.

The existing ptrace `xfer()` follows the same page loop with `swin()`.
It is used for kernel-side words; a `/proc` read/write wants the caller's
buffer, so `bhold()` plus `iomove()` is the cleaner shape.

## Target state and lifetime

`ptrace` requires an attached, stopped target for reads, writes and
registers.  A `/proc` interface can keep that rule:

- `PIOCATTACH`: `procptr(pid)`, not self, same uid or super, `ALIVE`,
  `LOADED`, `task != 0`, not already traced; stop the target with the
  existing `stop()` path.
- `PIOCDETACH`: the existing detach path; clear the handle.
- `PIOCSTEP` / `PIOCCONT`: the existing `run_traced()` wait; block until
  the next stop or exit.
- `PIOCGETREGS` / `PIOCSETREGS`: the existing `getregs`/`setregs`.
- `PIOCCONT`/`PIOCSTEP` need no `pid` argument; the handle names it.
- `read`/`write`: only while the handle is attached and the target is
  stopped, unless a separate read-only bind command is added.

If a read-only inspection mode is wanted without stopping the target:

- `PIOCBIND` takes a pid and checks the same uid/root and `LOADED`
  without setting `TRACED` or stopping;
- `read`/`write` memory use the handle, but writes are refused unless the
  target is stopped or the caller is superuser;
- `PIOCATTACH` remains the stop-and-trace operation.

The distinction matters because a process can be `LOADED` with no
`task` slot (it was evicted but not swapped), and a target can be
`SWAPPED` with `mem[].seg == 0`.  Read-only memory access needs
`LOADED`; attach needs a live task as well.

A handle stores the pid and slot it was bound to and checks both on
every operation, along with `ALIVE`, `LOADED` and `TRACE`, so a slot
reused after a process exits cannot be read by an old fd.  PID reuse
after 30000 is covered by the same check.

## Security

`ptrace` already has the policy:

```c
if (p->uid != u.u_uid && !super())
        u.error = EPERM;
```

`/proc` should use the same check and also refuse self-attach for the
trace operations.  It should not repeat `/dev/mem`'s current model: the
build's `mknod` gives device nodes mode 0666 (`src/tools/mnix.c`), so
`/dev/mem` is readable by anyone.  `/dev/proc` must enforce the check in
the driver even if the node is 0666, or the node should be created 0600
for root-only use.

Writes need their own decision.  The safe starting point is:

- read memory: same uid or root, target `LOADED`;
- write memory: same uid or root, target attached and stopped (or
  superuser);
- registers: attached and stopped only.

Exposing the target's u page or kernel memory is out of scope.

## Turning ptrace into ioctls

The operation set maps directly:

| old ptrace | new |
|---|---|
| `PT_ATTACH` | `PIOCATTACH` with `&pid` |
| `PT_DETACH`, `PT_CONTINUE`, `PT_STEP`, `PT_KILL` | `PIOCDETACH`, `PIOCCONT`, `PIOCSTEP`, `PIOCKILL` |
| `PT_READ_I`, `PT_READ_D` | `lseek` + `read` on the handle |
| `PT_WRITE_I`, `PT_WRITE_D` | `lseek` + `write` on the handle |
| `PT_GETREGS`, `PT_SETREGS` | `PIOCGETREGS`, `PIOCSETREGS` with `struct regs` |
| `PT_READ_U`, `PT_WRITE_U` | `PIOCREADU`, `PIOCWRITEU`, or drop if no caller needs them |
| `PT_TRACE_ME` | the same attach, or a parent-only convenience |

## Stopping at exec

`PIOCEXEC` sets `TRACEEXEC` on an attached target.  When that target
next calls `exec`, `exec.c` stops it after the new image is
installed and before the syscall returns to crt0:

```c
if ((u.p->mode & TRACE) && (u.p->trace & TRACEEXEC)) {
        u.p->trace &= ~TRACEEXEC;
        ptrace_stop(u.p, SIGTRAP);
}
```

`ptrace_stop()` clears `AWAKE` and sets `resched`, so `trap()` goes
through `next()` rather than back to the new user image.  The tracer
gets the stop with `u.pc` already at `hdr.textoff`, the new image's
entry, before crt0 calls `main`.

`debug program args` uses this.  The child blocks on a pipe until the
parent has attached, then the parent sets `PIOCEXEC`, releases the
pipe, and waits for `PIOCCONT` to return at the entry stop.  The
program file is the default symbol file, so the listing is ready at
the first prompt.

## Tracing system calls

`PIOCSYSCALL` sets or clears `TRACESYS`.  With it set, `trap()` stops
an attached process at the entry of each system call, before the call
runs.  The stop is the existing `ptrace_halt` path, so the target is
held exactly as a breakpoint holds it.  The tracer reads the call
number and arguments from the target's image and registers itself.
`PIOCSYSSTOP` says whether the current stop is such an entry
(`PSYS_ENTRY`) or something else (`PSYS_NONE`).

`trap()` decides what a HALT is by its saved pc, not by the stack.
`SYS n` is a one-byte RST 1 at X: it pushes X+1 and jumps to 0x0008,
where every image has a HALT.  The firmware saves pc one past that
HALT, at 9; that is the system entry.  A HALT at any other address
saves a different pc and is a breakpoint for a traced process.  Only
after the pc test does `r_system()` pop the pushed address and decode
the descriptor.  This is the rule a tracing program must follow too:
the word on the stack is a descriptor only when the kernel has called
the stop an entry.

`PIOCFORK` sets `TRACEFORK`: a fork child is held at birth instead of
being left to run, so the tracer can bind a handle to it before it
inherits and executes anything.  `PIOCRUN` continues one tracee
without waiting, and `PIOCWAIT` waits for any process the tracer owns,
answering its pid and its stop reason.  Together they give `-f` one
event stream for a whole tree.  A held child has no hardware task yet;
`PT_ATTACH` accepts it, and the first `PIOCRUN` gives it one.
Detaching the parent releases any child held for it that was never
attached.  `fork` is also the one call whose return address is three
bytes past the descriptor, because the child takes the stub's jump
and the parent skips it; the tracer accounts for that when it plants
the result breakpoint.

`upm` reaches the same decoder by a different road.  CP/M owns page
zero, so its stubs CALL a HALT in upm's own image and put the call
number after the CALL.  An untraced upm works because every HALT is
taken as a call; a traced upm's HALT has a pc other than 9, so the
kernel calls it a breakpoint, not an entry.  The usersim model makes
the same choice.  See `Intro.2` for the full statement.

That rule makes the trace depend on address 8 being the vector.  It
also means a traced upm cannot be debugged through its system calls:
continuing from the classification stop does not run the call.  Both
`Intro.2` and `strace(1)` say so.  A second registered vector per
process would remove the limitation without a stack guess, but is not
implemented.

`cmd/strace` uses the entry stop for the call and arms a HALT
breakpoint at the instruction after the descriptor for the return
value.  It decodes the call and arguments itself; the kernel only
stops and moves memory.  A call that does not return (exec, exit) has
no breakpoint to hit, so its result is shown as unknown.  With `-f`
it attaches each held child, puts back the breakpoint byte the child
inherited, and prefixes every report with its pid.  `-o` sends the
trace to a file, `-v` decodes stat, times, wait status and exec
vectors, and `-n` shows read/write buffers.

The per-process trace state is in `struct proc` (`trace`, `tracer`,
`tracemask`, `tracestop`); a handle stores the target slot and owner
slot, and the trace functions work from the proc entry itself.
`cmd/debug/debug.c` opens one `/dev/proc` handle, attaches, then uses
read/write and the `PIOC*` requests.

The old `ptrace()` syscall is gone.  Syscall 26 is `unimp`, `ptrace.s`
has been removed from libunix, and `sys/ptrace.h` is an ioctl/request
header rather than a syscall interface.

## Rejected: the `/proc/<pid>` namespace

A real procfs would need synthetic inodes, dynamic directory lookup and
readdir, and mount/root plumbing: VFS work well beyond a driver, and too
much resident code and state for this kernel.  The cheaper substitutes
are not good enough either:

- static `/dev/proc/<slot>` nodes expose a proc-table slot, not a pid;
- a namei special case for `/proc/<digits>` is brittle, because `stat`,
  `unlink`, `creat`, `link` and `rename` would see a namespace that does
  not really exist.

So the path namespace is not part of this design.  `/dev/proc` is a
single character device; the association with a process is the attach
operation on an open handle, not a path component.

## Decision

The interface is:

- one character major (`PROC_MAJOR`, 7) and one node, `/dev/proc`;
- `open()` allocates a handle and sets the file's device to that handle
  (the clone-open pattern already used by `sys/net.c`);
- `PIOCATTACH` with a pid binds the handle to that process;
- `lseek`/`read`/`write` move process memory through the handle;
- `PIOCGETREGS`, `PIOCSETREGS`, `PIOCSTEP`, `PIOCCONT`, `PIOCDETACH`,
  `PIOCKILL` and `PIOCEXEC` live in the ioctl hook;
- `close()` detaches and frees the handle;
- the handle table is in the cdev module page, beside no resident state;
  the trace hooks in `trap.c`, `fork.c` and `exit.c` remain resident;
- the old `ptrace` syscall is removed; `/dev/proc` is the only
  interface.

This keeps the target identity in the open file, survives proc-table slot
reuse, and adds no resident code beyond the trace hooks that were already
there.

## Implementation

1. `include/sys/ptrace.h`: `PROC_MAJOR` and the `PIOC*` commands.
2. `sys/proc.c`, `sys/prochdr.c`: the cdev module, its 32-entry handle
   table, memory copy and ioctl dispatcher.
3. `sys/ptrace_core.c`: the resident `ptrace_call()` wrapper now carries the
   request, pid and address so a cdev call needs no direct `arg[]` use.
4. `sys/consts.c`: the `ovlc` row for major 7.
5. `sys/GNUmakefile`: `proc` in `MODS`, `proc.c`/`prochdr.c` in `CSRCS`.
6. `dev/devlist`: the `/dev/proc` node.
7. Probes still wanted: attach/read/write/regs/step/detach; target exit
   and slot reuse; permission denial; `NONE` page; page-crossing copy;
   read-only target; swapped target.

## Testing under usersim

`usersim` represents a special file as a symlink whose target is the
literal text `cdev(maj,min)` or `bdev(maj,min)`.  `devnum()` in
`src/lib/util.c` decodes it with

```c
sscanf(s, "%cdev(%d,%d)", dtp, majorp, minorp)
```

which is read as `%c` followed by the literal `dev(` and two integers -
not as a custom conversion.  The target has no other authority: the
simulator trusts the symlink text and records `dt`, major and minor.

For a char node there is a useful consequence.  If the symlink target
also resolves to a real host file, `usersim` opens that host file and
then records the node as `'c'`, major/minor.  Reads and writes use the
host descriptor, so a host file or FIFO can stand behind any cdev
number.  For example:

```
/dev/proc -> cdev(7,0)
/dev/cdev(7,0)          a regular host file (or a FIFO)
```

then `open("/dev/proc")` succeeds and `read`/`write` move the host
file's bytes.  This is a simulator-only hijack, not the kernel's device.

It is useful for exercising userland open/read/write framing, but it
cannot test `proc.mod`:

- the cdev module is not executed; the host descriptor is;
- on the generic host-file path, `ioctl` is not passed through.  `usersim`
  implements only `TIOCGETA`, `TIOCSETA` and `CDBCMD` there; the `PIOC*`
  requests would be `ENOTTY`;
- the host file has no process table, target memory or trace state.

`usersim` now carries a major-7 model beside `memdev`/`netdev`.  It
uses the process table's guest-pid-to-host-pid registry and the host's
`process_vm_readv`/`process_vm_writev` to reach the target's `memory`
array and `z80` instance.  A step sets a shared flag; the target stops
itself with `SIGSTOP` after the next instruction, and detach/continue
resumes it with `SIGCONT`.  A fork-based probe has run through attach,
read, write, `PIOCGETREGS`, detach and close under usersim (`PASS`).

`cmd/debug` has been moved onto `/dev/proc`.  A wrapper that forks a
target and then execs the debugger was driven through `d`, `l`, `r`,
`t 2` and `c`; the dump, disassembly, register display, two single steps
and continue all produced the expected output.  The usersim ptrace
syscall model is gone; only the `/dev/proc` model remains.

That is still a simulator model: it tests the userland cdev protocol
and the shape of the kernel interface, not `sys/proc.c` itself.  To
exercise the real cdev, use `hwsim/d1` (the hardware-level simulator
that boots the kernel) or a real machine.

## Result

The handle device is the interface: attach is the association, the fd is
the process, and memory and registers are operations on that fd.  A path
namespace can be built on top of the same handle operations later, but
it is not part of this implementation.

## References

- `sys/name.c` — path resolution; no synthetic entries.
- `sys/mount.c` — block-device-only mounts.
- `include/sys/stat.h`, `include/sys/con.h` — major/minor bytes.
- `include/sys/proc.h` — `mem[17]`, `task`, `pid`, `uid`, mode bits.
- `include/sys/ptrace.h` — `PROC_MAJOR`, `PIOC*`, `struct regs`.
- `sys/proc.c`, `sys/prochdr.c` — the `/dev/proc` cdev module.
- `sys/ptrace_core.c` — resident trace state and the `ptrace_call()` wrapper.
- `sys/ptrace.c` — attach, stop, run, registers, `xfer`.
- `sys/malloc.c` — `mfree`, `taskload`, `newmap`.
- `sys/open.c`, `sys/cio.c`, `sys/rdwri.c` — clone `u.fdev`, device
  dispatch and `u.offset`/`u.count`.
- `sys/net.c` — clone-open example that changes `u.fdev`.
- `sys/uio.c` — `bhold`/`brel`, `swin`/`srel`.
- `sys/exec.c` — fake buffer header for mapping a segment in `BUFWIN`.
- `cmd/debug/debug.c` — current `/dev/proc` client.
