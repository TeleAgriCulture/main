#pragma once

#include <Arduino.h>

/*
 * Firmware updates over WiFi. The kits site offers a release in its reply to
 * an upload; the board downloads it from GitHub, checks it and restarts.
 *
 * The new firmware is on trial until its first successful upload. If that takes
 * over 10 minutes, or it crashes or goes to sleep first, the old one comes back.
 * Every failure is reported to the site once and ends the attempt.
 */

void otaBoot();                        // call after load_Config()
void otaSetOffer(const String &offer); // X-Firmware-Update from the site
String otaResult();                    // X-Firmware-Result to send, empty if none
void otaUploaded();                    // call after every successful WiFi upload
bool otaOnTrial();
void otaUpdateIfOffered();             // restarts the board on success
