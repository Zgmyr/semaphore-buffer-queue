## Producer-Consumer Synchronization with Shared Memory and Semaphores
**Author:** Zachary Gmyr<br>
**Date:** 02-26-2026

---

## Project Motivation

I built this project while taking Operating Systems at the University of Missouri-St. Louis to practice process synchronization and interprocess communications (IPC) on Linux. This project expands on a [previous project](https://github.com/Zgmyr/systemv-buffer-queue) where I used a similar buffer queue system in a producer-consumer relationship, though the implementation here uses:
- **System V shared memory** to share a Buffer structure
- **POSIX semaphores** for synchronization and controlled buffer access between the producer & consumer processes
- **Forking** processes that execute for a given duration and are issued blocking waits using these semaphores
- **Signal handling** for controlling duration of producer/consumer processes as well as early termination (**Ctrl+C**)

> **NOTE:** This was an independent project for practice (not assigned coursework), developed and tested entirely in a Linux command-line environment using an SSH connection to a university server.

---

## Project Description

This program simulates a producer-consumer relationship by spawning two child processes: (1) a **producer** process that generates random values (`0..99`) and inserts them into a shared circular buffer, and (2) a **consumer** process that concurrently removes items from the buffer and stores them in a history log. The **parent** process manages shared memory and displays final contents of the buffer's queue/history after both children terminate.

Synchronization primitives are used to prevent race conditions between the producer & consumer processes, and the program is designed to avoid deadlock and resource leakage.
- `mutex` (binary semaphore) → mutually exclusive access to buffer queue
- `empty`/`full` (counting semaphores) → blocking-wait/signaling conditions based on number of available resources — full or empty slots in the queue
- `shmdt()`/`shmctl(IPC_RMID`) → shared memory is cleaned up even upon early termination (`SIGINT` Ctrl+C)

The parent waits for a configurable duration (see options) before the child processes terminate and results are shown. The producer stops after the set duration, and the consumer stops after the same duration OR if the buffer history is full. Alternatively, a 'Ctrl+C' (`SIGINT`) handler is set for the parent to stop early by terminating both child processes and skip to the results.

---
## Design and Implementation

The producer and consumer child processes communicate through a shared memory structure (`Buffer`) containing:
| Component | Description |
|-----------|-------------|
| `mutex` | Binary semaphore enforcing mutually exclusive buffer access |
| `empty` | Counting semaphore tracking empty buffer slots |
| `full` | Counting semaphore tracking filled buffer slots |
| `queue` | Circular buffer storing produced items |
| `in` | Index of next insertion |
| `out` | Index of next removal |
| `history` | Log of consumed items |
| `hisIndex` | Number of consumed items |

> **NOTE:** The producer inserts at `in` and advances it modulo the buffer size, while the consumer removes from `out` and advances it modulo the buffer size. Circular buffer logic is implemented through `put()` and `remove()` queue operations (CRITICAL SECTIONS).

<br>

**Producer Logic:** implemented in `producer()` loop by the producer process
1. generate random value (`0..99`)
2. wait on `empty`
3. wait on `mutex`
4. `put()` item into buffer `queue` (CRITICAL SECTION)
5. signal `mutex`
6. signal `full`

**Consumer Logic:** implemented in `consumer()` loop by the consumer process
1. wait on `full`
2. wait on `mutex`
3. `remove()` item from buffer `queue` (CRITICAL SECTION)
4. signal `mutex`
5. signal `empty`
6. store item in buffer `history`

---
## Configurable Options

Simulation behavior can be adjusted by modifying macros in the source file:

```
#define BUF_SIZE 10
#define CONSUME_LIMIT 2000
#define DURATION 30
#define SLOW_MODE false
```

| Option | Description |
|-------|----------|
| `BUF_SIZE` | Circular buffer size |
| `CONSUME_LIMIT` | Maximum history size |
| `DURATION` | Runtime (sec) of producer/consumer processes (before being issued `SIGALRM`) |
| `SLOW_MODE` | `true` adds delays (1 sec produce & 2 sec consume) to simulate production and consumption; `false` (normal) sets maximum throughput & buffer history may fill quickly |

> **NOTE:** Set `SLOW_MODE` to `true` to make terminal output easier to follow. Default is `false` which may block the producer if the consumer stops due to buffer history reaching capacity.

---

## Compilation

The provided `makefile` can be used to build the project:

```Bash
make
```

To clean compiled objects and executables:

```Bash
make clean
```

---
## Usage

Run:
```Bash
./buffer
```

Example Output:
```
Parent PID=12345: launched producer child PID=12346

Parent PID=12345: launched consumer child PID=12347

Producer PID=12346: ADD >> 42 >> queue

Consumer PID=12347: REMOVE << 42 << queue
```

After Execution:
```
Parent PID=12345: both producer + consumer children have terminated

Remaining Buffer queue contents:
[0] = 96
[1] = 40
...
```

---
## Additional Notes
- Designed for **POSIX** / **UNIX**-like operating systems (Linux recommended)
- Producer and consumer processes terminate safely after timed interval or user interrupt
- The program cleans up shared memory on termination using `shmdt()` and `shmctl(IPC_RMID)` to prevent orphaned segments
- Global child PID values are used so the parent can properly terminate children on interrupt
- Includes safeguards to detect unexpected returns from producer/consumer loops
