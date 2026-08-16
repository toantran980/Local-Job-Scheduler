/** @file sender.c @brief jobctl: client for the local POSIX job scheduler. */
#include "msg.h"
#include "log.h"
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <mqueue.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static const char *type_name(job_type_t v) { return v == JOB_HASH ? "hash" : v == JOB_WORDCOUNT ? "wordcount" : v == JOB_SLEEP ? "sleep" : "unknown"; }
static const char *status_name(job_status_t v) { return v == JOB_QUEUED ? "queued" : v == JOB_RUNNING ? "running" : v == JOB_SUCCEEDED ? "succeeded" : v == JOB_FAILED ? "failed" : "empty"; }
static void usage(const char *p) { fprintf(stderr, "Usage:\n  %s submit hash <file>\n  %s submit wordcount <file>\n  %s submit sleep <seconds>\n  %s status <job-id>\n  %s list\n", p,p,p,p,p); }

static int open_state(scheduler_state_t **state, int *fd) {
    *fd = shm_open(SHM_NAME, O_RDWR, 0);
    if (*fd == -1) { log_error("Scheduler is not running: %s", strerror(errno)); return -1; }
    *state = mmap(NULL, sizeof(**state), PROT_READ | PROT_WRITE, MAP_SHARED, *fd, 0);
    if (*state == MAP_FAILED) { log_error("mmap: %s", strerror(errno)); close(*fd); return -1; }
    if ((*state)->magic != SCHEDULER_MAGIC) { log_error("Invalid scheduler state"); munmap(*state, sizeof(**state)); close(*fd); return -1; }
    return 0;
}
static int inspect(uint64_t desired, int list_all) {
    scheduler_state_t *s; int fd;
    if (open_state(&s, &fd) != 0) return 1;
    if (sem_wait(&s->mutex) == -1) { log_error("sem_wait: %s", strerror(errno)); munmap(s, sizeof(*s)); close(fd); return 1; }
    int found = 0; puts("ID     TYPE       STATUS      PROGRESS WORKER  RESULT / ARGUMENT");
    for (size_t i = 0; i < MAX_JOBS; ++i) { job_record_t *j = &s->jobs[i]; if (j->status != JOB_EMPTY && (list_all || j->id == desired)) { printf("%-6" PRIu64 " %-10s %-10s %3u%%  %-7ld %s\n", j->id, type_name(j->type), status_name(j->status), j->progress, (long)j->worker_pid, j->result[0] ? j->result : j->argument); found = 1; } }
    sem_post(&s->mutex); munmap(s, sizeof(*s)); close(fd);
    if (!found && !list_all) fprintf(stderr, "Job %" PRIu64 " was not found.\n", desired);
    return found || list_all ? 0 : 1;
}
static int submit(job_type_t type, const char *argument) {
    char name[MAX_REPLY_QUEUE]; snprintf(name, sizeof(name), "/posix_job_reply_%ld", (long)getpid()); mq_unlink(name);
    struct mq_attr attr = { .mq_maxmsg = 1, .mq_msgsize = sizeof(job_reply_t) };
    mqd_t reply = mq_open(name, O_CREAT | O_RDONLY, S_IRUSR | S_IWUSR, &attr);
    if (reply == (mqd_t)-1) { log_error("mq_open reply: %s", strerror(errno)); return 1; }
    mqd_t requests = mq_open(MQ_REQUEST_NAME, O_WRONLY);
    if (requests == (mqd_t)-1) { log_error("Scheduler is not running: %s", strerror(errno)); mq_close(reply); mq_unlink(name); return 1; }
    job_submission_t job = { .type = type }; snprintf(job.argument, sizeof(job.argument), "%s", argument); snprintf(job.reply_queue, sizeof(job.reply_queue), "%s", name);
    if (mq_send(requests, (char *)&job, sizeof(job), 0) == -1) { log_error("mq_send: %s", strerror(errno)); mq_close(requests); mq_close(reply); mq_unlink(name); return 1; }
    struct timespec until; clock_gettime(CLOCK_REALTIME, &until); until.tv_sec += 5;
    job_reply_t response; ssize_t count = mq_timedreceive(reply, (char *)&response, sizeof(response), NULL, &until);
    mq_close(requests); mq_close(reply); mq_unlink(name);
    if (count == -1) { log_error("No scheduler response: %s", strerror(errno)); return 1; }
    if (!response.accepted) { fprintf(stderr, "Job rejected: %s\n", response.message); return 1; }
    printf("Submitted job %" PRIu64 ": %s\n", response.job_id, response.message); return 0;
}
int main(int argc, char **argv) {
    log_init(LOG_LEVEL_INFO, NULL, false);
    if (argc < 2 || !strcmp(argv[1], "--help")) { usage(argv[0]); return argc < 2; }
    if (!strcmp(argv[1], "--version")) { printf("jobctl v%s\n", SCHEDULER_VERSION); return 0; }
    if (!strcmp(argv[1], "list") && argc == 2) return inspect(0, 1);
    if (!strcmp(argv[1], "status") && argc == 3) { char *end; uint64_t id = strtoull(argv[2], &end, 10); if (*argv[2] && !*end) return inspect(id, 0); }
    if (!strcmp(argv[1], "submit") && argc == 4) { if (!strcmp(argv[2], "hash")) return submit(JOB_HASH, argv[3]); if (!strcmp(argv[2], "wordcount")) return submit(JOB_WORDCOUNT, argv[3]); if (!strcmp(argv[2], "sleep")) return submit(JOB_SLEEP, argv[3]); }
    usage(argv[0]); return 1;
}
