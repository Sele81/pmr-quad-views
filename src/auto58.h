#pragma once
typedef struct {long long since; unsigned frames, good;} Auto58;
static int gate58(Auto58 *s,int stereo,long long t,long long hz){
    if(!stereo){s->frames=0;return 0;}
    if(!s->frames)s->since=t;
    return ++s->frames>=36 && hz>0 && t-s->since>=2*hz;
}
static int stable58(Auto58 *s,int pair){
    if(!pair)s->good=0;
    else if(s->good<48)++s->good;
    return s->good>=48;
}