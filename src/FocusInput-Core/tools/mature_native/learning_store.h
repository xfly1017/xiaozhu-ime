#pragma once
#include <algorithm>
#include <map>
#include <set>
#include <sstream>
#include <random>
#include <functional>
#include <limits>
#include <string_view>
#include <vector>
#ifndef _WIN32
#include <sys/file.h>
#include <fcntl.h>
#endif

// A compact state-based set: per-device counters merge by max, and records
// belong to a deletion epoch. Old offline records cannot resurrect a deletion.
namespace mature::learning {
constexpr size_t MaxBytes = 2 * 1024 * 1024;
constexpr size_t MaxRows = 10000;
// libime PinyinContext::learnWord() refuses a non-custom phrase longer than
// four syllables. Both clients submit the whole composition as one selection,
// so the same threshold is what keeps one-off sentences out of the shared list.
constexpr size_t MaxSharedSyllables = 4;
using Epoch = std::pair<uint64_t, std::string>;
using Key = std::pair<std::string, std::string>;
struct Counter { Epoch epoch; uint64_t count = 0; };
struct Entry { Epoch deleted; std::map<std::string, Counter> devices; };
// A new key may be refused without failing the save that carried it. Callers
// must treat Deferred as "not shared yet", never as an I/O error.
enum class Learn { Updated, Added, Deferred };
inline size_t syllables(std::string_view reading) {
    if (reading.empty()) return 0;
    return static_cast<size_t>(std::count(reading.begin(), reading.end(), '\'')) + 1;
}
inline std::string hex(std::string_view value) {
    constexpr char digits[] = "0123456789abcdef"; std::string out;
    for (unsigned char c : value) { out += digits[c >> 4]; out += digits[c & 15]; }
    return out;
}
inline std::string unhex(std::string_view value) {
    if (value.size() % 2) throw std::invalid_argument("invalid learning text");
    auto digit = [](char c) { if (c >= '0' && c <= '9') return c-'0'; if (c >= 'a' && c <= 'f') return c-'a'+10; throw std::invalid_argument("invalid learning hex"); };
    std::string out;
    for (size_t i=0;i<value.size();i+=2) out += char(digit(value[i])*16+digit(value[i+1]));
    return out;
}
inline bool identifier(const std::string& v) {
    return v.size() == 32 && v.find_first_not_of("0123456789abcdef") == std::string::npos;
}
inline uint64_t number(const std::string& v) {
    if (v.empty() || v.size()>15 || v.find_first_not_of("0123456789")!=std::string::npos) throw std::invalid_argument("invalid learning counter");
    return std::stoull(v);
}
inline void validate(const Key& key) {
    if (key.first.empty() || key.first.size()>128 || key.first.find_first_of("\t\r\n\0",0,4)!=std::string::npos ||
        key.second.empty() || key.second.size()>192 || key.second.front()=='\'' || key.second.back()=='\'' ||
        key.second.find("''")!=std::string::npos || key.second.find_first_not_of("abcdefghijklmnopqrstuvwxyz'")!=std::string::npos)
        throw std::invalid_argument("invalid learned word or reading");
}
struct Document {
    std::map<Key,Entry> entries;
    void merge(const Document& other) {
        for (const auto& [key,source] : other.entries) {
            auto& target=entries[key]; target.deleted=std::max(target.deleted,source.deleted);
            for (const auto& [device,counter] : source.devices) {
                auto& current=target.devices[device];
                if (counter.epoch>current.epoch) current=counter;
                else if (counter.epoch==current.epoch) current.count=std::max(current.count,counter.count);
            }
            for (auto i=target.devices.begin();i!=target.devices.end();) {
                if (i->second.epoch!=target.deleted) i=target.devices.erase(i); else ++i;
            }
        }
        // Capacity is normalized by the caller (compact, then overCapacity()):
        // merging must stay a pure state operation so a rejected merge can be
        // rolled back without touching the stored document.
    }
    bool overCapacity() const { return entries.size()>MaxRows; }
    std::string serialize(bool enforce = true) const {
        std::ostringstream out; out << "focus-mature-learning-v1\n";
        for (const auto& [key,e] : entries) {
            const auto prefix=hex(key.first)+'\t'+key.second+'\t';
            if (e.deleted.first) out << "D\t" << prefix << e.deleted.first << '\t' << e.deleted.second << '\n';
            for (const auto& [device,c] : e.devices) if (c.epoch==e.deleted && c.count)
                out << "W\t" << prefix << c.epoch.first << '\t' << (c.epoch.first?c.epoch.second:"-") << '\t' << device << '\t' << c.count << '\n';
        }
        auto text=out.str(); if(enforce&&text.size()>MaxBytes) throw std::runtime_error("learning capacity reached"); return text;
    }
    static Document parse(const std::string& text) {
        if (text.size()>MaxBytes) throw std::invalid_argument("learning document too large");
        Document result;std::istringstream in(text);std::string line;
        if(!std::getline(in,line)||line!="focus-mature-learning-v1") throw std::invalid_argument("unsupported learning format");
        size_t rows=0;std::set<std::string> seen;
        while(std::getline(in,line)) {
            if(++rows>MaxRows*9 || line.empty()) throw std::invalid_argument("invalid learning rows");
            std::vector<std::string> f;std::istringstream row(line);std::string part;
            while(std::getline(row,part,'\t')) f.push_back(part);
            if(f.empty() || !((f[0]=="D"&&f.size()==5)||(f[0]=="W"&&f.size()==7))) throw std::invalid_argument("invalid learning row");
            Key key{unhex(f[1]),f[2]};validate(key);Epoch epoch{number(f[3]),f[4]};
            if((epoch.first&&!identifier(epoch.second))||(!epoch.first&&epoch.second!="-")) throw std::invalid_argument("invalid learning epoch");
            if(!epoch.first)epoch.second.clear();
            auto& entry=result.entries[key];
            auto id=f[0]+'\t'+f[1]+'\t'+f[2]+(f[0]=="W"?'\t'+f[5]:"");
            if(!seen.insert(id).second)throw std::invalid_argument("duplicate learning row");
            if(f[0]=="D") {if(!epoch.first)throw std::invalid_argument("invalid deletion");entry.deleted=epoch;}
            else {if(!identifier(f[5])||!number(f[6])||number(f[6])>1000000)throw std::invalid_argument("invalid learning device counter");entry.devices[f[5]]={epoch,number(f[6])};}
        }
        if(result.entries.size()>MaxRows)throw std::invalid_argument("learning capacity reached");
        for(const auto& [key,e]:result.entries) for(const auto& [device,c]:e.devices)
            if(c.epoch!=e.deleted)throw std::invalid_argument("learning deletion epoch mismatch");
        return result;
    }
    uint64_t total(const Entry& e) const {uint64_t count=0;for(const auto& [id,c]:e.devices)if(c.epoch==e.deleted)count+=c.count;return count;}
    // Capacity is a property of the document, not of a single call: an existing
    // key is always updatable, and a new key is refused instead of throwing so
    // that one refused word cannot block the whole save.
    Learn learn(const Key& key,const std::string& device,uint64_t count=1,bool allowNew=true) {
        validate(key);
        auto found=entries.find(key);
        if(found==entries.end()) {
            if(!allowNew || entries.size()>=MaxRows) return Learn::Deferred;
            Entry entry; auto& counter=entry.devices[device];
            counter={entry.deleted,std::min<uint64_t>(1000000,count?count:1)};
            entries.emplace(key,std::move(entry));
            return Learn::Added;
        }
        auto& e=found->second;auto& c=e.devices[device];
        if(c.epoch!=e.deleted)c={e.deleted,0};
        c.epoch=e.deleted;c.count=std::min<uint64_t>(1000000,c.count+(count?count:1));
        return Learn::Updated;
    }
    void forget(const Key& key,const std::string& device) {
        validate(key);uint64_t clock=0;for(const auto& [k,e]:entries)clock=std::max(clock,e.deleted.first);
        auto& e=entries[key];e.deleted={clock+1,device};e.devices.clear();
    }
    // Deterministic reclamation: rows that provably carry no cross-device value
    // leave the shared document and are handed back as `quarantine` W rows. The
    // caller stores them locally, so nothing the user typed is destroyed and an
    // older binary can be restored from that copy. Entries with a tombstone or a
    // merged count above one are never touched, and the rule depends only on the
    // document plus the caller's dictionary test, so every upgraded device
    // computes the same result and merge stays convergent.
    size_t compact(const std::function<bool(const Key&,uint64_t)>& evictable,std::string& quarantine,
                   std::vector<Key>* removedKeys=nullptr) {
        size_t removed=0;
        for(auto i=entries.begin();i!=entries.end();) {
            const auto count=total(i->second);
            if(i->second.deleted.first==0 && count<=1 && evictable(i->first,count)) {
                const auto& key=i->first;const auto& e=i->second;
                for(const auto& [device,c]:e.devices) if(c.count)
                    quarantine+="W\t"+hex(key.first)+'\t'+key.second+'\t'+std::to_string(c.epoch.first)+'\t'
                        +(c.epoch.first?c.epoch.second:"-")+'\t'+device+'\t'+std::to_string(c.count)+'\n';
                if(removedKeys)removedKeys->push_back(key);
                i=entries.erase(i);++removed;
            } else ++i;
        }
        return removed;
    }
};
struct FileLock {
#ifdef _WIN32
    HANDLE handle=INVALID_HANDLE_VALUE;OVERLAPPED overlap{};
    explicit FileLock(const std::filesystem::path& path) {
        handle=CreateFileW(path.c_str(),GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(handle==INVALID_HANDLE_VALUE||!LockFileEx(handle,LOCKFILE_EXCLUSIVE_LOCK,0,1,0,&overlap)) {if(handle!=INVALID_HANDLE_VALUE)CloseHandle(handle);throw std::runtime_error("learning lock failed");}
    }
    ~FileLock(){UnlockFileEx(handle,0,1,0,&overlap);CloseHandle(handle);}
#else
    int handle=-1;
    explicit FileLock(const std::filesystem::path& path) {handle=::open(path.c_str(),O_RDWR|O_CREAT,0600);if(handle<0||flock(handle,LOCK_EX)!=0){if(handle>=0)::close(handle);throw std::runtime_error("learning lock failed");}}
    ~FileLock(){flock(handle,LOCK_UN);::close(handle);}
#endif
    FileLock(const FileLock&)=delete;FileLock& operator=(const FileLock&)=delete;
};
inline std::string read(const std::filesystem::path& path) {
    if(!std::filesystem::exists(path))return {};
    if(std::filesystem::file_size(path)>MaxBytes)throw std::runtime_error("learning document too large");
    std::ifstream in(path,std::ios::binary);std::ostringstream out;out<<in.rdbuf();if(!in||!out)throw std::runtime_error("learning read failed");return out.str();
}
inline Document load(const std::filesystem::path& dir) {auto text=read(dir/"words.sync");return text.empty()?Document{}:Document::parse(text);}
inline std::string device(const std::filesystem::path& dir,const std::function<void(const std::filesystem::path&,const std::string&)>& save) {
    auto value=read(dir/"learning-device.id");if(value.empty()) {std::random_device random;for(int i=0;i<16;++i)value+=hex(std::string(1,char(random())));save(dir/"learning-device.id",value);}
    if(!identifier(value))throw std::runtime_error("invalid learning device id");return value;
}
} // namespace mature::learning
