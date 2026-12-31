#include "studio/remoteplay/ProfileStore.h"
#include "studio/base/SecretStore.h"
#include <windows.h>
#include <stdexcept>
#include <algorithm>
#include <cstring>
#include <fstream>
#include <vector>
namespace studio::remoteplay {
std::filesystem::path profileDirectory(){
    constexpr auto overrideName=L"STUDIO_REMOTEPLAY_PROFILE_DIR";
    const DWORD size=GetEnvironmentVariableW(overrideName,nullptr,0);
    if(size){
        if(size>32768)throw std::runtime_error("Remote Play profile override is too long");
        std::wstring value(size,L'\0');
        const DWORD written=GetEnvironmentVariableW(overrideName,value.data(),size);
        if(!written||written>=size)throw std::runtime_error("Cannot read Remote Play profile override");
        value.resize(written);
        std::filesystem::path result(value);
        if(!result.is_absolute())throw std::runtime_error("Remote Play profile override must be absolute");
        return result.lexically_normal();
    }
    return secrets::root()/L"remoteplay";
}
ProfileMigration migrateProfiles(const std::filesystem::path& legacyRoot){
    return migrateProfilesTo(legacyRoot,profileDirectory());
}
ProfileMigration migrateProfilesTo(const std::filesystem::path& legacyRoot,const std::filesystem::path& destination){
    ProfileMigration report;
    auto migrate=[&](const std::filesystem::path& source){
        std::error_code ec;
        if(!std::filesystem::is_regular_file(source,ec))return;
        auto target=destination/source.filename();
        auto marker=target;marker+=L".migrated";
        if(std::filesystem::exists(marker,ec))return;
        if(std::filesystem::exists(target,ec)){
            // A previous import may have completed its atomic write before a crash.
            if(loadProfile(target)){std::ofstream migrated(marker,std::ios::binary);migrated<<"1";if(!migrated)++report.failed;}
            else ++report.failed;
            return; // Never overwrite a newer profile.
        }
        auto value=loadProfile(source);
        if(!value||!saveProfile(target,*value)||!loadProfile(target)){++report.failed;return;}
        std::ofstream migrated(marker,std::ios::binary);migrated<<"1";
        if(!migrated){++report.failed;return;}
        ++report.imported; // Keep the original: recovery must remain possible.
    };
    migrate(legacyRoot/L"remoteplay-profile.dat");
    std::error_code ec;unsigned scanned=0;
    for(std::filesystem::directory_iterator it(legacyRoot/L"remoteplay",ec),end;!ec&&it!=end&&scanned<256;it.increment(ec),++scanned){
        auto id=it->path().stem().wstring();
        if(it->path().extension()==L".dat"&&id.size()==32&&std::all_of(id.begin(),id.end(),[](wchar_t c){return(c>=L'0'&&c<=L'9')||(c>=L'a'&&c<=L'f');}))migrate(it->path());
    }
    return report;
}
namespace {
constexpr const wchar_t* kPurpose=L"ps5 pairing";
void append32(std::vector<uint8_t>& b,uint32_t n){for(unsigned i=0;i<4;++i)b.push_back(uint8_t(n>>(8*i)));}
uint32_t read32(const uint8_t* p){return uint32_t(p[0])|(uint32_t(p[1])<<8)|(uint32_t(p[2])<<16)|(uint32_t(p[3])<<24);}
}
bool saveProfile(const std::filesystem::path& path,const NativeConnectRequest& request){
    // This existing schema stores local pairing only. PSN endpoint metadata is
    // managed separately, and bearer tokens must never enter this payload.
    if(request.psn||request.validate())return false;
    if(!request.consoleId.empty()&&(request.consoleId.size()!=12||!std::all_of(request.consoleId.begin(),request.consoleId.end(),[](char c){return(c>='0'&&c<='9')||(c>='a'&&c<='f');})))return false;
    secrets::Bytes plain;
    auto& b=plain.data;b.reserve(1024);b.insert(b.end(),{'V','R','P',2});
    append32(b,uint32_t(request.host.size()));append32(b,request.video.width);append32(b,request.video.height);
    append32(b,request.video.fps);append32(b,request.video.bitrateKbps);append32(b,uint32_t(request.video.codec));
    b.insert(b.end(),request.credentials.accountId.begin(),request.credentials.accountId.end());
    b.insert(b.end(),request.credentials.registrationKey.begin(),request.credentials.registrationKey.end());
    b.insert(b.end(),request.credentials.sessionKey.begin(),request.credentials.sessionKey.end());
    b.insert(b.end(),request.host.begin(),request.host.end());
    b.push_back(request.viewOnly?1:0);
    b.push_back(uint8_t(request.consoleId.size()));
    b.insert(b.end(),request.consoleId.begin(),request.consoleId.end());
    return secrets::writeFile(path,secrets::seal(b,kPurpose));
}
std::optional<NativeConnectRequest> loadProfile(const std::filesystem::path& path,ProfileLoadError* error){
    if(error)*error=ProfileLoadError::Read;
    std::ifstream f(path,std::ios::binary|std::ios::ate);if(!f){std::error_code ec;if(error&&!std::filesystem::exists(path,ec)&&!ec)*error=ProfileLoadError::Missing;return {};}
    const auto size=f.tellg();if(size<=0||size>8192)return {};
    std::vector<uint8_t> encrypted(static_cast<size_t>(size));f.seekg(0);if(!f.read(reinterpret_cast<char*>(encrypted.data()),size))return {};
    const auto plain=secrets::unseal(encrypted,kPurpose);
    if(!plain){if(error)*error=ProfileLoadError::Decrypt;return {};}
    if(error)*error=ProfileLoadError::Format;
    const auto* p=plain->data.data();const auto n=plain->data.size();
    constexpr size_t header=28,credentials=40;
    if(n<header+credentials||std::memcmp(p,"VRP",3)!=0||(p[3]!=1&&p[3]!=2))return {};
    const auto hostSize=read32(p+4);
    const size_t base=header+credentials+hostSize;
    if(hostSize>253||n<base||read32(p+24)>2)return {};
    if(p[3]==1&&n!=base)return {};
    if(p[3]==2&&(n<base+2||p[base]>1||(p[base+1]!=0&&p[base+1]!=12)||n!=base+2+p[base+1]))return {};
    NativeConnectRequest r;r.video.width=read32(p+8);r.video.height=read32(p+12);r.video.fps=read32(p+16);
    r.video.bitrateKbps=read32(p+20);r.video.codec=Codec(read32(p+24));
    std::memcpy(r.credentials.accountId.data(),p+header,8);std::memcpy(r.credentials.registrationKey.data(),p+header+8,16);
    std::memcpy(r.credentials.sessionKey.data(),p+header+24,16);
    r.host.assign(reinterpret_cast<const char*>(p+header+credentials),hostSize);
    if(p[3]==2){
        r.viewOnly=p[base]!=0;r.consoleId.assign(reinterpret_cast<const char*>(p+base+2),p[base+1]);
        if(!std::all_of(r.consoleId.begin(),r.consoleId.end(),[](char c){return(c>='0'&&c<='9')||(c>='a'&&c<='f');}))return {};
    }
    if(!validHost(r.host)||r.video.validate())return {};
    if(error)*error=ProfileLoadError::None;return r;
}
}
