# Beacon

![C++17](https://img.shields.io/badge/C%2B%2B-17-blue?logo=c%2B%2B)
![POSIX](https://img.shields.io/badge/POSIX-Sockets-orange)
![Zero Dependencies](https://img.shields.io/badge/Dependencies-None-green)
![Security](https://img.shields.io/badge/Security-AES--256--GCM-red)
![License](https://img.shields.io/badge/License-MIT-yellow)

A zero-dependency, multi-threaded LAN chat server built from scratch in C++17 using raw POSIX sockets. Beacon features dynamic room isolation, strict HTTP security policies, and client-side End-to-End Encryption (E2EE), ensuring the backend operates on a Zero-Knowledge basis.

---

## Features

### Backend (C++17)

- **Raw Socket Programming:** Built entirely without external frameworks (no Boost, no Asio). Custom HTTP/1.1 request parsing and response generation.
- **Multi-threaded Concurrency:** Handles multiple simultaneous clients using `std::thread`, protected by `std::mutex` and `std::atomic` to prevent data races.
- **Dynamic Room Routing:** Automatically creates and isolates chat rooms based on URL parameters (e.g., `chat_ROOM123.txt`).
- **Automated Garbage Collection:** Automatically deletes inactive room files older than 24 hours to prevent disk exhaustion.

### Security & Privacy

- **End-to-End Encryption (E2EE):** Utilizes the browser's native **Web Crypto API** (AES-256-GCM). Messages are encrypted locally before being sent. The C++ server only ever stores and serves unreadable ciphertext.
- **Strict Content Security Policy (CSP):** Enforces `default-src 'self'` and removes all inline scripts/styles to prevent Cross-Site Scripting (XSS).
- **IP Rate Limiting:** Implements a sliding-window algorithm to limit POST requests (max 5 per 10 seconds per IP), mitigating spam and basic DoS attacks.
- **Path Traversal Protection:** Strict alphanumeric validation on room codes prevents directory traversal attacks (e.g., `../../etc/passwd`).

### Frontend

- **Zero-Framework UI:** Clean, responsive interface built with vanilla HTML, CSS, and JavaScript.
- **Popup Room Architecture:** Users enter a name and room code via a modal, which spawns an isolated chat window.

---

## Architecture

```text
[Client Browser] 
      │
      │ (1. Derives AES Key from Room Code)
      │ (2. Encrypts Message Locally)
      ▼
[Beacon C++ Server] 
      │ (Receives Base64 Ciphertext)
      │ (Validates IP Rate Limit & Room Code)
      │ (Appends to chat_<ROOM>.txt)
      ▼
[File System] (Stores only encrypted gibberish)
```

---

## Getting Started

### Prerequisites

- A C++17 compatible compiler (GCC, Clang).
- Linux, macOS, or Windows Subsystem for Linux (WSL).

### Building and Running

- Clone the repository:
  
```bash
   git clone https://github.com/boaz205-lab/beacon.git
   cd beacon
```

- Compile and run:

```bash
   make run
```

- The server will start listening on http://localhost:8080

## Usage on a LAN

Because Beacon binds to `INADDR_ANY`, it is accessible to any device on your local network.

1. Find your local IP address (e.g., 192.168.1.15).
2. Open a browser on your phone or another computer and navigate to `http://192.168.1.15`
3. Enter a Name and a Room Code to join the chat

---

## Security Deep Dive

### Zero-Knowledge Backend

- Unlike traditional chat apps where the server holds the plaintext messages, Beacon is designed so the server cannot read the chat.
- When a user joins a room, the frontend derives an AES-256-GCM key using PBKDF2, with the Room Code acting as the password.
- Messages are encrypted in the browser and sent as Base64 strings.
- If an attacker gains access to the server's file system, they will only find encrypted payloads.

### Hardened HTTP Headers

- Every response from Beacon includes strict security headers:

```HTTP
    X-Content-Type-Options: nosniff
    X-Frame-Options: DENY
    Content-Security-Policy: default-src 'self'; script-src 'self'; img-src 'self' data:;
```

---

## Tech Stack

- Backend: C++17, POSIX Sockets, Multithreading
- Frontend: HTML5, CSS3, Vanilla JavaScript, Web Crypto API
- Security: AES-256-GCM, PBKDF2, CSP, Sliding Window Rate Limiting
