# Reliable Data Transport over UDP

This project implements a simplified reliable transport protocol on top of UDP.
The goal is to preserve ordered delivery and acknowledgment behavior even though UDP itself
does not provide reliability, ordering, or connection management.

## Description of Work

We built a transport layer that adds TCP-like control semantics over UDP datagrams.
The implementation includes:

- a lightweight handshake flow using `SYN` and `ACK` flags
- sender and receiver sequence/acknowledgment tracking (`seq`, `ack`)
- payload transfer between two processes (`client` and `server`)
- duplicate ACK detection and retransmission signaling
- host/network byte-order conversion for protocol header correctness

At runtime, both endpoints execute a shared nonblocking event loop in `transport.c` that:

1. receives packets from the socket
2. updates transport state based on packet headers
3. generates outbound data/control packets when input is available
4. emits pure ACK packets when acknowledgment must be sent without payload

## Architecture Overview

- `client.c`: initializes UDP socket and connects to the server address/port
- `server.c`: binds a UDP socket, discovers client peer address, then starts transport loop
- `transport.c`: core protocol logic (state machine, packet processing, send/receive loop)
- `io.c`: nonblocking stdin/stdout adapter used as the application data interface
- `consts.h`: packet structure, state constants, flags, and diagnostics helpers

## Key Design Choices

1. **Single-packet receive progression**
   - We process and acknowledge only the next expected packet sequence.
   - This keeps state handling simple and reduces buffering complexity.
   - Tradeoff: lower throughput compared to larger sliding-window implementations.

2. **Shared transport loop for both client and server**
   - Both endpoints reuse the same protocol engine with different initial states.
   - This reduces code duplication and keeps behavior consistent.

3. **Explicit byte-order conversion boundary**
   - All multi-byte header fields are converted with `htons`/`ntohs` at send/receive boundaries.
   - This prevents cross-host misinterpretation of packet metadata.

## Challenges and Fixes

1. **Missing payload despite apparently valid sequence flow**
   - Symptom: packets appeared in logs but some contained no usable data.
   - Fix: tighten payload handling and ignore empty packets in data path where appropriate.

2. **Corrupted/gibberish data with reference interoperability**
   - Symptom: received bytes looked incorrect when testing against reference sender/receiver.
   - Root cause: missing network/host byte-order conversions in header processing.
   - Fix: add conversion helpers and apply them consistently before send and after receive.

3. **Incorrect ACK flag interpretation**
   - Symptom: ACK behavior did not match expected protocol semantics.
   - Fix: treat ACK flag as an incoming acknowledgment indicator rather than a generic
     "expecting acknowledgment" marker.

## Limitations

- This is a simplified educational transport implementation, not full TCP.
- Out-of-order buffering and full sliding-window optimization are intentionally limited.
- Congestion control and complete timeout-based retransmission policy are not fully developed.

## Build and Run

```bash
make
```

Run server:

```bash
./server <port>
```

Run client:

```bash
./client <hostname> <port>
```
