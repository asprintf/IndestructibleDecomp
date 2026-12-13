/* Test-only runtime: memcpy and memset for the reconstructed code (gcc build; gcc may call them
   for struct copies and initialisers even with -ffreestanding). */
void *memcpy(void *dst, const void *src, unsigned int n)
{
   unsigned char *d = (unsigned char *)dst;
   const unsigned char *s = (const unsigned char *)src;
   while (n--) { *d++ = *s++; }
   return dst;
}

void *memset(void *dst, int c, unsigned int n)
{
   unsigned char *d = (unsigned char *)dst;
   while (n--) { *d++ = (unsigned char)c; }
   return dst;
}
