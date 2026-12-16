#pragma once

#include "sockfish.h"
#include <pthread.h>

typedef struct {
  SF_Context ctx;
  int thread_id;
} HelperThreadData;

typedef struct {
  pthread_t *threads;
  HelperThreadData *data;
  int count;
} SearchHelpers;

void start_helper_threads(SearchHelpers *helpers, const SF_Context *ctx);
void stop_helper_threads(SearchHelpers *helpers, const SF_Context *ctx);
