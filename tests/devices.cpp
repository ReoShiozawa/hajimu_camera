#include "../camera/devices.hpp"
#include <cassert>

int main(){
    auto mac=devices::parse(
        "[AVFoundation indev @ abc] AVFoundation video devices:\n"
        "[AVFoundation indev @ abc] [2] USB camera\n"
        "[AVFoundation indev @ abc] [3] Capture screen 0\n"
        "[AVFoundation indev @ abc] AVFoundation audio devices:\n"
        "[AVFoundation indev @ abc] [0] Mic\n",false);
    assert(mac.size()==1 && mac.at(2)=="USB camera");
    auto win=devices::parse(
        "[dshow @ abc] \"USB camera\" (video)\r\n"
        "[dshow @ abc]   Alternative name \"alias\"\r\n"
        "[dshow @ abc] \"Mic\" (audio)\r\n",true);
    assert(win.size()==1 && win.at(0)=="USB camera");
    assert(devices::parse("[AVFoundation @ abc] AVFoundation video devices:\n",false).empty());
    bool failed=false;
    try {devices::parse("unavailable",false);}
    catch(const std::runtime_error&){failed=true;}
    assert(failed);
    namespace fs=std::filesystem;
    fs::create_directories("sys/video12");
    fs::create_directories("sys/video255");
    std::ofstream("sys/video12/name")<<"Camera 12\n";
    std::ofstream("sys/video255/name")<<"Reserved\n";
    auto linuxList=devices::linuxVideo("sys");
    assert(linuxList.size()==1 && linuxList.at(12)=="Camera 12");
}
