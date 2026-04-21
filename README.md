# Linux UART Interface using termios

A C program that initializes and configures a UART interface on Linux using the `termios` API. Supports bidirectional communication - transmit and receive simultaneously using `select()`.

Built for the RISC-V ACT Framework Enablement and M-Mode Firmware Validation Coding Challenge.

![UART Demo](assets/demo.gif)

## Project Structure

```
.
├── uart.c        # Main program
└── README.md
```

## Build

```bash
gcc -o uart uart.c
```

## Running

```bash
./uart <device>
```

Example with a real hardware port:
```bash
./uart /dev/ttyUSB0
```

On startup the program:
1. Configures the port (9600 baud, 8N1, no hardware flow control)
2. Transmits `UART init OK\r\n` over the wire
3. Enters the I/O loop so anything you type is sent over UART, anything received is printed to stdout

## Testing Without Hardware

Use `socat` to create a pair of virtual serial ports linked to each other:

```bash
socat -d -d pty,raw,echo=0 pty,raw,echo=0
```

`socat` will print two device paths, e.g. `/dev/pts/3` and `/dev/pts/4`. Open two terminals and run the program on each end:

```bash
# Terminal 2
./uart /dev/pts/3

# Terminal 3
./uart /dev/pts/4
```

Anything typed in Terminal 2 appears as `[RECEIVED]` in Terminal 3 and vice versa.

<details>
<summary>Sample output (click to expand)</summary>

```
# Terminal 2
[info] UART open on /dev/pts/3. Type to send, Ctrl+C to quit.
hello from terminal 3
[RECEIVED] hello from terminal 3

# Terminal 3
[info] UART open on /dev/pts/4. Type to send, Ctrl+C to quit.
[RECEIVED] UART init OK
hello from terminal 3
[RECEIVED] UART init OK
```
</details>

## UART Configuration

| Parameter | Value |
|---|---|
| Baud rate | 9600 |
| Data bits | 8 |
| Parity | None |
| Stop bits | 1 |
| Flow control | None |

## Design Decisions

**`cfmakeraw` as the baseline.** Rather than manually clearing every processing flag, `cfmakeraw` wipes `c_iflag`, `c_oflag`, and `c_lflag` to a known clean state. Only the flags it doesn't touch ( `CLOCAL`, `CREAD`, `CSTOPB`, `CRTSCTS` ) are set explicitly on top. This avoids silently inheriting whatever the port's previous user left behind.

**`select()` over both UART and stdin.** The main loop (`uart.c`) watches two file descriptors simultaneously, the UART fd for incoming bytes and `STDIN_FILENO` for user input. This avoids two threads and keeps the program single-threaded and straightforward. A 60-second timeout is passed to `select()` as a dead-man guard against the loop blocking forever if the device goes silent.

**Partial write loop in `uart_send`.** `write()` on a serial port is not guaranteed to write all requested bytes in one call, the kernel transmit buffer can fill up mid-write. `uart_send` loops until all bytes are flushed, advancing the buffer pointer and remaining length on each iteration. Without this, dropped bytes would be silently lost with no error.

**`O_NOCTTY` on open.** Prevents the UART fd from becoming the controlling terminal of the process. Without this, signals like `SIGINT` from the remote side could kill the program unexpectedly.

**Runtime device path.** The device is passed as a command-line argument rather than hardcoded, so the same binary works on `/dev/ttyS0`, `/dev/ttyUSB0`, or a `socat` virtual pty without recompilation.
