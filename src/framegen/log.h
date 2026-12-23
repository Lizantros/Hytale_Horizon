#pragma once
#include "core/log.h" // only the word PROBLEM
#include "framegen/framegen.h"

extern HfLog fg_logger;
#define FG_LOG(...) do { if (fg_logger) fg_logger(__VA_ARGS__); } while (0)
