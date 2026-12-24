#pragma once
#include "conn.h"
#include <semaphore.h>

struct Sync {
    sem_t opened;
    sem_t ready[2];
    sem_t received[2];
};

void stop_client(pid_t& child, int signal);
int chat(int argc, char** argv, Conn& conn, Sync& sync, pid_t& child);
