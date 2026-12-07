#include "decoder.h"
#include <stdio.h>

int main(void)
{
    Ipega s;
    ipega_reset(&s);
    printf("lx=%u hat=%u\n", (unsigned)s.lx, (unsigned)s.hat);
    return (s.lx == 128 && s.hat == 15) ? 0 : 1;
}
