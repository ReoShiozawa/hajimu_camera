#pragma once
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>

namespace devices {
using List=std::map<int,std::string>;
inline int indexOf(const std::string& s){
    if(s.empty() || s.size()>3 || s.find_first_not_of("0123456789")!=std::string::npos) return -1;
    int i=std::stoi(s);
    return i<255?i:-1;
}
inline List linuxVideo(const std::filesystem::path& root){
    List result;
    if(!std::filesystem::exists(root)) return result;
    for(auto& entry:std::filesystem::directory_iterator(root)){
        auto node=entry.path().filename().string();
        if(node.compare(0,5,"video")) continue;
        int id=indexOf(node.substr(5));
        if(id<0) continue;
        std::ifstream input(entry.path()/"name");
        std::string name;
        if(std::getline(input,name) && !name.empty()) result[id]=name;
    }
    return result;
}
// FFmpeg lists inputs on stderr and normally exits nonzero after enumeration.
inline List parse(const std::string& log,bool dshow){
    List result;
    bool recognized=false,video=false;
    std::istringstream lines(log);
    std::string line;
    while(std::getline(lines,line)){
        if(!line.empty() && line.back()=='\r') line.pop_back();
        auto prefix=line.find("] ");
        if(prefix==std::string::npos) continue;
        auto item=line.substr(prefix+2);
        if(dshow){
            if(line.compare(0,7,"[dshow ")) continue;
            if(item.find("Could not enumerate video devices")!=std::string::npos ||
               item.find("(audio)")!=std::string::npos) recognized=true;
            auto end=item.rfind("\" (video)");
            if(end==std::string::npos || end<2 || item[0]!='"') continue;
            recognized=true;
            if(result.size()<255) result.emplace(int(result.size()),item.substr(1,end-1));
        }else{
            if(item=="AVFoundation video devices:"){recognized=video=true;continue;}
            if(item=="AVFoundation audio devices:") break;
            if(!video || item.empty() || item[0]!='[') continue;
            auto end=item.find("] ");
            if(end==std::string::npos) continue;
            int id=indexOf(item.substr(1,end-1));
            auto name=item.substr(end+2);
            if(id>=0 && !name.empty() && name.compare(0,15,"Capture screen ")) result[id]=name;
        }
    }
    if(!recognized) throw std::runtime_error("機器一覧の取得失敗 / unrecognized device list");
    return result;
}
}
