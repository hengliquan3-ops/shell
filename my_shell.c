#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <errno.h>
#include <signal.h>

#define COLOR_GREEN "\033[1;32m"
#define COLOR_RESET "\033[0m"
#define MAX_ARGS 64
#define MAX_CMDS 32

char *prev_dir=NULL;//保存上次工作目录

//重定向结构体
typedef struct{
    char*in_file;//<后米纳的文件名
    char*out_file;//>或>>后面的文件名
    int out_append;//0：>覆盖;1:>>追加
}RedirectInfo;

//管道
typedef struct{
    char *argv[MAX_ARGS];
    int argc;
    RedirectInfo redir;
}SimpleCommand;

//信号处理
void sigchld_handler(int sig){
    (void)sig;
    int saved_errno=errno;
    while(waitpid(-1,NULL,WNOHANG)>0){
        ;
    }
    errno=saved_errno;
}

void setup_signals(void){
    if(signal(SIGINT,SIG_IGN)==SIG_ERR){
        perror("signal SIGINT");
        exit(EXIT_FAILURE);
    }
    if(signal(SIGQUIT,SIG_IGN)==SIG_ERR){
        perror("signal SIGQUIT");
        exit(EXIT_FAILURE);
    }
    struct sigaction sa;
    memset(&sa,0,sizeof(sa));
    sa.sa_handler=sigchld_handler;
    if(sigemptyset(&sa.sa_mask)==-1){
        perror("sigemptyest");
        exit(EXIT_FAILURE);
    }
    sa.sa_flags=SA_RESTART;
    if(sigaction(SIGCHLD,&sa,NULL)){
        perror("sigaction SIGCHLD");
        exit(EXIT_FAILURE);
    }
}

//处理内建命令
void handle_cd(int argc,char*argv[]){
    if(argc>2){
        fprintf(stderr,"cd:too much arguments\n");
        return;
    }
    const char*target=NULL;
    int should_print=0;
    if(argc==1){
        target=getenv("HOME");
        if(target==NULL){
            fprintf(stderr,"cd:HOME not set\n");
            return;
        }
    }else if(strcmp(argv[1],"-")==0){//cd-返回上一级目录
        if(prev_dir==NULL){
            fprintf(stderr,"cd:OLDPWD not set\n");
            return;
        }
        target=prev_dir;
        should_print=1;
    }else{
            target=argv[1];
        }
    
    //保存当前目录
    char*curr_dir=getcwd(NULL,0);
    if(curr_dir==NULL){
        perror("getcwd");
        return;
    }

    //zhixingqiehuan
    if(chdir(target)==-1){
        perror("cd");
        free(curr_dir);
        return;
    }
    if(should_print){
        printf("%s\n",target);
    }
    free(prev_dir);
    prev_dir=curr_dir;
}

//重定向的应用
void apply_one_redirect(const char*file,int is_input,int append){
    if(is_input){
        int fd=open(file,O_RDONLY);
        if(fd<0){
            perror(file);
            _exit(EXIT_FAILURE);
        }
        if(fd!=STDIN_FILENO){
            if(dup2(fd,STDIN_FILENO)<0){
                perror("dup2 stdin");
                close(fd);
                _exit(EXIT_FAILURE);
            }
            close(fd);
        }
    }else{
        int flags=O_WRONLY|O_CREAT|(append?O_APPEND:O_TRUNC);
        int fd=open(file,flags,0644);
        if(fd<0){
        perror(file);
        _exit(EXIT_FAILURE);
        }
        if(fd!=STDOUT_FILENO){
        if(dup2(fd,STDOUT_FILENO)<0){
            perror("dup2 stdout");
            close(fd);
            _exit(EXIT_FAILURE);
        }
        close(fd);
    }
  }
}

//判断能否作为文件名
int is_redirect_filename(const char*token){
    return token!=NULL&&strcmp(token,"<")!=0&&strcmp(token,">")!=0&&strcmp(token,">>")!=0&&strcmp(token,"&")!=0;
}

