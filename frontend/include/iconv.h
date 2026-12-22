/* iconv for Mac OS 9, implemented with the Text Encoding Converter */
#ifndef NETSURF_OS9_ICONV_H
#define NETSURF_OS9_ICONV_H

#include <stddef.h>

typedef void *iconv_t;

iconv_t iconv_open(const char *tocode, const char *fromcode);
size_t iconv(iconv_t cd, char **inbuf, size_t *inbytesleft,
		char **outbuf, size_t *outbytesleft);
int iconv_close(iconv_t cd);

#endif
