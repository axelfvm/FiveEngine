#include "internal/cores.h"
#include <psp2/kernel/cpu.h>
#include "five_systems.h"
#include "internal/platform.h"
#include "internal/mixer.h"
#include <psp2/audioout.h>
#include <psp2/kernel/threadmgr.h>
#include <stdatomic.h>
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
enum {SOUNDS=32,COMMANDS=64,AUDIO_FRAMES=512,AUDIO_BUDGET=8*1024*1024};
typedef struct {int16_t *samples;unsigned frames,channels,generation;} Sound;
typedef struct {unsigned tag,stop,fence;FiveVoice voice;} Command;
static Sound sounds[SOUNDS];static Command commands[COMMANDS];static FiveMixer mixer;
static atomic_uint head,tail,quit,ack,active,dropped,underruns,blocks,alive;
static unsigned sequence,sound_bytes,voice_sequence;static SceUID thread=-1;static int port=-1;
int five_audio_running(void){return thread>=0&&atomic_load_explicit(&alive,memory_order_acquire);}
static unsigned sound_slot(FiveSound h){unsigned i=(h&63u)-1;return i<SOUNDS&&sounds[i].samples&&sounds[i].generation==(h>>6)?i:SOUNDS;}
static int enqueue(Command c){unsigned h=atomic_load_explicit(&head,memory_order_relaxed),next=(h+1)%COMMANDS;if(next==atomic_load_explicit(&tail,memory_order_acquire)){atomic_fetch_add(&dropped,1);return 0;}commands[h]=c;atomic_store_explicit(&head,next,memory_order_release);return 1;}
static int audio_worker(SceSize length,void *arg){
    (void)length;(void)arg;int16_t output[2][AUDIO_FRAMES*2];unsigned page=0;
    while(!atomic_load_explicit(&quit,memory_order_acquire)){
        five_cores_note(FIVE_CORE_AUDIO);
        unsigned t=atomic_load_explicit(&tail,memory_order_relaxed);
        while(t!=atomic_load_explicit(&head,memory_order_acquire)){
            Command c=commands[t];
            if(c.stop){for(unsigned i=0;i<FIVE_AUDIO_VOICES;i++)if(c.stop==2?mixer.voice[i].instance==c.tag:mixer.voice[i].tag==c.tag)mixer.voice[i].samples=NULL;}
            else if(c.voice.samples){unsigned i=0;while(i<FIVE_AUDIO_VOICES&&mixer.voice[i].samples)i++;if(i<FIVE_AUDIO_VOICES)mixer.voice[i]=c.voice;else atomic_fetch_add(&dropped,1);}
            if(c.fence)atomic_store_explicit(&ack,c.fence,memory_order_release);
            t=(t+1)%COMMANDS;atomic_store_explicit(&tail,t,memory_order_release);
        }
        five_mix(&mixer,output[page],AUDIO_FRAMES);unsigned voices=0;for(unsigned i=0;i<FIVE_AUDIO_VOICES;i++)voices+=mixer.voice[i].samples!=NULL;atomic_store(&active,voices);
        if(sceAudioOutOutput(port,output[page])<0){atomic_fetch_add(&underruns,1);break;}
        atomic_fetch_add(&blocks,1);page^=1;
    }atomic_store_explicit(&alive,0,memory_order_release);return 0;
}
int five_audio_start(void){
    if(thread>=0||!five_runtime_ready()||five_runtime_drawing())return 0;
    port=sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN,AUDIO_FRAMES,48000,SCE_AUDIO_OUT_MODE_STEREO);if(port<0)return 0;
    memset(&mixer,0,sizeof mixer);atomic_store(&head,0);atomic_store(&tail,0);atomic_store(&quit,0);atomic_store(&ack,0);atomic_store(&blocks,0);atomic_store(&active,0);atomic_store(&dropped,0);atomic_store(&underruns,0);sequence=0;atomic_store(&alive,1);
    thread=sceKernelCreateThread("FiveAudio",audio_worker,0x10000101,32768,0,five_cores_support_mask(),NULL);
    if(thread<0||sceKernelStartThread(thread,0,NULL)<0){if(thread>=0)sceKernelDeleteThread(thread);thread=-1;sceAudioOutReleasePort(port);port=-1;return 0;}return 1;
}
FiveSound five_sound_create(const int16_t *pcm,unsigned frames,unsigned channels){
    if(thread<0||five_runtime_drawing()||!pcm||!frames||frames>48000*120||(channels!=1&&channels!=2))return 0;
    unsigned i=0;while(i<SOUNDS&&sounds[i].samples)i++;if(i==SOUNDS)return 0;
    unsigned bytes=frames*channels*sizeof *pcm;if(bytes>AUDIO_BUDGET-sound_bytes)return 0;
    int16_t *data=malloc(bytes);if(!data)return 0;memcpy(data,pcm,bytes);sound_bytes+=bytes;
    Sound *s=sounds+i;s->samples=data;s->frames=frames;s->channels=channels;s->generation=s->generation%0x3fffffeu+1;return (s->generation<<6)|(i+1);
}
FiveVoiceToken five_sound_play_instance(FiveSound h,float gain,float pan,int loop){
    unsigned i=sound_slot(h);if(i==SOUNDS||thread<0||!isfinite(gain)||gain<0||gain>4||!isfinite(pan)||pan< -1||pan>1)return 0;
    Sound *s=sounds+i;FiveVoice v={s->samples,s->frames,s->channels,0,h,gain*(1-fmaxf(0,pan)),gain*(1+fminf(0,pan)),loop!=0,0};
    unsigned token=++voice_sequence;if(!token)token=++voice_sequence;v.instance=token;return enqueue((Command){.tag=h,.voice=v})?token:0;
}
int five_sound_play(FiveSound h,float gain,float pan,int loop){return five_sound_play_instance(h,gain,pan,loop)!=0;}
int five_sound_stop_instance(FiveVoiceToken v){return v&&thread>=0?enqueue((Command){.tag=v,.stop=2}):0;}
void five_audio_release_voices(const uint32_t *tokens,unsigned n){
 if(!tokens||thread<0)return;
 unsigned sent=0;
 for(unsigned i=0;i<n;i++)if(tokens[i]){Command c={.tag=tokens[i],.stop=2};while(!enqueue(c)){if(!atomic_load_explicit(&alive,memory_order_acquire))return;sceKernelDelayThread(1000);}sent=1;}
 if(!sent)return;
 unsigned fence=++sequence;if(!fence)fence=++sequence;
 while(!enqueue((Command){.fence=fence})){if(!atomic_load_explicit(&alive,memory_order_acquire))return;sceKernelDelayThread(1000);}
 while(atomic_load_explicit(&ack,memory_order_acquire)!=fence&&atomic_load_explicit(&alive,memory_order_acquire))sceKernelDelayThread(1000);
}
int five_sound_stop(FiveSound h){return sound_slot(h)<SOUNDS&&thread>=0?enqueue((Command){.tag=h,.stop=1}):0;}
void five_sound_destroy(FiveSound h){
    unsigned i=sound_slot(h);if(i==SOUNDS||five_runtime_drawing())return;
    if(thread>=0){
        unsigned fence=++sequence;if(!fence)fence=++sequence;
        Command c={.tag=h,.stop=1,.fence=fence};
        while(!enqueue(c)){if(!atomic_load_explicit(&alive,memory_order_acquire))break;sceKernelDelayThread(1000);}
        while(atomic_load_explicit(&ack,memory_order_acquire)!=fence&&atomic_load_explicit(&alive,memory_order_acquire))sceKernelDelayThread(1000);
    }
    sound_bytes-=sounds[i].frames*sounds[i].channels*sizeof(int16_t);free(sounds[i].samples);sounds[i].samples=NULL;
}
FiveAudioStats five_audio_stats(void){return (FiveAudioStats){atomic_load(&active),atomic_load(&dropped),atomic_load(&underruns),(uint64_t)atomic_load(&blocks)*AUDIO_FRAMES};}
void five_audio_shutdown(void){
    if(thread>=0){atomic_store_explicit(&quit,1,memory_order_release);sceKernelWaitThreadEnd(thread,NULL,NULL);sceKernelDeleteThread(thread);thread=-1;sceAudioOutReleasePort(port);port=-1;}
    for(unsigned i=0;i<SOUNDS;i++){free(sounds[i].samples);sounds[i].samples=NULL;}sound_bytes=0;memset(&mixer,0,sizeof mixer);
}
static unsigned u16(const unsigned char *p){return p[0]|p[1]<<8;}
static uint32_t u32(const unsigned char *p){return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;}
FiveSound five_sound_load_wav(const char *name){
    char path[512];if(thread<0||five_runtime_drawing()||!five_data_path(path,sizeof path,five_runtime_root(),name))return 0;
    FILE *f=fopen(path,"rb");if(!f)return 0;unsigned char h[12],format[16];unsigned channels=0,size=0;long data_at=0;FiveSound sound=0;
    if(fread(h,1,12,f)!=12||memcmp(h,"RIFF",4)||memcmp(h+8,"WAVE",4))goto done;
    if(fseek(f,0,SEEK_END))goto done;
    long end=ftell(f);if(end<12||fseek(f,12,SEEK_SET))goto done;
    while(ftell(f)>=0&&ftell(f)<=end-8){
        if(fread(h,1,8,f)!=8)break;
        unsigned n=u32(h+4);long start=ftell(f);if(n>(unsigned)(end-start))goto done;
        if(!memcmp(h,"fmt ",4)){if(n<16||fread(format,1,16,f)!=16||u16(format)!=1||u32(format+4)!=48000||u16(format+14)!=16)goto done;channels=u16(format+2);if(channels!=1&&channels!=2)goto done;}
        if(!memcmp(h,"data",4)){data_at=start;size=n;}
        if((uint64_t)start+n+(n&1)>(uint64_t)end)goto done;
        if(fseek(f,start+n+(n&1),SEEK_SET))goto done;
    }
    if(!channels||!data_at||!size||size%(channels*2)||size>48000u*120*channels*2||size>AUDIO_BUDGET-sound_bytes)goto done;
    int16_t *pcm=malloc(size);if(!pcm)goto done;
    if(!fseek(f,data_at,SEEK_SET)&&fread(pcm,1,size,f)==size)sound=five_sound_create(pcm,size/(channels*2),channels);
    free(pcm);
done:fclose(f);return sound;
}