//解析单段命令
int prase_simple_command(char*seg,SimpleCommand*cmd){
    cmd->argc=0;
    cmd->redir.in_file=NULL;
    cmd->redir.out_file=NULL;
    cmd->redir.out_append=0;

    char*token=strtok(seg," \t\n");
    while(token!=NULL){
        if(strcmp(token,"<")==0){
            char *file=strtok(NULL," \t\n");
            if(!is_redirect_filename(file)){
                fprintf(stderr,"syntax error: excepted filename after <\n");
                return 0;
            }
            cmd->redir.in_file = file;
        }else if(strcmp(token,">")==0){
            char *file=strtok(NULL," \t\n");
            if(!is_redirect_filename(file)){
                fprintf(stderr,"syntax error: excepted filename after >\n");
                return 0;
            }
            cmd->redir.out_file = file;
            cmd->redir.out_append=0;
        }else if(strcmp(token,">>")==0){
            char *file=strtok(NULL," \t\n");
            if(!is_redirect_filename(file)){
                fprintf(stderr,"syntax error: excepted filename after >>\n");
                return 0;
            }
            cmd->redir.out_file = file;
            cmd->redir.out_append=1;
        }
        else{
            if(cmd->argc>=MAX_ARGS-1){
               fprintf(stderr,"syntax error: too many arguments\n");
               return 0;
            }
            cmd->argv[cmd->argc++]=token;
    }
    token=strtok(NULL," \t\n");
  }
  cmd->argv[cmd->argc]=NULL;
  return cmd->argc>0;
}

//前台等待辅助
void wait_foreground(pid_t pid){
    int status;
    while(waitpid(pid,&status,0)==-1){
        if(errno!=EINTR){
            break;
        }
    }
}

//检查每一段管道中是否都有内容
int check_pipe_syntax(const char*line){
    int has_content=0;

    for(size_t i=0;line[i]!='\0';i++){
        if(line[i]=='|'){
            if(!has_content){
                fprintf(stderr,"syntax error near unexpected token '|'\n");
                return 0;
            }
            has_content=0;
        }else if(line[i]!=' '&&line[i]!='\t'&&line[i]!='\n'){
            has_content=1;
        }
    }
    if(!has_content){
        fprintf(stderr,"syntax error near unexpected token '|'\n");
        return 0;
    }
    return 1;
}

