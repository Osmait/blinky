# A command that does not work

The folder of the headers is not in it, so the program does not find `blinky.h`:

```sh
cc -std=c11 app.c -o app
```

```c
#include <blinky.h>

int main(void) { return blk_version() == BLK_VERSION ? 0 : 1; }
```

```output
```
