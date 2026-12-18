#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../../mednafen/cdrom/lec.h"

static void fill_payload(uint8_t *out, unsigned length)
{
   unsigned i;
   for (i = 0; i < length; i++)
      out[i] = (uint8_t)(i * 17 + 53);
}

int main(void)
{
   static const uint8_t mode1_edc[] = {0xd7, 0x8c, 0x00, 0xd0};
   static const uint8_t form1_edc[] = {0x19, 0x17, 0xe9, 0x6f};
   static const uint8_t form2_edc[] = {0x94, 0x13, 0x54, 0x93};
   uint8_t sector[2352];

   lec_tables_init();
   memset(sector, 0, sizeof(sector));
   fill_payload(sector + 16, 2048);
   lec_encode_mode1_sector(150, sector);
   if (memcmp(sector + 2064, mode1_edc, sizeof(mode1_edc)))
   {
      fputs("Wrong Mode 1 EDC\n", stderr);
      return 1;
   }

   memset(sector, 0, sizeof(sector));
   sector[18] = sector[22] = 0x08;
   fill_payload(sector + 24, 2048);
   lec_encode_mode2_form1_sector(150, sector);
   if (memcmp(sector + 2072, form1_edc, sizeof(form1_edc)))
   {
      fputs("Wrong Mode 2 Form 1 EDC\n", stderr);
      return 1;
   }

   memset(sector, 0, sizeof(sector));
   sector[18] = sector[22] = 0x28;
   fill_payload(sector + 24, 2324);
   lec_encode_mode2_form2_sector(150, sector);
   if (memcmp(sector + 2348, form2_edc, sizeof(form2_edc)))
   {
      fputs("Wrong Mode 2 Form 2 EDC\n", stderr);
      return 1;
   }

   puts("Mode 1 and Mode 2 EDC vectors passed");
   return 0;
}
