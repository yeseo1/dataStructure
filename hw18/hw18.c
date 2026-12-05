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
#define STUDENTS 100
#define BATCHES 20
#define PER_BATCH 50000
#if defined(_MSC_VER)
#define NOINLINE __declspec(noinline)
#elif defined(__GNUC__)
#define NOINLINE __attribute__((noinline))
#else
#define NOINLINE
#endif

typedef struct {uint32_t key;Student student;} Record;
typedef struct {Record *slots;unsigned char *used;size_t *density;size_t m,s,capacity,collisions,max_probe;int method;} Table;
static const char *methods[]={"Division","Mid-Square","Folding"};
static size_t hash_key(uint32_t key,size_t m,int method){
    uint64_t value=key;
    if(method==1){
        char digits[32],middle[4];size_t len,start;
        value=(uint64_t)key*key;snprintf(digits,sizeof(digits),"%" PRIu64,value);len=strlen(digits);
        if(len>3){start=(len-3)/2;memcpy(middle,digits+start,3);middle[3]=0;value=strtoull(middle,NULL,10);}
    }else if(method==2){value=0;do{value+=key%1000;key/=1000;}while(key);}
    return (size_t)(value%m);
}
static Table create_table(size_t m,size_t s,int method){
    Table t;memset(&t,0,sizeof(t));t.m=m;t.s=s;t.capacity=m*s;t.method=method;
    t.slots=allocate(t.capacity*sizeof(Record));t.used=calloc(t.capacity,1);t.density=calloc(m,sizeof(size_t));
    if(!t.used||!t.density){fputs("Allocation failed\n",stderr);exit(1);}return t;
}
static void destroy_table(Table *t){free(t->slots);free(t->used);free(t->density);}
/* 반환값: 1=삽입, 0=중복, -1=가득 참 */
static int insert_record(Table *t,Record value){
    size_t bucket=hash_key(value.key,t->m,t->method),start=bucket*t->s,k;
    for(k=0;k<t->capacity;++k){size_t p=(start+k)%t->capacity;
        if(!t->used[p]){t->used[p]=1;t->slots[p]=value;++t->density[bucket];if(k+1>t->max_probe)t->max_probe=k+1;return 1;}
        if(t->slots[p].key==value.key)return 0;
        ++t->collisions;
    }
    if(t->capacity>t->max_probe)t->max_probe=t->capacity;return -1;
}
static NOINLINE const Record *hash_search(const Table *t,uint32_t key){
    size_t start=hash_key(key,t->m,t->method)*t->s,k;
    for(k=0;k<t->capacity;++k){size_t p=(start+k)%t->capacity;
        if(!t->used[p])return NULL;
        if(t->slots[p].key==key)return &t->slots[p];
    }return NULL;
}
static NOINLINE const Record *binary_search(const Record *a,size_t n,uint32_t key){
    size_t lo=0,hi=n;while(lo<hi){size_t mid=lo+(hi-lo)/2;
        if(a[mid].key==key)return &a[mid];if(a[mid].key<key)lo=mid+1;else hi=mid;
    }return NULL;
}
static int order_id(const void *x,const void *y){uint32_t a=((const Record*)x)->key,b=((const Record*)y)->key;return (a>b)-(a<b);}
static int same_record(const Record *a,const Record *b){
    return a&&b&&a->key==b->key&&!strcmp(a->student.name,b->student.name)&&a->student.korean==b->student.korean&&a->student.english==b->student.english&&a->student.math==b->student.math&&a->student.total==b->student.total;
}
#ifdef _WIN32
static double frequency;
static void init_timer(void){LARGE_INTEGER f;if(!QueryPerformanceFrequency(&f))exit(1);frequency=(double)f.QuadPart;}
static double now_ms(void){LARGE_INTEGER t;QueryPerformanceCounter(&t);return t.QuadPart*1000.0/frequency;}
#else
static void init_timer(void){}
static double now_ms(void){return (double)clock()*1000.0/CLOCKS_PER_SEC;}
#endif
static volatile uint32_t query;
static volatile uint64_t sink;
int main(int argc,char **argv){
    size_t n,i,j;Student *students;Record input[STUDENTS],sorted[STUDENTS];Table prime,nonprime,other[2];
    unsigned seed=20261205U;double times[2]={0,0};uint64_t sums[2]={0,0};int b,turn;
    if(argc>3){fputs("Usage: hw18 [csv] [seed]\n",stderr);return 1;}
    if(argc==3){char *end;unsigned long v;errno=0;v=strtoul(argv[2],&end,10);if(argv[2][0]=='-'||end==argv[2]||*end||errno||v>UINT32_MAX)return 1;seed=(unsigned)v;}
    students=load_csv(argc>1?argv[1]:"dataset.csv",&n);if(!students)return 1;
    if(n!=STUDENTS){fprintf(stderr,"Expected 100 students, got %zu\n",n);free(students);return 1;}
    for(i=0;i<n;++i){char *end;unsigned long long key;errno=0;key=strtoull(students[i].id,&end,10);
        if(students[i].id[0]=='-'||*end||errno||key>UINT32_MAX){fputs("Invalid ID\n",stderr);return 1;}
        input[i].key=(uint32_t)key;input[i].student=students[i];
        for(j=0;j<i;++j)if(input[j].key==input[i].key){fputs("Duplicate student ID\n",stderr);return 1;}
    }free(students);memcpy(sorted,input,sizeof(input));qsort(sorted,n,sizeof(Record),order_id);
    prime=create_table(101,2,0);nonprime=create_table(100,2,0);other[0]=create_table(101,2,1);other[1]=create_table(101,2,2);
    for(i=0;i<n;++i){if(insert_record(&prime,input[i])!=1||insert_record(&nonprime,input[i])!=1||insert_record(&other[0],input[i])!=1||insert_record(&other[1],input[i])!=1)return 2;}
    for(i=0;i<n;++i)if(!same_record(&input[i],hash_search(&prime,input[i].key))||!same_record(&input[i],hash_search(&nonprime,input[i].key))||!same_record(&input[i],hash_search(&other[0],input[i].key))||!same_record(&input[i],hash_search(&other[1],input[i].key))||!same_record(&input[i],binary_search(sorted,n,input[i].key)))return 2;
    puts("Students: 100; all keys and grades verified\n[Experiment 1] Prime vs Non-Prime\nm s Capacity Collisions MaxProbe");
    printf("101 2 202 %zu %zu\n100 2 200 %zu %zu\n",prime.collisions,prime.max_probe,nonprime.collisions,nonprime.max_probe);
    puts("\n[Experiment 2] m=101 s=2 capacity=202\nMethod Collisions MaxProbe UsedHomeBuckets MaxHomeKeys");
    for(i=0;i<3;++i){Table *t=i?&other[i-1]:&prime;size_t used=0,max=0;for(j=0;j<t->m;++j){if(t->density[j])++used;if(t->density[j]>max)max=t->density[j];}
        printf("%s %zu %zu %zu %zu\n",methods[i],t->collisions,t->max_probe,used,max);
    }
    puts("Bucket Division Mid-Square Folding (home hash counts, before probing)");
    for(j=0;j<101;++j)printf("%zu %zu %zu %zu\n",j,prime.density[j],other[0].density[j],other[1].density[j]);
    srand(seed);i=(size_t)rand()%n;query=input[i].key;init_timer();
    {const Record *r=hash_search(&prime,query),*v=binary_search(sorted,n,query);if(!same_record(r,v))return 2;
        printf("\nSelected seed: %u; index: %zu\nID: %s | Name: %s | Korean: %d | English: %d | Math: %d | Total: %d\n",seed,i,r->student.id,r->student.name,r->student.korean,r->student.english,r->student.math,r->student.total);
    }
    for(b=0;b<1000;++b){sink=hash_search(&prime,query)->key;sink=binary_search(sorted,n,query)->key;}
    for(b=0;b<BATCHES;++b)for(turn=0;turn<2;++turn){int method=(turn+b)%2,k;uint64_t sum=0;double start=now_ms();
        for(k=0;k<PER_BATCH;++k){const Record *r=method?binary_search(sorted,n,query):hash_search(&prime,query);if(!r)return 2;sum+=r->key;}
        times[method]+=now_ms()-start;sums[method]+=sum;sink=sum;
    }
    if(sums[0]!=sums[1]||sums[0]!=(uint64_t)query*BATCHES*PER_BATCH)return 2;
    printf("\n[Experiment 3] Division m=101 s=2; Searches: %d\nMethod TotalTime(ms) AverageTime(ns)\nHash %.6f %.6f\nBinary %.6f %.6f\n",BATCHES*PER_BATCH,times[0],times[0]*1e6/(BATCHES*PER_BATCH),times[1],times[1]*1e6/(BATCHES*PER_BATCH));
    puts("All experiments: PASS");destroy_table(&prime);destroy_table(&nonprime);destroy_table(&other[0]);destroy_table(&other[1]);return 0;
}

