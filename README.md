# POSIX IPC Local Job Scheduler

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)
![Version](https://img.shields.io/badge/version-2.0.0-blue.svg)

A local job scheduler written in C. Instead of a one-off sender/receiver file-transfer exercise, this project accepts named jobs, dispatches them to a worker pool, tracks their lifecycle in shared memory, and exposes a small command-line interface for submitting and monitoring work.

## Project Overview

`jobd` is a long-running scheduler daemon. It assigns a durable-in-memory job ID, records state transitions, and sends work to one of several worker processes. `jobctl` is an independent client that can submit jobs and inspect their status. The project uses POSIX message queues for submission and dispatch, shared memory for the job table, and a process-shared semaphore to protect shared state.

## Features

- Configurable worker pool (1–16 worker processes)
- Job IDs and lifecycle states: queued, running, succeeded, and failed
- Concurrent clients with private reply queues for submission acknowledgements
- Shared job table with progress, worker PID, timestamps, arguments, and results
- Automatic replacement of completed jobs after one hour when capacity is needed
- Graceful daemon shutdown and cleanup of IPC resources
- Three useful built-in job types:
  - `hash <file>`: calculate a streaming CRC32 and byte count
  - `wordcount <file>`: calculate lines, words, and bytes
  - `sleep <seconds>`: a visible long-running job that reports progress

## Requirements

- Linux or another POSIX platform with POSIX message queues and shared memory
- GCC or another C11-compatible compiler
- `librt` (usually included with modern glibc)

## Build

```bash
make
```

This creates:

- `jobd` — scheduler daemon and worker pool
- `jobctl` — command-line client

## Quick start

In the first terminal, start the scheduler with four workers:

```bash
./jobd --workers 4
```

In another terminal, submit jobs:

```bash
./jobctl submit hash README.md
./jobctl submit wordcount README.md
./jobctl submit sleep 10
```

Each submission returns a job ID. Inspect a job or the whole scheduler table:

```bash
./jobctl status 1
./jobctl list
```

Example output:

```text
ID     TYPE       STATUS      PROGRESS WORKER  RESULT / ARGUMENT
1      hash       succeeded   100%      4123    CRC32=0x0D4F7A30 (2714 bytes)
2      sleep      running      40%      4124    10
```

## Commands

```text
jobd [-w workers] [-v] [--help] [--version]

jobctl submit hash <file>
jobctl submit wordcount <file>
jobctl submit sleep <seconds>
jobctl status <job-id>
jobctl list
```

`sleep` accepts an integer from 1 through 300. Hash and word-count jobs report errors as failed jobs if a file cannot be opened or read.

## Architecture

```text
jobctl clients
     │ submission + private reply queue
     ▼
 jobd scheduler ─────► work queue ─────► worker processes
     │                                      │
     └──── shared-memory job table ◄────────┘
                 (process-shared semaphore)
```

| Resource | POSIX primitive | Name | Purpose |
| --- | --- | --- | --- |
| Submission queue | Message queue | `/posix_job_requests` | Clients submit jobs to `jobd` |
| Work queue | Message queue | `/posix_job_work` | Scheduler dispatches assigned jobs |
| Job table | Shared memory | `/posix_job_state` | Status, progress, results, and IDs |
| Lock | Process-shared semaphore | within job table | Keeps shared updates consistent |
| Reply queues | Message queues | `/posix_job_reply_<pid>` | Submission acknowledgement per client |

## Design notes and next steps

The scheduler deliberately runs a bounded set of predefined task types rather than executing arbitrary shell commands. This keeps the project safe and makes execution behavior predictable. Strong next extensions would be job priorities, cancellation, persistent history, job timeouts, retry policies, an event-log queue, and worker-health monitoring/restart.

## Cleanup

Press `Ctrl+C` in `jobd`. The daemon closes and unlinks the queues and shared-memory object it owns. If a process is killed with `SIGKILL`, restart `jobd`; it removes stale objects before creating a fresh scheduler instance.

## License

Provided under the [MIT License](LICENSE).
