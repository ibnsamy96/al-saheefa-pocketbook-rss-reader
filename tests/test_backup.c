/* The backup: base64 for its pictures. */
#include "check.h"
#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void test_base64(void)
{
    /* RFC 4648 test vectors. */
    static const char *const plain[] = {"", "f", "fo", "foo", "foob", "fooba", "foobar"};
    static const char *const coded[] = {"", "Zg==", "Zm8=", "Zm9v", "Zm9vYg==", "Zm9vYmE=", "Zm9vYmFy"};
    char out[64];
    unsigned char back[64];
    for (int i = 0; i < 7; i++) {
        size_t n = strlen(plain[i]);
        CHECK(b64_encoded_len(n) == strlen(coded[i]));
        size_t k = b64_encode((const unsigned char *)plain[i], n, out);
        out[k] = 0;
        CHECK_STR(out, coded[i]);
        long d = b64_decode(coded[i], strlen(coded[i]), back);
        CHECK(d == (long)n && memcmp(back, plain[i], n) == 0);
    }

    /* Every byte value, at every length up to a few blocks, whole or in pieces
     * of 3 (as the backup writes pictures). */
    unsigned char bin[300];
    for (int i = 0; i < 300; i++)
        bin[i] = (unsigned char)(i * 7 + 3);
    char *enc = malloc(b64_encoded_len(300) + 1);
    unsigned char *dec = malloc(300);
    for (size_t n = 0; n <= 300; n++) {
        size_t k = b64_encode(bin, n, enc);
        CHECK(k == b64_encoded_len(n));
        size_t k2 = 0;
        char *enc2 = malloc(b64_encoded_len(n) + 1);
        for (size_t at = 0; at < n; at += 9)
            k2 += b64_encode(bin + at, n - at < 9 ? n - at : 9, enc2 + k2);
        CHECK(k2 == k && memcmp(enc, enc2, k) == 0);
        free(enc2);
        CHECK(b64_decode(enc, k, dec) == (long)n && memcmp(dec, bin, n) == 0);
    }
    unsigned char all[256];
    for (int i = 0; i < 256; i++)
        all[i] = (unsigned char)i;
    size_t k = b64_encode(all, 256, enc);
    CHECK(b64_decode(enc, k, dec) == 256 && memcmp(dec, all, 256) == 0);
    free(enc);
    free(dec);

    /* Not base64. */
    CHECK(b64_decode("Zm9", 3, back) == -1);       /* length */
    CHECK(b64_decode("Zm9v\n", 5, back) == -1);    /* a line break */
    CHECK(b64_decode("Zm 9", 4, back) == -1);      /* a space */
    CHECK(b64_decode("Zg==Zm9v", 8, back) == -1);  /* padding in the middle */
    CHECK(b64_decode("Z===", 4, back) == -1);      /* too much padding */
    CHECK(b64_decode("====", 4, back) == -1);
    CHECK(b64_decode("Zm=v", 4, back) == -1);      /* padding before data */
    CHECK(b64_decode("Zm9-", 4, back) == -1);      /* the URL alphabet */
    CHECK(b64_decode("Zm9\xC3", 4, back) == -1);
}

int main(void)
{
    test_base64();
    CHECK_DONE();
}
