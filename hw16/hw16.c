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
static int compare_name(const char *a,const char *b,uint64_t *count){++*count;return strcmp(a,b);}
static void swap_student(Student *a,Student *b){Student t=*a;*a=*b;*b=t;}
/* 동일 이름이 많아도 한 번에 묶는 3-way 퀵 정렬. 작은 구간만 재귀 처리. */
static void quick_sort(Student *a,size_t lo,size_t hi,uint64_t *count){
    while(hi-lo>1){
        size_t mid=lo+(hi-lo)/2,last=hi-1,p,lt=lo,i=lo,gt=hi;
        char pivot[NAME_SIZE];
        if(compare_name(a[lo].name,a[mid].name,count)<0){
            if(compare_name(a[mid].name,a[last].name,count)<0)p=mid;
            else p=compare_name(a[lo].name,a[last].name,count)<0?last:lo;
        }else{
            if(compare_name(a[lo].name,a[last].name,count)<0)p=lo;
            else p=compare_name(a[mid].name,a[last].name,count)<0?last:mid;
        }
        strcpy(pivot,a[p].name);
        while(i<gt){int c=compare_name(a[i].name,pivot,count);
            if(c<0){swap_student(&a[lt],&a[i]);++lt;++i;}
            else if(c>0){--gt;swap_student(&a[i],&a[gt]);}
            else ++i;
        }
        if(lt-lo<hi-gt){quick_sort(a,lo,lt,count);lo=gt;}
        else {quick_sort(a,gt,hi,count);hi=lt;}
    }
}
static size_t sequential(const Student *a,size_t n,const char *key,size_t *hits,uint64_t *count){
    size_t i,k=0;for(i=0;i<n;++i)if(compare_name(key,a[i].name,count)==0)hits[k++]=i;return k;
}
static void binary_range(const Student *a,size_t n,const char *key,size_t *first,size_t *last,uint64_t *count){
    size_t lo=0,hi=n;
    while(lo<hi){size_t mid=lo+(hi-lo)/2;if(compare_name(a[mid].name,key,count)<0)lo=mid+1;else hi=mid;}
    *first=lo;hi=n;
    while(lo<hi){size_t mid=lo+(hi-lo)/2;if(compare_name(a[mid].name,key,count)<=0)lo=mid+1;else hi=mid;}
    *last=lo;
}
static void print_student(const Student *s){
    printf("ID: %s | Name: %s | Gender: %s | Korean: %d | English: %d | Math: %d | Total: %d\n",s->id,s->name,s->gender,s->korean,s->english,s->math,s->total);
}
static void search(const Student *original,const Student *sorted,size_t n,const char *key,size_t *hits,unsigned char *seen,uint64_t *seq,uint64_t *bin){
    size_t k=sequential(original,n,key,hits,seq),first,last,i;
    binary_range(sorted,n,key,&first,&last,bin);
    memset(seen,0,n);for(i=0;i<k;++i)seen[hits[i]]=1;
    if(last-first!=k){fputs("Search mismatch\n",stderr);exit(2);}
    for(i=first;i<last;++i){size_t id=sorted[i].original;if(id>=n||!seen[id]){fputs("Search mismatch\n",stderr);exit(2);}seen[id]=0;}
    printf("Search Name: %s | Matches: %zu | Both methods: PASS\n",key,k);
    if(!k)puts("Not found");
    for(i=0;i<k;++i)print_student(&original[hits[i]]);
}
int main(int argc,char **argv){
    const char *path=argc>1?argv[1]:"dataset.csv";size_t n,i,k,*hits;
    Student *original,*sorted;unsigned char *seen;
    uint64_t sorting=0,seq=0,bin=0,seqs[MAX_K],bins[MAX_K];int crossing=0;
    char (*queries)[NAME_SIZE];
    if(argc>3){fputs("Usage: hw16 [CSV path] [name]\n",stderr);return 1;}
    original=load_csv(path,&n);if(!original)return 1;
    sorted=allocate(n*sizeof(*sorted));memcpy(sorted,original,n*sizeof(*sorted));
    hits=allocate(n*sizeof(*hits));seen=allocate(n);queries=allocate(MAX_K*sizeof(*queries));
    quick_sort(sorted,0,n,&sorting);
    memset(seen,0,n);
    for(i=0;i<n;++i){size_t id=sorted[i].original;
        if(id>=n||seen[id]||(i&&strcmp(sorted[i-1].name,sorted[i].name)>0)){fputs("Sort check failed\n",stderr);return 2;}
        seen[id]=1;
        if(strcmp(original[id].id,sorted[i].id)||strcmp(original[id].name,sorted[i].name)||original[id].total!=sorted[i].total)return 2;
    }
    printf("Students: %zu\nQuick sort comparisons: %" PRIu64 "\nName order: case-sensitive strcmp byte order\n",n,sorting);
    if(argc==3){uint64_t s=0,b=0;search(original,sorted,n,argv[2],hits,seen,&s,&b);printf("Single search: Sequential=%" PRIu64 ", Binary=%" PRIu64 ", Quick+Binary=%" PRIu64 "\n",s,b,sorting+b);}
    /* 고정된 누적 목록: 4회 존재 이름, 1회 부재 이름. */
    for(k=0;k<MAX_K;++k){
        if(k%5!=4)strcpy(queries[k],original[(k*7919)%n].name);
        else {unsigned suffix=(unsigned)k;int exists;
            do{snprintf(queries[k],NAME_SIZE,"__ABSENT_%u__",suffix++);exists=0;
                for(i=0;i<n;++i)if(strcmp(queries[k],original[i].name)==0){exists=1;break;}
            }while(exists);
        }
    }
    puts("\nSearch results (shared results, printed in original CSV order)");
    for(k=0;k<MAX_K;++k){
        printf("\nQuery %zu\n",k+1);search(original,sorted,n,queries[k],hits,seen,&seq,&bin);
        seqs[k]=seq;bins[k]=bin;
        if(!crossing&&sorting+bin<seq)crossing=(int)k+1;
    }
    puts("\nComparison Results\nK Sequential BinarySearchOnly Quick+Binary");
    for(k=1;k<=MAX_K;++k)if(k<=30||k==50||k==100||k==200||k==500||k==1000)
        printf("%zu %" PRIu64 " %" PRIu64 " %" PRIu64 "\n",k,seqs[k-1],bins[k-1],sorting+bins[k-1]);
    if(crossing)printf("First strictly better K: %d\nPrevious: Sequential=%" PRIu64 ", Quick+Binary=%" PRIu64 "\nAt crossing: Sequential=%" PRIu64 ", Quick+Binary=%" PRIu64 "\n",crossing,crossing>1?seqs[crossing-2]:0,sorting+(crossing>1?bins[crossing-2]:0),seqs[crossing-1],sorting+bins[crossing-1]);
    else puts("No crossover within K=1..1000");
    puts("All 1000 search-result checks: PASS");
    free(original);free(sorted);free(hits);free(seen);free(queries);return 0;
}
