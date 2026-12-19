#pragma once

/* A clean checkout builds the sensor-only application. */
#if __has_include("secrets.h")
#include "secrets.h"
#else
#include "secrets.example.h"
#endif