//执行
void execute_command(char*line){
    int background=0;
    size_t len=strlen(line);
    while(len>0&&(line[len-1]==' '||line[len-1]=='\t')){
        line[--len]='\0';

    }

    if(len>0&&line[len-1]=='&'){
        background=1;
        line[--len]='\0';
        while(len>0&&(line[len-1]==' '||line[len-1]=='\t')){
            line[--len]='\0';
        }
    }

    if(len==0){
        return;
    }
    
    if(!check_pipe_syntax(line)){
        return;
    }
    SimpleCommand cmds[MAX_CMDS];
    int cmd_count=0;

    char *saveptr=NULL;
    char *seg=strtok_r(line,"|",&saveptr);
    while(seg!=NULL){
        if(cmd_count>=MAX_CMDS){
            fprintf(stderr,"too much pipe commands\n");
            return;
        }
        if(!prase_simple_command(seg,&cmds[cmd_count])){//空语段，语法错
            return;
        }
        cmd_count++;
        seg=strtok_r(NULL,"|",&saveptr);
    }
    if(cmd_count==0)return;
    
    //处理cd
    if(cmd_count==1){
    SimpleCommand*c=&cmds[0];
    if(strcmp(c->argv[0],"cd")==0){
        handle_cd(c->argc,c->argv);
        return;
    }
    
    //创建子进程
    pid_t pid=fork();
    //子进程的处理
    if(pid<0){
        perror("fork");
        return;
    }
    if(pid==0){
        if(!background){
            signal(SIGINT,SIG_DFL);
            signal(SIGQUIT,SIG_DFL);
        }
        if(c->redir.in_file){
            apply_one_redirect(c->redir.in_file,1,0);
        }else if(background){
            apply_one_redirect("/dev/null",1,0);
        }
        if(c->redir.out_file){
            apply_one_redirect(c->redir.out_file,0,c->redir.out_append);
            
        }
        execvp(c->argv[0],c->argv);
        perror("super_shell execution failed");
        _exit(EXIT_FAILURE);
    }
    
    if(!background){
        wait_foreground(pid);
    }
    return;
}
    int in_fd=STDIN_FILENO;
    pid_t pids[MAX_CMDS];
    int pids_count=0;
    for(int i=0;i<cmd_count;i++){
        int pipefd[2]={-1,-1};
        int out_fd=STDOUT_FILENO;

        if(i<cmd_count-1){
            if(pipe(pipefd)<0){
                perror("pipe");
                if(in_fd!=STDIN_FILENO&&in_fd!=-1){
                    close(in_fd);
                }
                if(!background){
                    for(int j=0;j<pids_count;j++){
                        wait_foreground(pids[j]);
                    }
                }
                return;
            }
            out_fd=pipefd[1];

        }

        //子进程
        pid_t pid=fork();
        if(pid<0){
            perror("fork");
            if(pipefd[0]!=-1)close(pipefd[0]);
            if(pipefd[1]!=-1)close(pipefd[1]);
            if(in_fd!=STDIN_FILENO && in_fd!=-1)close(in_fd);
            if(!background){
                for(int j=0;j<pids_count;j++)wait_foreground(pids[j]);
            }
            return;
        }
        if(pid==0){
            if(!background){
            signal(SIGINT,SIG_DFL);
            signal(SIGQUIT,SIG_DFL);
        }
            if(i==0){
                if(cmds[i].redir.in_file){
                    apply_one_redirect(cmds[i].redir.in_file,1,0);
                }
                else if(background){
                    apply_one_redirect("/dev/null",1,0);
                }
            }
            else{
                if(in_fd!=STDIN_FILENO&&in_fd!=-1){
                    if(dup2(in_fd,STDIN_FILENO)==-1){
                        perror("dup2 stdin");
                        _exit(EXIT_FAILURE);
                    }
                }
            }
            if(i<cmd_count-1){
                if(dup2(out_fd,STDOUT_FILENO)==-1){
                        perror("dup2 stdout");
                        _exit(EXIT_FAILURE);
                    }
            }else{
                if(cmds[i].redir.out_file){
                    apply_one_redirect(cmds[i].redir.out_file,0,cmds[i].redir.out_append);
                }
            }
        if(pipefd[0]!=-1)close(pipefd[0]);
        if(pipefd[1]!=-1)close(pipefd[1]);
        if(in_fd!=STDIN_FILENO&&in_fd!=-1)close(in_fd);

        execvp(cmds[i].argv[0],cmds[i].argv);
        perror("super_shell execution failed");
        _exit(EXIT_FAILURE);
        }
        //父进程
        pids[pids_count++]=pid;
        if(pipefd[1]!=-1)close(pipefd[1]);
        if(in_fd!=STDIN_FILENO&&in_fd!=-1)close(in_fd);
        if(i<cmd_count-1)in_fd=pipefd[0];
        else{
            in_fd=-1;
        }
    }
    if (in_fd != STDIN_FILENO&&in_fd!=-1)close(in_fd);

    if(!background){
    for (int i=0;i<pids_count;i++) {
        wait_foreground(pids[i]);
    }
    }
}


int main(){
    setup_signals();

    char *line=NULL;
    size_t bufsize=0;
    ssize_t nread;

    while(1){
        printf(COLOR_GREEN"[xxx@super-shell]$ "COLOR_RESET);
        fflush(stdout);//刷新缓冲区
        
        errno=0;

        //读取
        nread=getline(&line,&bufsize,stdin);

        //nread读取EFO时为-1,处理错误
        if(nread==-1){
            if(errno==EINTR){
                clearerr(stdin);
                continue;
            }
            printf("\n");
            break;
        }

        //因为切割字符串时，‘\n’会出乱子，所以要将他们处理掉
        if(nread>0&&line[nread-1]=='\n'){
            line[nread-1]='\0';
        }

        if(strlen(line)==0){
            continue;
        }

        //如果输入exit，那就要结束拉
        if(strcmp(line,"exit")==0){
            break;
        }

        //调用执行函数
        execute_command(line);
    }
    free(line);
    free(prev_dir);
    return 0;

}