/** @file msg.h @brief Shared protocol and state for the POSIX local job scheduler. */
#ifndef MSG_H
#define MSG_H

#include <stdint.h>
#include <semaphore.h>
#include <sys/types.h>

#define SCHEDULER_VERSION "2.0.0"
#define SCHEDULER_MAGIC 0x4A4F4253u
#define SHM_NAME "/posix_job_state"
#define MQ_REQUEST_NAME "/posix_job_requests"
#define MQ_WORK_NAME "/posix_job_work"
#define MQ_MAX_MSG 10
#define MAX_JOBS 64
#define MAX_ARGUMENT 256
#define MAX_RESULT 256
#define MAX_REPLY_QUEUE 64

typedef enum { JOB_HASH = 1, JOB_WORDCOUNT = 2, JOB_SLEEP = 3 } job_type_t;
typedef enum { JOB_EMPTY = 0, JOB_QUEUED, JOB_RUNNING, JOB_SUCCEEDED, JOB_FAILED } job_status_t;

typedef struct {
    uint64_t id;
    job_type_t type;
    job_status_t status;
    pid_t worker_pid;
    unsigned int progress;
    char argument[MAX_ARGUMENT];
    char result[MAX_RESULT];
    int64_t created_at;
    int64_t started_at;
    int64_t finished_at;
} job_record_t;

typedef struct {
    uint32_t magic;
    sem_t mutex;
    uint64_t next_job_id;
    job_record_t jobs[MAX_JOBS];
} scheduler_state_t;

typedef struct { job_type_t type; char argument[MAX_ARGUMENT]; char reply_queue[MAX_REPLY_QUEUE]; } job_submission_t;
typedef struct { uint64_t id; job_type_t type; char argument[MAX_ARGUMENT]; } job_work_item_t;
typedef struct { int accepted; uint64_t job_id; char message[MAX_RESULT]; } job_reply_t;
#endif
