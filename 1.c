#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include<sys/wait.h>

#define COLOR_GREEN "\033[1;32m"
#define COLOR_RESET "\033[0m"
#define MAX_ARGS 64
char*prev_dir;
void handle_cd(int argc,char*argv[]){
    if(argc>2){
        fprintf();
        return;
    }
    const char *target=NULL;
    int should_print=0;
    if(argc==1){
        target=getenv("HOME");
        if(target==NULL){
            fprintf();
            return;
        }   
    }
    else if(strcmp(argv[1],"-")==0){
        if(prev_dir==NULL){
            fprintf();
            return;
        }
        target=prev_dir;
        should_print=1;
    }
    else{
        target=argv[1];
    }
    
    char*curr_dir=getcwd(NULL,0);
    if(curr_dir==NULL){
        perror("");
        return;
    }
    
    if(chdir(curr_dir)==-1){
        perror("");
        free(curr_dir);
        return;
    }
    if(should_print){
        printf("%s\n",curr_dir);
    }
    free(prev_dir);
    prev_dir=curr_dir;

}