#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <inttypes.h>
#include <errno.h>

#define NAME_SIZE 256
#define MAX_K 1000
typedef struct {
    char id[64], name[NAME_SIZE], gender[32];
    int korean, english, math, total;
    size_t original;
} Student;
static void *allocate(size_t bytes) {
    void *p=malloc(bytes);if(!p){fputs("Out of memory\n",stderr);exit(1);}return p;
}
/* 따옴표 안의 줄바꿈과 이중 따옴표를 포함한 논리 레코드를 읽는다. */
static int read_record(FILE *f,char *buf,size_t capacity) {
    size_t used=0;int c,quoted=0;
    while((c=fgetc(f))!=EOF){
        if(c=='"')quoted=!quoted;
        if(c=='\n'&&!quoted)break;
        if(used+1>=capacity)return -1;
        buf[used++]=(char)c;
    }
    if(ferror(f)||quoted)return -1;
    if(c==EOF&&!used)return 0;
    if(used&&buf[used-1]=='\r')--used;
    buf[used]='\0';return 1;
}
static int split_csv(const char *line,char fields[6][NAME_SIZE]) {
    int col;
    for(col=0;col<6;++col){
        size_t used=0;int quoted=(*line=='"');
        if(quoted)++line;
        while(*line){
            if(quoted&&*line=='"'){
                if(line[1]=='"'){if(used+1>=NAME_SIZE)return 0;fields[col][used++]='"';line+=2;continue;}
                ++line;quoted=0;break;
            }
            if(!quoted&&*line==',')break;
            if(!quoted&&*line=='"')return 0;
            if(used+1>=NAME_SIZE)return 0;
            fields[col][used++]=*line++;
        }
        if(quoted)return 0;
        fields[col][used]='\0';
        if(col<5){if(*line!=',')return 0;++line;}
        else if(*line)return 0;
    }
    return 1;
}
static int grade(const char *s,int *out){
    char *end;long v;errno=0;v=strtol(s,&end,10);
    if(end==s||*end||errno||v<0||v>100)return 0;*out=(int)v;return 1;
}
static Student *load_csv(const char *path,size_t *count){
    FILE *f=fopen(path,"rb");char line[4096],fields[6][NAME_SIZE];size_t capacity=1024,row=1;int status;
    Student *a;
    const char *header[]={"ID","NAME","GENDER","KOREAN_GRADE","ENGLISH_GRADE","MATH_GRADE"};
    if(!f){perror(path);return NULL;}a=allocate(capacity*sizeof(*a));*count=0;
    status=read_record(f,line,sizeof(line));
    if(status!=1)goto fail;
    if(strlen(line)>=3&&(unsigned char)line[0]==0xef&&(unsigned char)line[1]==0xbb&&(unsigned char)line[2]==0xbf)memmove(line,line+3,strlen(line+3)+1);
    if(!split_csv(line,fields))goto fail;
    {int i;for(i=0;i<6;++i)if(strcmp(fields[i],header[i]))goto fail;}
    while((status=read_record(f,line,sizeof(line)))>0){
        Student s;++row;if(!*line)continue;
        if(!split_csv(line,fields)||!*fields[0]||!*fields[1]||!*fields[2]||strlen(fields[0])>=sizeof(s.id)||strlen(fields[2])>=sizeof(s.gender))goto fail;
        if(!grade(fields[3],&s.korean)||!grade(fields[4],&s.english)||!grade(fields[5],&s.math))goto fail;
        strcpy(s.id,fields[0]);strcpy(s.name,fields[1]);strcpy(s.gender,fields[2]);
        s.total=s.korean+s.english+s.math;s.original=*count;
        if(*count==capacity){Student *next;capacity*=2;next=realloc(a,capacity*sizeof(*a));if(!next)goto fail;a=next;}
        a[(*count)++]=s;
    }
    if(status<0||!*count)goto fail;
    fclose(f);return a;
fail:
    fprintf(stderr,"Invalid CSV/header/score or allocation failure near record %zu\n",row);free(a);fclose(f);return NULL;
}

