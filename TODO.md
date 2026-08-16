# POSIX IPC Local Job Scheduler — Roadmap

## Completed in v2.0.0

- [x] Replace file-transfer protocol with job submission and dispatch
- [x] Add scheduler daemon (`jobd`) and command-line client (`jobctl`)
- [x] Add configurable worker pool using `fork`
- [x] Store job IDs, states, progress, results, and worker PID in shared memory
- [x] Protect shared state with a process-shared POSIX semaphore
- [x] Add private client reply queues for synchronous submission confirmation
- [x] Implement hash, word-count, and progress-reporting sleep jobs
- [x] Document the architecture and IPC resources

## Future improvements

- [ ] Priority queues and fair scheduling
- [ ] Job cancellation and timeout handling
- [ ] Worker health checks and automatic worker restart
- [ ] Persistent job history and restart recovery
- [ ] Retry policies with backoff
- [ ] Event stream for live status updates
- [ ] Unit and integration tests on Linux CI
