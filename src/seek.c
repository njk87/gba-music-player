#include "player.h"
#include <stddef.h>

/* Emerald's Direct Sound voice and mixer layout. A compressed sample cursor
   is a sample index; an uncompressed cursor is a cartridge address. */
typedef struct {
    uint16_t format, flags;
    uint32_t rate, loop, length;
} Wave;
typedef struct {
    uint8_t status, type, envelope[22];
    uint32_t remaining, fraction, frequency;
    const Wave *wave;
    uint32_t cursor, links[5];
} Voice;
typedef struct {
    uint32_t ident;
    uint8_t dma_counter, reverb, voice_count, volume, settings[8];
    uint32_t samples, rate, divisor, misc[13];
    Voice voices[12];
} Mixer;
_Static_assert(sizeof(Voice)==64 && offsetof(Mixer,voices)==0x50,"m4a mixer layout");

void silent_frame(void) {
    volatile Mixer *m=(volatile Mixer *)0x03006380;
    /* Let the native driver handle note events, ADSR and PSG for this frame.
       Only the first 16 samples need rendering. Advance each voice over the
       discarded remainder with the same 23-bit fractional sample clock. */
    unsigned normal=m->samples;
    m->samples=16;
    ((void (*)(void))0x082e0125)();
    m->samples=normal;
    unsigned skip=normal-16;
    for(unsigned i=0;i<m->voice_count;i++) {
        volatile Voice *v=&m->voices[i];
        if(!v->status) continue;
        unsigned count=skip;
        if(!(v->type&8)) {
            uint32_t step=m->divisor*v->frequency;
            unsigned fraction=v->fraction+(step&0x7fffff)*skip;
            count=(step>>23)*skip+(fraction>>23);
            v->fraction=fraction&0x7fffff;
        }
        if(count<v->remaining) {
            v->remaining-=count;
            v->cursor+=(v->type&16)?-count:count;
        } else if((v->status&16) && !(v->type&16) && v->wave->length>v->wave->loop) {
            unsigned period=v->wave->length-v->wave->loop;
            unsigned over=(count-v->remaining)%period;
            v->remaining=period-over;
            v->cursor=v->wave->loop+over;
            if(!v->wave->format) v->cursor+=(uintptr_t)(v->wave+1);
        } else {
            v->status=0;
        }
    }
}
