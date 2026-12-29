#define PACKAGE_VERSION "0.3.0"
#ifndef _WIN32
#include <spawn.h>
#include <poll.h>
#include <fcntl.h>
#include <sys/wait.h>
#include <signal.h>
#include <unistd.h>
#include <sys/stat.h>
extern char **environ;
#endif
#include "common.hpp"
#include "output.hpp"
#include "devices.hpp"
#include <random>
#include <array>
#include <chrono>
// FFmpegの中間出力をユーザーの保存先と分離する。失敗した撮影は公開しない。
struct Staging {
    fs::path directory, frame, checksums;
    explicit Staging(bool video=false){
        auto root=fs::absolute(fs::temp_directory_path());
        random_device random;
        for(int i=0;i<32;i++){
            ostringstream name;
            name<<"hajimu-camera-"<<hex<<random()<<'-'<<random()<<'-'<<random()<<'-'<<random();
            auto candidate=root/name.str();
            auto file=candidate/(video?"clip.mp4":"frame.png");
            auto report=candidate/"frames.crc";
#ifdef _WIN32
            bool made=CreateDirectoryW(candidate.c_str(),nullptr);
            if(!made && GetLastError()!=ERROR_ALREADY_EXISTS) break;
#else
            bool made=::mkdir(candidate.c_str(),0700)==0;
            if(!made && errno!=EEXIST) break;
#endif
            if(made){
                directory=std::move(candidate);
                frame=std::move(file);
                checksums=std::move(report);
                return;
            }
        }
        throw runtime_error("撮影用の一時フォルダーを作成できません");
    }
    ~Staging(){
        error_code ec;
        fs::remove(frame,ec);
        fs::remove(checksums,ec);
        fs::remove(directory,ec);
    }
};
static Value publishFrame(const fs::path& frame,const string& path,bool video=false){
    ifstream input(frame,ios::binary|ios::ate);
    auto size=input.tellg();
    check(size>=20,"出力が生成されませんでした");
    if(video){
        char type[4];
        input.seekg(4);input.read(type,4);
        check(input && !memcmp(type,"ftyp",4),"MP4が不正です");
    }else{
        char signature[8],end[12];
        input.seekg(0);input.read(signature,sizeof(signature));
        input.seekg(-12,ios::end);input.read(end,sizeof(end));
        static const unsigned char iend[]={0,0,0,0,73,69,78,68,174,66,96,130};
        check(input && !memcmp(signature,"\x89PNG\r\n\x1a\n",8) && !memcmp(end,iend,12),"PNGが完了しませんでした");
    }
    input.seekg(0);
    Output dest(path);
    array<char,64*1024> chunk;
    while(input){
        input.read(chunk.data(),chunk.size());
        if(input.gcount()>0) dest.append(chunk.data(),size_t(input.gcount()));
    }
    check(input.eof() && !input.bad(),"出力の読み込みに失敗しました");
    return dest.finish(false); // 最終段階でも上書きを許さない。
}
static vector<string> inputArgs(const Value& source){
#ifdef _WIN32
    bool named=source.type==VALUE_STRING;
    int device=named?-1:integer(source,255,255);
#else
    int device=integer(source,0,255);
#endif
    // シェルは介さず、入力機器と出力形式を固定する。
    vector<string> args={"ffmpeg","-nostdin","-loglevel","error","-n","-f"};
    if(device==255) args.insert(args.end(),{"lavfi","-i","testsrc=size=320x240"});
#ifdef _WIN32
    else args.insert(args.end(),{"dshow","-i","video="+str(source)});
#elif defined(__APPLE__)
    else args.insert(args.end(),{"avfoundation","-i",to_string(device)+":none"});
#else
    else args.insert(args.end(),{"v4l2","-i","/dev/video"+to_string(device)});
#endif
    return args;
}
static string fitFilter(int w,int h){
    string width=to_string(w),height=to_string(h);
    return "scale="+width+":"+height+
        ":force_original_aspect_ratio=decrease,pad="+width+":"+height+":(ow-iw)/2:(oh-ih)/2,setsar=1";
}
#ifdef _WIN32
static HANDLE launch(vector<string>& args,HANDLE output=nullptr,bool listing=false){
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
    STARTUPINFOEXW info{};
    auto& startup=info.StartupInfo;
    startup.cb=output?sizeof(info):sizeof(startup);
    PROCESS_INFORMATION p{};
    vector<unsigned char> attributes;
    HANDLE inherited[2]={output,nullptr};
    if(output){
        // Do not pass unrelated inheritable handles from the interpreter.
        SIZE_T size=0;
        InitializeProcThreadAttributeList(nullptr,1,0,&size);
        attributes.resize(size);
        info.lpAttributeList=reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributes.data());
        check(InitializeProcThreadAttributeList(info.lpAttributeList,1,0,&size),"起動設定失敗");
        SECURITY_ATTRIBUTES sa{sizeof(sa),nullptr,TRUE};
        inherited[1]=CreateFileW(L"NUL",GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,
                                 &sa,OPEN_EXISTING,0,nullptr);
        if(inherited[1]==INVALID_HANDLE_VALUE ||
           !UpdateProcThreadAttribute(info.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                      inherited,sizeof(inherited),nullptr,nullptr)){
            if(inherited[1]!=INVALID_HANDLE_VALUE) CloseHandle(inherited[1]);
            DeleteProcThreadAttributeList(info.lpAttributeList);
            throw runtime_error("パイプ設定失敗");
        }
        startup.dwFlags=STARTF_USESTDHANDLES;
        startup.hStdOutput=listing?inherited[1]:output;
        startup.hStdError=listing?output:inherited[1];
        startup.hStdInput=inherited[1];
    }
    BOOL ok=CreateProcessW(binary,command.data(),nullptr,nullptr,output!=nullptr,
                           CREATE_NO_WINDOW|(output?EXTENDED_STARTUPINFO_PRESENT:0),nullptr,nullptr,&startup,&p);
    if(output){
        CloseHandle(inherited[1]);
        DeleteProcThreadAttributeList(info.lpAttributeList);
    }
    check(ok,"撮影開始失敗");
    CloseHandle(p.hThread);
    return p.hProcess;
}
#endif
static void runCapture(vector<string>& args,int timeout){
#ifdef _WIN32
    auto process=launch(args);
    auto status=WaitForSingleObject(process,timeout*1000);
    if(status!=WAIT_OBJECT_0 && TerminateProcess(process,1)) WaitForSingleObject(process,INFINITE);
    DWORD code=1;
    GetExitCodeProcess(process,&code);
    CloseHandle(process);
    check(status==WAIT_OBJECT_0 && code==0,"撮影失敗またはタイムアウト");
#else
    vector<char*> argv;
    for(auto& arg:args) argv.push_back(arg.data());
    argv.push_back(nullptr);
    pid_t pid;
    check(posix_spawnp(&pid,"ffmpeg",nullptr,nullptr,argv.data(),environ)==0,"ffmpegが必要です");
    int status;
    auto deadline=chrono::steady_clock::now()+chrono::seconds(timeout);
    while(chrono::steady_clock::now()<deadline){
        auto result=waitpid(pid,&status,WNOHANG);
        if(result==pid){
            check(WIFEXITED(status) && WEXITSTATUS(status)==0,"撮影失敗");
            return;
        }
        check(result>=0 || errno==EINTR,"プロセス待機失敗");
        usleep(50000);
    }
    kill(pid,SIGKILL);
    while(waitpid(pid,&status,0)<0 && errno==EINTR){}
    throw runtime_error("撮影タイムアウト");
#endif
}
static string destination(const Value& value,bool video){
    auto path=str(value);
    auto dest=fs::u8path(path);
    auto ext=dest.extension().u8string();
    for(char& c:ext) c=char(tolower((unsigned char)c));
    check(ext==(video?".mp4":".png"),video?"MP4の保存先を指定してください":"PNGの保存先を指定してください");
    check(!fs::exists(fs::symlink_status(dest)),"保存先がすでに存在します");
    check(!dest.has_parent_path() || fs::is_directory(dest.parent_path()),"保存先フォルダーがありません");
    return path;
}
static Value capture(int argc,Args a){
    auto args=inputArgs(a[0]);
    auto path=destination(a[1],false);
    Staging staging;
    if(argc==4) args.insert(args.end(),{"-vf",fitFilter(integer(a[2],1,4096),integer(a[3],1,4096))});
    args.insert(args.end(),{"-frames:v","1","-threads","1","-update","1",staging.frame.u8string()});
    runCapture(args,10);
    return publishFrame(staging.frame,path);
}
static Value recordVideo(int argc,Args a){
    auto args=inputArgs(a[0]);
    auto path=destination(a[1],true);
    int seconds=integer(a[2],1,60);
    int w=argc==6?integer(a[3],2,1920):640;
    int h=argc==6?integer(a[4],2,1080):480;
    int fps=argc==6?integer(a[5],1,60):25;
    check(w%2==0 && h%2==0,"動画の幅と高さは偶数で指定してください");
    int frames=seconds*fps;
    Staging staging(true);
    auto file=staging.frame.u8string();
    args.insert(args.end(),{"-map","0:v:0","-an","-vf","setpts=PTS-STARTPTS,fps="+to_string(fps)+","+fitFilter(w,h),
        "-frames:v",to_string(frames),"-t",to_string(seconds),"-threads","2","-c:v","mpeg4",
        "-pix_fmt","yuv420p","-q:v","4","-fs","268435456","-f","mp4",file});
    runCapture(args,seconds+10);
    check(fs::is_regular_file(fs::symlink_status(staging.frame)) &&
          fs::file_size(staging.frame)<=268435456,"録画サイズが上限を超えました");

    // A disconnected input can still yield a finalized, short MP4 and exit 0.
    // Count decoded frames, not the container's declared duration.
    vector<string> verify={"ffmpeg","-nostdin","-loglevel","error","-xerror","-n",
        "-protocol_whitelist","file","-f","mov","-i",file,"-map","0:v:0","-an",
        "-fps_mode","passthrough","-threads","1","-f","framecrc",staging.checksums.u8string()};
    runCapture(verify,seconds+10);
    ifstream report(staging.checksums);
    string line;
    int decoded=0;
    while(getline(report,line)){
        if(!line.empty() && line[0]!='#') ++decoded;
    }
    check(report.eof() && !report.bad() && decoded==frames,"録画フレーム数が不正です / incomplete recording");
    return publishFrame(staging.frame,path,true);
}
// Keep a single FFmpeg process per stream. Pipe backpressure bounds queued data.
struct Stream {
    vector<unsigned char> frame;
#ifdef _WIN32
    HANDLE reader=nullptr,process=nullptr;
    void start(vector<string>& args,bool listing=false){
        SECURITY_ATTRIBUTES sa{sizeof(sa),nullptr,TRUE};
        HANDLE writer;
        check(CreatePipe(&reader,&writer,&sa,0),"パイプ作成失敗");
        try {
            check(SetHandleInformation(reader,HANDLE_FLAG_INHERIT,0),"パイプ設定失敗");
            process=launch(args,writer,listing);
        }catch(...){CloseHandle(writer);throw;}
        CloseHandle(writer);
    }
    ~Stream(){
        if(process){
            if(WaitForSingleObject(process,0)==WAIT_TIMEOUT && TerminateProcess(process,1))
                WaitForSingleObject(process,INFINITE);
            CloseHandle(process);
        }
        if(reader) CloseHandle(reader);
    }
    size_t receive(unsigned char* out,size_t n,int ms){
        DWORD available=0,got=0;
        if(!PeekNamedPipe(reader,nullptr,0,nullptr,&available,nullptr)){
            if(GetLastError()==ERROR_BROKEN_PIPE) return eof;
            throw runtime_error("パイプ読込失敗");
        }
        if(!available){Sleep(min(ms,5));return 0;}
        check(ReadFile(reader,out,min(DWORD(n),available),&got,nullptr) && got,"映像読込失敗");
        return got;
    }
#else
    int reader=-1;
    pid_t pid=-1;
    void start(vector<string>& args,bool listing=false){
        vector<char*> argv;
        for(auto& arg:args) argv.push_back(arg.data());
        argv.push_back(nullptr);
        int fds[2];
        check(pipe(fds)==0,"パイプ作成失敗");
        reader=fds[0];
        posix_spawn_file_actions_t actions;
        int rc=posix_spawn_file_actions_init(&actions);
        if(!rc){
            pid_t child;
            if(fcntl(reader,F_SETFD,FD_CLOEXEC)<0) rc=errno;
            if(!rc) rc=posix_spawn_file_actions_addclose(&actions,reader);
            int dest=listing?STDERR_FILENO:STDOUT_FILENO;
            if(!rc) rc=posix_spawn_file_actions_adddup2(&actions,fds[1],dest);
            if(!rc && fds[1]!=dest) rc=posix_spawn_file_actions_addclose(&actions,fds[1]);
            if(!rc) rc=posix_spawnp(&child,"ffmpeg",&actions,nullptr,argv.data(),environ);
            if(!rc) pid=child;
            posix_spawn_file_actions_destroy(&actions);
        }
        close(fds[1]);
        check(!rc,"ffmpegの起動失敗");
    }
    ~Stream(){
        // Stop the producer before closing the pipe to avoid spurious EPIPE errors.
        if(pid>0) stop();
        if(reader>=0) close(reader);
    }
    void stop(){
        int status;
        pid_t result;
        do {result=waitpid(pid,&status,WNOHANG);} while(result<0 && errno==EINTR);
        if(result==0){
            kill(pid,SIGKILL);
            while(waitpid(pid,&status,0)<0 && errno==EINTR){}
        }
    }
    size_t receive(unsigned char* out,size_t n,int ms){
        pollfd fd{reader,POLLIN,0};
        int rc=poll(&fd,1,ms);
        if(!rc || (rc<0 && errno==EINTR)) return 0;
        if(rc<0) throw runtime_error("映像待機失敗");
        auto got=read(reader,out,n);
        if(got<0 && errno==EINTR) return 0;
        if(!got) return eof;
        if(got<0) throw runtime_error("パイプ読込失敗");
        return size_t(got);
    }
#endif
    static constexpr size_t eof=SIZE_MAX;
    Value readFrame(){
        using namespace chrono;
        auto deadline=steady_clock::now()+seconds(10);
        size_t offset=0;
        while(offset<frame.size()){
            auto ms=duration_cast<milliseconds>(deadline-steady_clock::now()).count();
            if(ms<=0) throw runtime_error("撮影タイムアウト / frame timeout");
            auto n=receive(frame.data()+offset,frame.size()-offset,int(ms));
            if(n==eof) throw runtime_error("映像が終了しました / incomplete frame");
            offset+=n;
        }
        return byteVector(frame.data(),frame.size());
    }
};
static Value listDevices(int,Args){
#if defined(__APPLE__) || defined(_WIN32)
#ifdef _WIN32
    constexpr bool dshow=true;
#else
    constexpr bool dshow=false;
#endif
    vector<string> args={"ffmpeg","-nostdin","-hide_banner","-f",dshow?"dshow":"avfoundation",
                         "-list_devices","true","-i",dshow?"dummy":""};
    Stream probe;
    probe.start(args,true);
    string log;
    unsigned char chunk[4096];
    using namespace chrono;
    auto deadline=steady_clock::now()+seconds(10);
    for(;;){
        auto ms=duration_cast<milliseconds>(deadline-steady_clock::now()).count();
        check(ms>0,"機器一覧タイムアウト");
        auto n=probe.receive(chunk,sizeof(chunk),int(ms));
        if(n==Stream::eof) break;
        check(log.size()+n<=1048576,"機器一覧が大きすぎます");
        log.append(reinterpret_cast<char*>(chunk),n);
    }
    auto found=devices::parse(log,dshow);
#else
    auto found=devices::linuxVideo("/sys/class/video4linux");
#endif
    Value result=hajimu_array();
    for(auto& entry:found){
        Value row=hajimu_array();
#ifdef _WIN32
        hajimu_array_push(&row,textValue(entry.second));
#else
        hajimu_array_push(&row,hajimu_number(entry.first));
#endif
        hajimu_array_push(&row,textValue(entry.second));
        hajimu_array_push(&result,row);
    }
    return result;
}
static Handles<unique_ptr<Stream>> streams;
static Value openStream(int,Args a){
    auto args=inputArgs(a[0]);
    int w=integer(a[1],1,4096),h=integer(a[2],1,4096),fps=integer(a[3],1,60);
    check(w*h<=16000000 && streams.objects.size()<8,"映像サイズまたは同時撮影数が上限です");
    args.insert(args.end(),{"-vf","fps="+to_string(fps)+",format=rgba,"+fitFilter(w,h),
        "-an","-threads","1","-pix_fmt","rgba","-f","rawvideo","pipe:1"});
    auto stream=make_unique<Stream>();
    stream->frame.resize(size_t(w)*h*4);
    stream->start(args);
    return streams.add(std::move(stream));
}
static Value readFrame(int,Args a){
    auto& stream=streams.get(a[0]);
    try {return stream->readFrame();}
    catch(...){
        // A partial frame cannot be resumed at a known boundary.
        streams.close(a[0]);
        throw;
    }
}
static Value closeStream(int,Args a){return streams.close(a[0]);}
PLUGIN("hajimu_camera",API("指定撮影","capture_fit",capture,4),API("撮影","capture",capture,2),
    API("録画","record",recordVideo,3),API("指定録画","record_fit",recordVideo,6),
    API("カメラ一覧","list_devices",listDevices,0),
    API("開始","open",openStream,4),API("次フレーム","read_frame",readFrame,1),
    API("閉じる","close",closeStream,1))
