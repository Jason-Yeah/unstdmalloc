#include "unstdlib.h"

#include <stdio.h>
#include <string.h>

int main(void)
{
    const char message[] = "Hello from Malloc!";
    char* text = Malloc(sizeof(message));
    if (text == NULL)
    {
        fputs("Memory allocation failed.\n", stderr);
        return 1;
    }

    memcpy(text, message, sizeof(message));
    puts(text);

    Free(text);
    return 0;
}
