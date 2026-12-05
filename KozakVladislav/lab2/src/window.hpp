#pragma once

#include "ipc.hpp"

#include <csignal>

class ChildProcess;

int runWindow(int argc, char** argv, Conn& connection, Shared& shared,
              ChildProcess* child, const volatile std::sig_atomic_t& interrupted);
