#ifndef YOTEI_TORSO_PRESETS_H
#define YOTEI_TORSO_PRESETS_H
/* These IDs are also the planned config.ini chest values. */
enum { TORSO_ORIGINAL=0, TORSO_SIZE1=1, TORSO_SIZE2=2 };
static inline unsigned torso_next_preset(unsigned current) { return current<2?current+1:0; }
typedef int (*torso_select_step)(void *,int,unsigned);
/* Always return to exact originals between presets; never deform an already
 * modified shape. Failure to restore blocks the next application. */
static inline int torso_select_preset(unsigned current,unsigned wanted,torso_select_step step,void *context) {
    if (current>2 || wanted>2) return 1;
    if (current==wanted) return 0;
    if (current && step(context,19,0)) return 1;
    return wanted?step(context,18,wanted):0;
}
#endif
