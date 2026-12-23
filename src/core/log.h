// The log: .horizon/horizon.log. Players share it, so it never holds their name or their folders.
#pragma once
#include <stddef.h>

// Begins a message about something that went wrong: log_line(PROBLEM "cannot save %s", name).
// These are counted, and one that comes back all the time is only written now and then. The word is
// part of the message, so that parts that are handed log_line as a pointer can use it as well.
#define PROBLEM "problem: "

// From any thread. Costs the game some microseconds and never waits for the disk.
void log_line(const char *format, ...) __attribute__((format(printf, 1, 2)));

// For crash.c alone, inside a signal: writes what waits and then this text, without a lock or memory.
void log_last_words(const char *text, size_t length);
