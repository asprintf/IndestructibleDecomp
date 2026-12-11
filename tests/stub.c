/* Test-only runtime: memcpy for the reconstructed code. */
void *memcpy(void *dst, const void *src, unsigned int n)
{
   unsigned char *d = (unsigned char *)dst;
   const unsigned char *s = (const unsigned char *)src;
   while (n--) { *d++ = *s++; }
   return dst;
}
