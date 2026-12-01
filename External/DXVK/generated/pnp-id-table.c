
#include <string.h>
#include <stdint.h>

const char *
pnp_id_table(const char *key);

const char *
pnp_id_table(const char *key)
{
    size_t len = strlen(key);
    size_t i;
    uint32_t u = 0;

    if (len > 4)
        return NULL;

    for (i = 0; i < len; i++)
        u = (u << 8) | (uint8_t)key[i];

    switch (u) {

    default:
        return NULL;
    }
}
