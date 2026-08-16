/**
 * @file receiver.c
 * @brief jobd: POSIX IPC local job scheduler daemon and worker pool.
 * @author Toan Tran
 * @version 2.0.0
 */

#include "msg.h"
#include "crc32.h"
#include "log.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <mqueue.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

/* ===================================================================
 * Daemon state
 * =================================================================== */

static volatile sig_atomic_t stopping;
static scheduler_state_t *state = NULL;
static int shm_fd = -1;
static mqd_t requests = (mqd_t)-1;
static mqd_t work_queue = (mqd_t)-1;
static pid_t worker_pids[16];
static int worker_count;
static int state_ready;

/* ===================================================================
 * Helpers
 * =================================================================== */

static void signal_handler(int signo) {
    (void)signo;
    stopping = 1;
}

static int64_t now(void) {
    return (int64_t)time(NULL);
}

static job_record_t *find_job(uint64_t id) {
    for (size_t i = 0; i < MAX_JOBS; ++i) {
        if (state->jobs[i].id == id) {
            return &state->jobs[i];
        }
    }
    return NULL;
}

static void update(uint64_t id, job_status_t status, unsigned int progress,
                   const char *result) {
    if (sem_wait(&state->mutex) == -1) {
        return;
    }

    job_record_t *job = find_job(id);
    if (job != NULL) {
        job->status = status;
        job->progress = progress;

        if (status == JOB_RUNNING) {
            job->worker_pid = getpid();
            job->started_at = now();
        }
        if (status == JOB_SUCCEEDED || status == JOB_FAILED) {
            job->finished_at = now();
        }
        if (result != NULL) {
            snprintf(job->result, sizeof(job->result), "%s", result);
        }
    }

    sem_post(&state->mutex);
}

/* ===================================================================
 * Job implementations
 * =================================================================== */

static int hash_file(const char *path, char *out, size_t size) {
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        snprintf(out, size, "cannot open: %s", strerror(errno));
        return -1;
    }

    uint8_t buffer[8192];
    size_t count;
    uint32_t crc = 0;
    unsigned long long bytes = 0;

    while ((count = fread(buffer, 1, sizeof(buffer), file)) != 0) {
        crc = crc32_update(crc, buffer, count);
        bytes += count;
    }

    if (ferror(file)) {
        snprintf(out, size, "read error: %s", strerror(errno));
        fclose(file);
        return -1;
    }

    fclose(file);
    snprintf(out, size, "CRC32=0x%08X (%llu bytes)", crc, bytes);
    return 0;
}

static int word_count(const char *path, char *out, size_t size) {
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        snprintf(out, size, "cannot open: %s", strerror(errno));
        return -1;
    }

    unsigned long long lines = 0, words = 0, bytes = 0;
    int c;
    int in_word = 0;

    while ((c = fgetc(file)) != EOF) {
        ++bytes;
        if (c == '\n') {
            ++lines;
        }
        if (isspace((unsigned char)c)) {
            in_word = 0;
        } else if (!in_word) {
            ++words;
            in_word = 1;
        }
    }

    if (ferror(file)) {
        snprintf(out, size, "read error: %s", strerror(errno));
        fclose(file);
        return -1;
    }

    fclose(file);
    snprintf(out, size, "%llu lines, %llu words, %llu bytes",
             lines, words, bytes);
    return 0;
}

static int wait_job(uint64_t id, const char *arg, char *out, size_t size) {
    char *end;
    long seconds = strtol(arg, &end, 10);

    if (*arg == '\0' || *end != '\0' || seconds < 1 || seconds > 300) {
        snprintf(out, size, "sleep must be 1-300 seconds");
        return -1;
    }

    for (long i = 0; i < seconds; ++i) {
        sleep(1);
        update(id, JOB_RUNNING, (unsigned int)((i + 1) * 100 / seconds), NULL);
    }

    snprintf(out, size, "slept for %ld seconds", seconds);
    return 0;
}

/* ===================================================================
 * Worker processes
 * =================================================================== */

