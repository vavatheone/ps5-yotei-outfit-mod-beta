#ifndef YOTEI_TORSO_TRANSFER_H
#define YOTEI_TORSO_TRANSFER_H
#include <stdint.h>
#include <stddef.h>
#include <string.h>
struct torso_span { uint64_t address; size_t size; const uint8_t *before, *after; };
typedef int (*torso_read_fn)(void *,uint64_t,void *,size_t);
typedef int (*torso_write_fn)(void *,uint64_t,const void *,size_t);
/* 0=verified success, 1=refused before writes, 2=failed but originals restored,
 * 3=rollback incomplete. Caller owns quiescence throughout this transaction. */
static int torso_transfer(struct torso_span *spans,size_t count,int restoring,
        torso_read_fn read_fn,torso_write_fn write_fn,void *ctx,uint8_t *scratch,size_t capacity) {
    for (size_t i=0;i<count;i++) {
        struct torso_span *s=&spans[i];
        if (!s->size || s->size>capacity || read_fn(ctx,s->address,scratch,s->size)) return 1;
        if (!restoring) { if (memcmp(scratch,s->before,s->size)) return 1; }
        else for (size_t j=0;j<s->size;j++) if (scratch[j]!=s->before[j] && scratch[j]!=s->after[j]) return 1;
    }
    for (size_t i=0;i<count;i++) {
        struct torso_span *s=&spans[i]; const uint8_t *want=restoring?s->before:s->after;
        if (write_fn(ctx,s->address,want,s->size) || read_fn(ctx,s->address,scratch,s->size) || memcmp(scratch,want,s->size)) {
            int rollback=1;
            for (size_t j=0;j<count;j++) {
                s=&spans[j];
                if (write_fn(ctx,s->address,s->before,s->size) || read_fn(ctx,s->address,scratch,s->size) ||
                    memcmp(scratch,s->before,s->size)) rollback=0;
            }
            return rollback?2:3;
        }
    }
    return 0;
}
#endif
