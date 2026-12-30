#pragma once

#include <Arduino.h>
#include <vector>
#include <init_Board.h>
#include <board_credentials.h>

// Web functions
void handleRoot();
void handleNotFound();
void drawGraph();
void handleDashboard(uint32_t nextMs, bool ready, int32_t retryMs, const char *reset);
