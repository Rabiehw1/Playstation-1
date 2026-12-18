/* Exercise the packed ROM independently of the packer and core. */
#include <stdio.h>
#include <string.h>
#include <encodings/rzstd.h>
#include "openbios.bin.h"

int main(void)
{
   static unsigned char decoded[512 * 1024], image[512 * 1024];
   size_t wrote = 0;
   if (OPENBIOS_BYTES != sizeof(image) ||
       fread(image, 1, sizeof(image), stdin) != sizeof(image) ||
       getchar() != EOF || ferror(stdin) ||
       rzstd_decode(decoded, sizeof(decoded), openbios_z, sizeof(openbios_z),
                    &wrote) != RZSTD_PROCESS_END ||
       wrote != sizeof(image) || memcmp(decoded, image, sizeof(image))) {
      fprintf(stderr, "decoded header differs from the 512 KiB ROM\n");
      return 1;
   }
   puts("Decoded ROM matches openbios.bin");
   return 0;
}