static void worker(void) {
    while (!stopping) {
        job_work_item_t task;

        if (mq_receive(work_queue, (char *)&task, sizeof(task), NULL) == -1) {
            if (errno == EINTR) {
                continue;
            }
            _exit(1);
        }

        char result[MAX_RESULT];
        update(task.id, JOB_RUNNING, 0, NULL);

        int failed;
        if (task.type == JOB_HASH) {
            failed = hash_file(task.argument, result, sizeof(result));
        } else if (task.type == JOB_WORDCOUNT) {
            failed = word_count(task.argument, result, sizeof(result));
        } else {
            failed = wait_job(task.id, task.argument, result, sizeof(result));
        }

        update(task.id, failed ? JOB_FAILED : JOB_SUCCEEDED, 100, result);
    }
    _exit(0);
}

/* ===================================================================
 * Scheduler setup and cleanup
 * =================================================================== */

static void cleanup(void) {
    for (int i = 0; i < worker_count; ++i) {
        if (worker_pids[i] > 0) {
            kill(worker_pids[i], SIGTERM);
        }
    }
    for (int i = 0; i < worker_count; ++i) {
        if (worker_pids[i] > 0) {
            waitpid(worker_pids[i], NULL, 0);
        }
    }

    if (requests != (mqd_t)-1) {
        mq_close(requests);
    }
    if (work_queue != (mqd_t)-1) {
        mq_close(work_queue);
    }
    if (state != NULL && state != MAP_FAILED) {
        if (state_ready) {
            sem_destroy(&state->mutex);
        }
        munmap(state, sizeof(*state));
    }
    if (shm_fd != -1) {
        close(shm_fd);
    }

    mq_unlink(MQ_REQUEST_NAME);
    mq_unlink(MQ_WORK_NAME);
    shm_unlink(SHM_NAME);
}

static int setup(void) {
    mq_unlink(MQ_REQUEST_NAME);
    mq_unlink(MQ_WORK_NAME);
    shm_unlink(SHM_NAME);

    shm_fd = shm_open(SHM_NAME, O_CREAT | O_EXCL | O_RDWR, S_IRUSR | S_IWUSR);
    if (shm_fd == -1 || ftruncate(shm_fd, (off_t)sizeof(*state)) == -1) {
        return -1;
    }

    state = mmap(NULL, sizeof(*state), PROT_READ | PROT_WRITE, MAP_SHARED,
                 shm_fd, 0);
    if (state == MAP_FAILED) {
        return -1;
    }

    memset(state, 0, sizeof(*state));
    state->magic = SCHEDULER_MAGIC;
    state->next_job_id = 1;
    if (sem_init(&state->mutex, 1, 1) == -1) {
        return -1;
    }
    state_ready = 1;

    struct mq_attr request_attr = {
        .mq_maxmsg = MQ_MAX_MSG,
        .mq_msgsize = sizeof(job_submission_t),
    };
    struct mq_attr work_attr = {
        .mq_maxmsg = MQ_MAX_MSG,
        .mq_msgsize = sizeof(job_work_item_t),
    };

    requests = mq_open(MQ_REQUEST_NAME, O_CREAT | O_RDONLY, S_IRUSR | S_IWUSR,
                       &request_attr);
    work_queue = mq_open(MQ_WORK_NAME, O_CREAT | O_RDWR, S_IRUSR | S_IWUSR,
                         &work_attr);

    if (requests == (mqd_t)-1 || work_queue == (mqd_t)-1) {
        return -1;
    }

    return 0;
}

/* ===================================================================
 * Job submission handling
 * =================================================================== */

static void reply(const char *name, int accepted, uint64_t id,
                  const char *message) {
    mqd_t queue = mq_open(name, O_WRONLY | O_NONBLOCK);
    if (queue == (mqd_t)-1) {
        return;
    }

    job_reply_t answer = { .accepted = accepted, .job_id = id };
    snprintf(answer.message, sizeof(answer.message), "%s", message);
    mq_send(queue, (char *)&answer, sizeof(answer), 0);
    mq_close(queue);
}

