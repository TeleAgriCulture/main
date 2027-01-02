#pragma once

#include <ctype.h>
#include <stdio.h>
#include <string.h>

// An update offered by the kits site: "2.01 firmware_EU_868_v2_01.bin <sha256>"
struct OtaOffer
{
   char version[8];
   char file[64];
   char sha256[65];
};

// "major.minor" with a two-digit minor as one number (2.01 -> 201), -1 if malformed
inline int otaVersionNumber(const char *s)
{
   int major = 0, digits = 0;
   while (isdigit((unsigned char)*s) && digits < 3)
   {
      major = major * 10 + (*s++ - '0');
      digits++;
   }
   if (digits == 0 || s[0] != '.' || !isdigit((unsigned char)s[1]) || !isdigit((unsigned char)s[2]) || s[3] != '\0')
      return -1;
   return major * 100 + (s[1] - '0') * 10 + (s[2] - '0');
}

// Only a newer version, a plain .bin file name and a full checksum are accepted.
inline bool otaParseOffer(const char *text, const char *running, OtaOffer &offer)
{
   char extra;
   if (sscanf(text, "%7s %63s %64s %c", offer.version, offer.file, offer.sha256, &extra) != 3)
      return false;

   if (otaVersionNumber(offer.version) <= otaVersionNumber(running))
      return false;

   const size_t length = strlen(offer.file);
   if (length < 5 || strcmp(offer.file + length - 4, ".bin") != 0 || strstr(offer.file, ".."))
      return false;
   for (size_t i = 0; i < length; i++)
      if (!isalnum((unsigned char)offer.file[i]) && offer.file[i] != '_' && offer.file[i] != '.')
         return false;

   if (strlen(offer.sha256) != 64)
      return false;
   for (size_t i = 0; i < 64; i++)
   {
      if (!isxdigit((unsigned char)offer.sha256[i]))
         return false;
      offer.sha256[i] = tolower((unsigned char)offer.sha256[i]);
   }
   return true;
}
