#include "internal/mixer.h"
void five_mix(FiveMixer *m,int16_t *out,unsigned frames){
    for(unsigned i=0;i<frames;i++){
        float left=0,right=0;
        for(unsigned j=0;j<FIVE_AUDIO_VOICES;j++){
            FiveVoice *v=m->voice+j;if(!v->samples||!v->frames)continue;
            if(v->cursor>=v->frames){if(v->loop)v->cursor=0;else{v->samples=0;continue;}}
            unsigned index=v->cursor*v->channels;
            left+=v->samples[index]*v->left;right+=v->samples[index+(v->channels==2)]*v->right;v->cursor++;
        }
        out[2*i]=(int16_t)(left>32767?32767:left< -32768?-32768:left);
        out[2*i+1]=(int16_t)(right>32767?32767:right< -32768?-32768:right);
    }
}
