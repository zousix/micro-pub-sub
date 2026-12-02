#include <stdint.h>

int main(void)
{
    for (;;) {
        __asm volatile ("wfi");
    }
}
