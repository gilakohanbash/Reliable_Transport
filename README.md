# TCP-over-UDP File Transfer Protocol (CSCI 353)

This project implements a custom reliable data transfer protocol over UDP to simulate the behavior of TCP. It provides reliable file transfer by handling packet loss, ordering, acknowledgments, retransmissions, and sliding window logic.

> Developed by Gila Kohanbash and Nona Nersisyan for *CSCI 353: Introduction to Computer Networks* at the **University of Southern California**.

---

## Features

- **UDP-based Reliable Transport** — Built a TCP-like protocol on top of UDP from scratch.
- **Sliding Window Protocol** — Configurable window size for flow control.
- **Packet Loss Handling** — Simulates unreliable networks and supports retransmissions.
- **ACK and Timeout Mechanism** — Implements timeout-based retransmissions with ACK/NACK logic.
- **Logging & Metrics** — Tracks packet statistics, timeouts, and throughput.

---