#include <time.h>
#ifdef _WIN32
#include <windows.h>
#endif
#define REPEATS 100
#define KEYS 303
#define LT(x,y,c) (++*(c), (x)<(y))
#define EQ(x,y,c) (++*(c), (x)==(y))
typedef struct {size_t begin,end;} Match;
typedef struct {int maximum;size_t begin,end;} Index;
static int order_total(const void *x,const void *y){const Student *a=x,*b=y;return (a->total>b->total)-(a->total<b->total);}
static Match expand(const Student *a,size_t n,size_t pos,int key,uint64_t *c){
    Match r={pos,pos+1};
    while(r.begin && EQ(a[r.begin-1].total,key,c))--r.begin;
    while(r.end<n && EQ(a[r.end].total,key,c))++r.end;
    return r;
}
static Match binary(const Student *a,size_t n,int key,uint64_t *c){
    size_t lo=0,hi=n;
    while(lo<hi){size_t mid=lo+(hi-lo)/2;
        if(EQ(a[mid].total,key,c))return expand(a,n,mid,key,c);
        if(LT(a[mid].total,key,c))lo=mid+1;else hi=mid;
    }
    return (Match){0,0};
}
static Match interpolation(const Student *a,size_t n,int key,uint64_t *c){
    size_t lo=0,hi=n;
    while(lo<hi){size_t p;
        if(LT(key,a[lo].total,c)||LT(a[hi-1].total,key,c))break;
        if(EQ(a[lo].total,a[hi-1].total,c))return expand(a,n,lo,key,c);
        p=lo+(size_t)(((int64_t)key-a[lo].total)*(int64_t)(hi-1-lo)/(a[hi-1].total-a[lo].total));
        if(EQ(a[p].total,key,c))return expand(a,n,p,key,c);
        if(LT(a[p].total,key,c))lo=p+1;else hi=p;
    }
    return (Match){0,0};
}
static void build_index(const Student *a,size_t n,Index *table,size_t m){
    size_t j;for(j=0;j<m;++j){table[j].begin=j*n/m;table[j].end=(j+1)*n/m;table[j].maximum=a[table[j].end-1].total;}
}
static Match indexed(const Student *a,const Index *table,size_t m,int key,uint64_t *c){
    size_t j,i;Match r={0,0};int found=0;
    for(j=0;j<m;++j)if(!LT(table[j].maximum,key,c))break;
    for(;j<m;++j)for(i=table[j].begin;i<table[j].end;++i){
        if(EQ(a[i].total,key,c)){if(!found){r.begin=i;found=1;}r.end=i+1;}
        else if(LT(key,a[i].total,c))return r;
    }
    return r;
}
#ifdef _WIN32
static double frequency;
static void timer_init(void){LARGE_INTEGER f;if(!QueryPerformanceFrequency(&f))exit(1);frequency=(double)f.QuadPart;}
static double now_ms(void){LARGE_INTEGER t;QueryPerformanceCounter(&t);return t.QuadPart*1000.0/frequency;}
#else
static void timer_init(void){}
static double now_ms(void){return (double)clock()*1000.0/CLOCKS_PER_SEC;}
#endif
static volatile size_t sink;
int main(int argc,char **argv){
    const size_t sizes[]={5,10,20,40,80,120,160,180,200,240,320,500,1000};
    enum {MCOUNT=13,METHODS=15};
    Student *a;size_t n,i,j;Index *tables[MCOUNT];Match expected[KEYS];
    uint64_t counts[METHODS]={0},good[METHODS]={0},bad[METHODS]={0};
    double times[METHODS]={0},build_times[MCOUNT]={0};int hits=0,round,method,slot;
    if(argc>2){fputs("Usage: hw17 [csv]\n",stderr);return 1;}
    a=load_csv(argc==2?argv[1]:"dataset.csv",&n);if(!a)return 1;
    qsort(a,n,sizeof(*a),order_total);timer_init();
    /* 각 키의 정답 범위는 계측 외의 완전 순차 검사로 만든다. */
    for(i=0;i<KEYS;++i){int key=(int)i-1,found=0;expected[i]=(Match){0,0};
        for(j=0;j<n;++j)if(a[j].total==key){if(!found)expected[i].begin=j;expected[i].end=j+1;found=1;}
        hits+=found;
    }
    for(j=0;j<MCOUNT;++j){if(sizes[j]>n){fputs("At least 1000 rows required for this m schedule\n",stderr);free(a);return 1;}
        tables[j]=allocate(sizes[j]*sizeof(Index));build_index(a,n,tables[j],sizes[j]);
    }
    for(round=-1;round<REPEATS;++round){
        for(j=0;j<MCOUNT;++j){double start=now_ms();build_index(a,n,tables[j],sizes[j]);if(round>=0)build_times[j]+=now_ms()-start;}
        for(slot=0;slot<METHODS;++slot){uint64_t c=0,cgood=0,cbad=0;size_t checksum=0;Match actual[KEYS];double start;
            method=(slot+(round<0?0:round))%METHODS;start=now_ms();
            for(i=0;i<KEYS;++i){uint64_t before=c;
                if(method==0)actual[i]=binary(a,n,(int)i-1,&c);
                else if(method==1)actual[i]=interpolation(a,n,(int)i-1,&c);
                else actual[i]=indexed(a,tables[method-2],sizes[method-2],(int)i-1,&c);
                checksum+=actual[i].end-actual[i].begin;
                if(actual[i].end>actual[i].begin)cgood+=c-before;else cbad+=c-before;
            }
            if(round>=0)times[method]+=now_ms()-start;
            sink=checksum;
            for(i=0;i<KEYS;++i)if(actual[i].begin!=expected[i].begin||actual[i].end!=expected[i].end){fprintf(stderr,"Mismatch method=%d key=%d\n",method,(int)i-1);return 2;}
            if(round>=0){counts[method]+=c;good[method]+=cgood;bad[method]+=cbad;}
        }
    }
    printf("Students: %zu; min=%d; max=%d\nKeys: -1..301 (%d); success=%d; failure=%d; repetitions=%d\n",n,a[0].total,a[n-1].total,KEYS,hits,KEYS-hits,REPEATS);
    puts("Distribution (score band, students)");
    for(i=0;i<=300;i+=30){size_t number=0;int end=i==300?300:(int)i+29;for(j=0;j<n;++j)if(a[j].total>=(int)i&&a[j].total<=end)++number;printf("%zu..%d %zu\n",i,end,number);}
    puts("\nKeys and match counts (all algorithms verified)");
    for(i=0;i<KEYS;++i)printf("%d %zu\n",(int)i-1,expected[i].end-expected[i].begin);
    puts("\n[Experiment 1]\nMethod Avg.Comparisons Avg.Time(us) SuccessAvgComparisons FailureAvgComparisons");
    for(method=0;method<2;++method)printf("%s %.6f %.6f %.6f %.6f\n",method?"Interpolation":"Binary",(double)counts[method]/(REPEATS*KEYS),times[method]*1000/(REPEATS*KEYS),(double)good[method]/(REPEATS*hits),(double)bad[method]/(REPEATS*(KEYS-hits)));
    puts("\n[Experiment 2]\nm Avg.Comparisons Avg.Time(us) BuildAvg.Time(us) BuildComparisons IndexBytes");
    {size_t bestc=0,bestt=0;
        for(j=0;j<MCOUNT;++j){method=(int)j+2;
            printf("%zu %.6f %.6f %.6f 0 %zu\n",sizes[j],(double)counts[method]/(REPEATS*KEYS),times[method]*1000/(REPEATS*KEYS),build_times[j]*1000/REPEATS,sizes[j]*sizeof(Index));
            if(counts[method]<counts[bestc+2])bestc=j;if(times[method]<times[bestt+2])bestt=j;
        }
        printf("Best Index Size by comparisons: %zu\nBest Index Size by time: %zu\n",sizes[bestc],sizes[bestt]);
    }
    puts("All search ranges, duplicates and misses: PASS");
    for(j=0;j<MCOUNT;++j)free(tables[j]);free(a);return 0;
}