static void dispatch(const job_submission_t *request) {
    if (request->type < JOB_HASH || request->type > JOB_SLEEP ||
        request->reply_queue[0] != '/') {
        return;
    }

    if (sem_wait(&state->mutex) == -1) {
        return;
    }

    job_record_t *slot = NULL;
    for (size_t i = 0; i < MAX_JOBS; ++i) {
        job_record_t *job = &state->jobs[i];
        int finished = (job->status == JOB_SUCCEEDED ||
                        job->status == JOB_FAILED);
        if (job->status == JOB_EMPTY ||
            (finished && job->finished_at < now() - 3600)) {
            slot = job;
            break;
        }
    }

    if (slot == NULL) {
        sem_post(&state->mutex);
        reply(request->reply_queue, 0, 0, "job table is full");
        return;
    }

    uint64_t id = state->next_job_id++;
    memset(slot, 0, sizeof(*slot));
    slot->id = id;
    slot->type = request->type;
    slot->status = JOB_QUEUED;
    slot->created_at = now();
    snprintf(slot->argument, sizeof(slot->argument), "%s", request->argument);
    sem_post(&state->mutex);

    job_work_item_t task = { .id = id, .type = request->type };
    snprintf(task.argument, sizeof(task.argument), "%s", request->argument);

    if (mq_send(work_queue, (char *)&task, sizeof(task), 0) == -1) {
        update(id, JOB_FAILED, 100, "worker queue unavailable");
        reply(request->reply_queue, 0, id, "worker queue unavailable");
        return;
    }

    reply(request->reply_queue, 1, id, "queued successfully");
}

static void usage(const char *prog) {
    fprintf(stderr, "Usage: %s [-w workers] [-v] [--help] [--version]\n",
            prog);
}

/* ===================================================================
 * Entry point
 * =================================================================== */

int main(int argc, char **argv) {
    int workers = 2;
    int verbose = 0;

    static const struct option options[] = {
        { "workers", required_argument, NULL, 'w' },
        { "verbose", no_argument,       NULL, 'v' },
        { "help",    no_argument,       NULL, 'h' },
        { "version", no_argument,       NULL, 'V' },
        { NULL,      0,                 NULL, 0 },
    };

    int opt;
    while ((opt = getopt_long(argc, argv, "w:vhV", options, NULL)) != -1) {
        switch (opt) {
            case 'w':
                workers = atoi(optarg);
                break;
            case 'v':
                verbose = 1;
                break;
            case 'V':
                printf("jobd v%s\n", SCHEDULER_VERSION);
                return 0;
            default:
                usage(argv[0]);
                return (opt == 'h') ? 0 : 1;
        }
    }

    if (workers < 1 || workers > 16 || optind != argc) {
        usage(argv[0]);
        return 1;
    }

    log_init(verbose ? LOG_LEVEL_DEBUG : LOG_LEVEL_INFO, NULL, false);

    if (setup() != 0) {
        log_error("Initialization failed: %s", strerror(errno));
        cleanup();
        return 1;
    }

    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);
    signal(SIGCHLD, SIG_IGN);

    worker_count = workers;
    for (int i = 0; i < workers; ++i) {
        worker_pids[i] = fork();
        if (worker_pids[i] == 0) {
            worker();
        }
        if (worker_pids[i] < 0) {
            log_error("fork: %s", strerror(errno));
            stopping = 1;
            break;
        }
    }

    log_info("jobd started with %d workers", workers);

    while (!stopping) {
        job_submission_t request;
        struct timespec deadline;

        clock_gettime(CLOCK_REALTIME, &deadline);
        deadline.tv_sec += 1;

        if (mq_timedreceive(requests, (char *)&request, sizeof(request),
                            NULL, &deadline) == -1) {
            if (errno == EINTR || errno == ETIMEDOUT) {
                continue;
            }
            break;
        }

        dispatch(&request);
    }

    log_info("jobd stopping");
    cleanup();
    return 0;
}
