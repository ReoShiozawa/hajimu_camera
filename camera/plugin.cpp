#define PACKAGE_VERSION "0.2.1"
#ifndef _WIN32
#include <spawn.h>
#include <sys/wait.h>
#include <signal.h>
#include <unistd.h>
#include <sys/stat.h>
extern char **environ;
#endif
#include "common.hpp"
#include "output.hpp"
#include <random>
#include <array>
// FFmpegの中間出力をユーザーの保存先と分離する。失敗した撮影は公開しない。
struct Staging {
    fs::path directory, frame;
    Staging(){
        auto root=fs::temp_directory_path();
        random_device random;
        for(int i=0;i<32;i++){
            ostringstream name;
            name<<"hajimu-camera-"<<hex<<random()<<'-'<<random()<<'-'<<random()<<'-'<<random();
            auto candidate=root/name.str();
            auto png=candidate/"frame.png";
#ifdef _WIN32
            bool made=CreateDirectoryW(candidate.c_str(),nullptr);
            if(!made && GetLastError()!=ERROR_ALREADY_EXISTS) break;
#else
            bool made=::mkdir(candidate.c_str(),0700)==0;
            if(!made && errno!=EEXIST) break;
#endif
            if(made){directory=std::move(candidate);frame=std::move(png);return;}
        }
        throw runtime_error("撮影用の一時フォルダーを作成できません");
    }
    ~Staging(){
        error_code ec;
        fs::remove(frame,ec);
        fs::remove(directory,ec);
    }
};
static Value publishFrame(const fs::path& frame,const string& path){
    ifstream input(frame,ios::binary|ios::ate);
    auto size=input.tellg();
    check(size>=20,"PNGが生成されませんでした");
    char signature[8],end[12];
    input.seekg(0);input.read(signature,sizeof(signature));
    input.seekg(-12,ios::end);input.read(end,sizeof(end));
    static const unsigned char iend[]={0,0,0,0,73,69,78,68,174,66,96,130};
    check(input && !memcmp(signature,"\x89PNG\r\n\x1a\n",8) && !memcmp(end,iend,12),"PNGが完了しませんでした");
    input.seekg(0);
    Output dest(path);
    array<char,64*1024> chunk;
    while(input){
        input.read(chunk.data(),chunk.size());
        if(input.gcount()>0) dest.append(chunk.data(),size_t(input.gcount()));
    }
    check(input.eof() && !input.bad(),"PNGの読み込みに失敗しました");
    return dest.finish(false); // 最終段階でも上書きを許さない。
}
static Value capture(int argc,Args a){
#ifdef _WIN32
    bool named=a[0].type==VALUE_STRING;
    int device=named?-1:integer(a[0],255,255);
#else
    int device=integer(a[0],0,255);
#endif
    string path=str(a[1]);
    auto dest=fs::u8path(path);
    auto extension=dest.extension().u8string();
    for(char& c:extension) c=char(tolower((unsigned char)c));
    check(extension==".png","PNGの保存先を指定してください");
    check(!fs::exists(dest),"保存先がすでに存在します");
    Staging staging;
    // シェルは介さず、入力機器と出力形式を固定する。
    vector<string> args={"ffmpeg","-nostdin","-loglevel","error","-n","-f"};
    if(device==255) args.insert(args.end(),{"lavfi","-i","testsrc=size=320x240"});
#ifdef _WIN32
    else args.insert(args.end(),{"dshow","-i","video="+str(a[0])});
#elif defined(__APPLE__)
    else args.insert(args.end(),{"avfoundation","-i",to_string(device)+":none"});
#else
    else args.insert(args.end(),{"v4l2","-i","/dev/video"+to_string(device)});
#endif
    if(argc==4){
        string width=to_string(integer(a[2],1,4096)),height=to_string(integer(a[3],1,4096));
        args.insert(args.end(),{"-vf","scale="+width+":"+height+
            ":force_original_aspect_ratio=decrease,pad="+width+":"+height+":(ow-iw)/2:(oh-ih)/2,setsar=1"});
    }
    args.insert(args.end(),{"-frames:v","1","-threads","1","-update","1",staging.frame.u8string()});
#ifdef _WIN32
    // PATHを明示し、作業フォルダーの同名プログラムを優先しない。
    wchar_t binary[32768];
    auto env=_wgetenv(L"PATH");
    auto count=env?SearchPathW(env,L"ffmpeg.exe",nullptr,32768,binary,nullptr):0;
    check(count && count<32768,"PATHにffmpeg.exeが必要です");
    wstring command;
    for(auto& arg:args){
        check(arg.find('"')==string::npos && !arg.empty() && arg.back()!='\\',"引数が不正です");
        command+=L"\""+filesystem::u8path(arg).wstring()+L"\" ";
    }
    STARTUPINFOW startup{};
    startup.cb=sizeof(startup);
    PROCESS_INFORMATION p{};
    check(CreateProcessW(binary,command.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&startup,&p),"撮影開始失敗");
    CloseHandle(p.hThread);
    auto status=WaitForSingleObject(p.hProcess,10000);
    if(status!=WAIT_OBJECT_0 && TerminateProcess(p.hProcess,1)) WaitForSingleObject(p.hProcess,INFINITE);
    DWORD code=1;
    GetExitCodeProcess(p.hProcess,&code);
    CloseHandle(p.hProcess);
    check(status==WAIT_OBJECT_0 && code==0,"撮影失敗またはタイムアウト");
    return publishFrame(staging.frame,path);
#else
    vector<char*> argv;
    for(auto& arg:args) argv.push_back(arg.data());
    argv.push_back(nullptr);
    pid_t pid;
    check(posix_spawnp(&pid,"ffmpeg",nullptr,nullptr,argv.data(),environ)==0,"ffmpegが必要です");
    int status;
    for(int i=0;i<200;i++){
        auto result=waitpid(pid,&status,WNOHANG);
        if(result==pid){
            check(WIFEXITED(status) && WEXITSTATUS(status)==0,"撮影失敗");
            return publishFrame(staging.frame,path);
        }
        check(result>=0 || errno==EINTR,"プロセス待機失敗");
        usleep(50000);
    }
    kill(pid,SIGKILL);
    while(waitpid(pid,&status,0)<0 && errno==EINTR){}
    throw runtime_error("撮影タイムアウト");
#endif
}
PLUGIN("hajimu_camera",API("指定撮影","capture_fit",capture,4),API("撮影","capture",capture,2))
