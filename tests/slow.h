// For tests/session.c: the files of world.c on a disk as slow as wanted.
#pragma once
extern double diskSecondsPerByte;
extern long long diskWritten;
static inline void disk_works(size_t bytes)
{
    static double owed; // only the worker comes here
    owed += (double)bytes * diskSecondsPerByte;
    if (owed < 0.02)
        return;
    Sleep((DWORD)(owed * 1000));
    owed = 0;
}
static inline size_t slow_write(const void *from, size_t size, size_t count, FILE *to)
{
    diskWritten += (long long)(size * count);
    disk_works(size * count);
    return fwrite(from, size, count, to);
}
static inline size_t slow_read(void *into, size_t size, size_t count, FILE *from)
{
    disk_works(size * count);
    return fread(into, size, count, from);
}
#define fwrite slow_write
#define fread slow_read
