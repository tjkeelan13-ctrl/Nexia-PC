// cm_downloader.h -- in-process Steam depot downloader library (no steamclient engine).
//
// Extracted from the proven gh_downloader.cpp so it can be compiled BOTH as the
// standalone gh_downloader.exe and directly into the loader (guest_loader.cpp under
// GH_LAUNCHER) as a callable library: the launcher runs DownloadDepot() on its UI
// thread with a progress callback that draws the D2D progress bar.
//
// Everything lives in namespace ghdl to avoid symbol collisions with the loader.
// The heavy lifting (crypto/protobuf/CM/CDN/manifest/chunk decode) is byte-exact
// validated -- see docs/steam/library-and-downloads.md.
//
// Requires linking: winhttp.lib ws2_32.lib bcrypt.lib + a zlib inflate subset,
// and zstd.exe / 7za.exe reachable via CreateProcess (the loader's surrogate).
#pragma once
#include <mutex>
#ifndef GH_CM_DOWNLOADER_H
#define GH_CM_DOWNLOADER_H

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>
#include <algorithm>
#include <memory>
#include <unordered_map>
#include "cm_cdn_transport.h"
#include "cm_routes.h"
#include "cm_websocket.h"
#include "cm_chunk_pipeline.h"
#include "cm_transfer_metrics.h"
#include "cm_saved_login.h"
#include "cm_install_marker.h"
#include "cm_title_files.h"
#include "zlib.h"

#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "bcrypt.lib")

namespace ghdl {

#ifndef STATUS_SUCCESS
#define GHDL_STATUS_SUCCESS ((NTSTATUS)0)
#else
#define GHDL_STATUS_SUCCESS STATUS_SUCCESS
#endif

typedef std::vector<uint8_t> Bytes;
// progress callback: phase string, 0..100 percent, files done/total, bytes written
typedef void(*ProgressFn)(void* ctx,const char* phase,int percent,int fdone,int ftot,unsigned long long bytes);

// CreateProcessW indirection: the standalone exe uses the real Win32 call; when
// compiled into the loader (which cannot spawn real processes in the container),
// the loader points this at its in-process surrogate (Bed_CreateProcessW), which
// already runs zstd/7za-style guests. Set BEFORE calling DownloadDepot.
typedef BOOL(WINAPI* CreateProcessWFn)(LPCWSTR,LPWSTR,LPSECURITY_ATTRIBUTES,LPSECURITY_ATTRIBUTES,BOOL,DWORD,LPVOID,LPCWSTR,LPSTARTUPINFOW,LPPROCESS_INFORMATION);
inline CreateProcessWFn g_createProcessW = &::CreateProcessW;
// CreateFileW indirection for SCRATCH files only. The surrogate child (zstd/7za)
// reaches the filesystem through the loader's VFS bed, which does NOT coincide
// with the loader's own ::CreateFileW ("vfs mirror" vs "direct LocalState"). So
// the loader must read/write the shared scratch files through the SAME bed
// (Bed_CreateFileW) the child uses, else they see different bytes. Standalone exe
// leaves this as ::CreateFileW. (Real game-tree files stay on ::CreateFileW.)
typedef HANDLE(WINAPI* CreateFileWFn)(LPCWSTR,DWORD,DWORD,LPSECURITY_ATTRIBUTES,DWORD,DWORD,HANDLE);
inline CreateFileWFn g_createFileW = &::CreateFileW;
// Directory for scratch files (decompress in/out). Empty => cwd (the standalone
// exe under Wine). In the loader set this to a WRITABLE absolute dir (LocalState)
// so both the loader and the surrogate child resolve the same scratch files.
inline std::wstring g_tempDir;
inline std::wstring gh_tmp(const wchar_t* name){ return g_tempDir.empty()? std::wstring(name) : (g_tempDir+name); }
// Optional diagnostic sink (loader sets to Diag). Throttled by the caller.
typedef void(*LogFn)(const char* msg);
inline LogFn g_logFn = nullptr;
inline thread_local int g_logBudget = 0;
inline void ghlog(const std::string& s){ if(g_logFn && g_logBudget>0){ g_logBudget--; g_logFn(("GHDL "+s).c_str()); } }
// Unbudgeted sink for the 20XX.exe experiment (plan: never rely on g_logBudget).
inline void ghlog_always(const std::string& s){ if(g_logFn) g_logFn(("GHDL "+s).c_str()); }
// Cancel hook: the host's "user pressed B" query. Polled before each CDN request,
// chunk and workshop item; a request already in flight runs to its timeout.
typedef int(*CancelFn)();
inline thread_local CancelFn g_cancelFn = nullptr;
inline bool cancelled(){ return g_cancelFn && g_cancelFn(); }
inline bool is_20xx_exe(const std::string& rel){
    size_t sl=rel.find_last_of("/\\"); const char* b=(sl==std::string::npos)?rel.c_str():rel.c_str()+sl+1;
    return _stricmp(b,"20XX.exe")==0;
}
// Write launch-critical files first so a full LocalState quota cannot leave a
// 0-byte main PE after the bar hits 100% (ERROR_DISK_FULL = 112).
inline int file_write_prio(const std::string& name){
    size_t sl=name.find_last_of("/\\"); const char* b=(sl==std::string::npos)?name.c_str():name.c_str()+sl+1;
    const char* dot=strrchr(b,'.');
    if(dot && _stricmp(dot,".exe")==0) return 0;
    if(_stricmp(b,"steam_api64.dll")==0 || _stricmp(b,"steam_api.dll")==0) return 1;
    if(dot && _stricmp(dot,".dll")==0) return 2;
    return 3;
}
// Keep the legacy single-file diagnostic coherent when two titles transfer.
inline std::mutex g_traceMutex;
inline uint64_t g_traceGeneration = 0;
inline thread_local uint64_t g_traceOwner = 0;
inline void trace_exe_reset(){
    std::lock_guard lock(g_traceMutex);
    g_traceOwner = ++g_traceGeneration;
    std::wstring p=gh_tmp(L"gh_exe_trace.txt");
    HANDLE h=CreateFileW(p.c_str(),GENERIC_WRITE,FILE_SHARE_READ,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(h!=INVALID_HANDLE_VALUE) CloseHandle(h);
}
inline void trace_exe(const std::string& line){
    ghlog_always(line);
    std::lock_guard lock(g_traceMutex);
    if (g_traceOwner != g_traceGeneration) return;
    std::wstring p=gh_tmp(L"gh_exe_trace.txt");
    HANDLE h=CreateFileW(p.c_str(),FILE_APPEND_DATA,FILE_SHARE_READ,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(h!=INVALID_HANDLE_VALUE){
        std::string s=line+"\r\n"; DWORD w=0; WriteFile(h,s.data(),(DWORD)s.size(),&w,nullptr); CloseHandle(h);
    }
}
inline std::string hex_bytes(const uint8_t* d,size_t n){
    std::string o; o.resize(n*2);
    for(size_t i=0;i<n;i++){ static const char* H="0123456789abcdef"; o[i*2]=H[d[i]>>4]; o[i*2+1]=H[d[i]&0xf]; }
    return o;
}

static const uint32_t PROTO_MASK = 0x80000000u;
enum : uint32_t {
    EMsg_Multi=1, EMsg_ServiceMethodResponse=147, EMsg_ServiceMethodCallFromClient=151,
    EMsg_ChannelEncryptRequest=1303, EMsg_ChannelEncryptResponse=1304, EMsg_ChannelEncryptResult=1305,
    EMsg_ClientHello=9805, EMsg_ServiceMethodCallFromClientNonAuthed=9804,
    EMsg_ClientLogOnResponse=751, EMsg_ClientLogon=5514,
    EMsg_ClientGetDepotDecryptionKey=5438, EMsg_ClientGetDepotDecryptionKeyResponse=5439,
    EMsg_ClientLicenseList=780,
    EMsg_ClientPICSProductInfoRequest=8903, EMsg_ClientPICSProductInfoResponse=8904,
    EMsg_ClientPICSAccessTokenRequest=8905, EMsg_ClientPICSAccessTokenResponse=8906,
};
static const uint64_t ANON_STEAMID = ((uint64_t)1<<56)|((uint64_t)10<<52);
enum { FLAG_ENCRYPTED=4, FLAG_DIRECTORY=64, FLAG_SYMLINK=512 };

static const unsigned char kUniverseMod[128] = {
  0xdf,0xec,0x1a,0xd6,0x2c,0x10,0x66,0x2c,0x17,0x35,0x3a,0x14,0xb0,0x7c,0x59,0x11,
  0x7f,0x9d,0xd3,0xd8,0x2b,0x7a,0xe3,0xe0,0x15,0xcd,0x19,0x1e,0x46,0xe8,0x7b,0x87,
  0x74,0xa2,0x18,0x46,0x31,0xa9,0x03,0x14,0x79,0x82,0x8e,0xe9,0x45,0xa2,0x49,0x12,
  0xa9,0x23,0x68,0x73,0x89,0xcf,0x69,0xa1,0xb1,0x61,0x46,0xbd,0xc1,0xbe,0xbf,0xd6,
  0x01,0x1b,0xd8,0x81,0xd4,0xdc,0x90,0xfb,0xfe,0x4f,0x52,0x73,0x66,0xcb,0x95,0x70,
  0xd7,0xc5,0x8e,0xba,0x1c,0x7a,0x33,0x75,0xa1,0x62,0x34,0x46,0xbb,0x60,0xb7,0x80,
  0x68,0xfa,0x13,0xa7,0x7a,0x8a,0x37,0x4b,0x9e,0xc6,0xf4,0x5d,0x5f,0x3a,0x99,0xf9,
  0x9e,0xc4,0x3a,0xe9,0x63,0xa2,0xbb,0x88,0x19,0x28,0xe0,0xe7,0x14,0xc0,0x42,0x89,
};

// ==================== protobuf ====================
inline void pb_varint(Bytes& b,uint64_t v){ while(v>=0x80){b.push_back((uint8_t)(v|0x80));v>>=7;} b.push_back((uint8_t)v);}
inline void pb_tag(Bytes& b,uint32_t f,uint32_t w){ pb_varint(b,((uint64_t)f<<3)|w);}
inline void pb_u32(Bytes& b,uint32_t f,uint32_t v){ pb_tag(b,f,0); pb_varint(b,v);}
inline void pb_u64(Bytes& b,uint32_t f,uint64_t v){ pb_tag(b,f,0); pb_varint(b,v);}
inline void pb_bool(Bytes& b,uint32_t f,bool v){ pb_tag(b,f,0); pb_varint(b,v?1:0);}
inline void pb_fix64(Bytes& b,uint32_t f,uint64_t v){ pb_tag(b,f,1); for(int i=0;i<8;i++) b.push_back((uint8_t)(v>>(8*i)));}
inline void pb_str(Bytes& b,uint32_t f,const std::string& s){ pb_tag(b,f,2); pb_varint(b,s.size()); b.insert(b.end(),s.begin(),s.end());}
inline void pb_bytes(Bytes& b,uint32_t f,const Bytes& d){ pb_tag(b,f,2); pb_varint(b,d.size()); b.insert(b.end(),d.begin(),d.end());}

struct PbReader {
    const uint8_t* p;
    const uint8_t* end;
    bool valid = true;
    PbReader(const uint8_t* d, size_t n) : p(d), end(n ? d+n : d) {}
    void fail() { p = end; valid = false; }
    bool available(uint64_t n) const { return !n || (p != end && n <= static_cast<uint64_t>(end-p)); }
    uint64_t varint() {
        uint64_t result = 0;
        for (unsigned shift = 0; p != end && shift <= 63; shift += 7) {
            uint8_t byte = *p++;
            if (shift == 63 && byte > 1) break;
            result |= static_cast<uint64_t>(byte & 0x7f) << shift;
            if (!(byte & 0x80)) return result;
        }
        fail(); return 0;
    }
    bool next(uint32_t& f, uint32_t& w) {
        if (p == end) return false;
        uint64_t key = varint();
        if ((key >> 3) == 0 || key > UINT32_MAX) { fail(); return false; }
        f = static_cast<uint32_t>(key >> 3); w = static_cast<uint32_t>(key & 7); return true;
    }
    void skip(uint32_t w) {
        if (w == 0) { varint(); return; }
        uint64_t n;
        if (w == 1) n = 8;
        else if (w == 5) n = 4;
        else if (w == 2) n = varint();
        else { fail(); return; }
        if (!available(n)) fail();
        else if (n) p += static_cast<size_t>(n);
    }
    uint64_t fix64() {
        if (!available(8)) { fail(); return 0; }
        uint64_t v; memcpy(&v, p, sizeof(v)); p += sizeof(v); return v;
    }
    Bytes lendelim() {
        uint64_t n = varint();
        if (!available(n)) { fail(); return {}; }
        if (!n) return {};
        const uint8_t* start = p; p += static_cast<size_t>(n); return Bytes(start, p);
    }
};

// ==================== BCrypt crypto ====================
inline bool gen_random(uint8_t* b,size_t n){ return BCryptGenRandom(NULL,b,(ULONG)n,BCRYPT_USE_SYSTEM_PREFERRED_RNG)==GHDL_STATUS_SUCCESS; }
inline bool rsa_oaep_encrypt(const Bytes& plain,Bytes& out){
    BCRYPT_ALG_HANDLE hAlg=0; BCRYPT_KEY_HANDLE hKey=0; bool ok=false;
    if(BCryptOpenAlgorithmProvider(&hAlg,BCRYPT_RSA_ALGORITHM,NULL,0)!=GHDL_STATUS_SUCCESS) return false;
    Bytes blob(sizeof(BCRYPT_RSAKEY_BLOB)); BCRYPT_RSAKEY_BLOB* h=(BCRYPT_RSAKEY_BLOB*)blob.data();
    h->Magic=BCRYPT_RSAPUBLIC_MAGIC; h->BitLength=1024; h->cbPublicExp=1; h->cbModulus=128; h->cbPrime1=0; h->cbPrime2=0;
    blob.push_back(0x11); blob.insert(blob.end(),kUniverseMod,kUniverseMod+128);
    if(BCryptImportKeyPair(hAlg,NULL,BCRYPT_RSAPUBLIC_BLOB,&hKey,blob.data(),(ULONG)blob.size(),0)==GHDL_STATUS_SUCCESS){
        BCRYPT_OAEP_PADDING_INFO pad={BCRYPT_SHA1_ALGORITHM,NULL,0}; ULONG need=0;
        if(BCryptEncrypt(hKey,(PUCHAR)plain.data(),(ULONG)plain.size(),&pad,NULL,0,NULL,0,&need,BCRYPT_PAD_OAEP)==GHDL_STATUS_SUCCESS){
            out.resize(need); ULONG got=0;
            if(BCryptEncrypt(hKey,(PUCHAR)plain.data(),(ULONG)plain.size(),&pad,NULL,0,out.data(),need,&got,BCRYPT_PAD_OAEP)==GHDL_STATUS_SUCCESS){out.resize(got);ok=true;}
        }
        BCryptDestroyKey(hKey);
    }
    BCryptCloseAlgorithmProvider(hAlg,0); return ok;
}
inline bool aes256(const uint8_t key[32],int mode,bool enc,const uint8_t* iv,const Bytes& in,Bytes& out){
    BCRYPT_ALG_HANDLE hAlg=0; BCRYPT_KEY_HANDLE hKey=0; bool ok=false;
    if(BCryptOpenAlgorithmProvider(&hAlg,BCRYPT_AES_ALGORITHM,NULL,0)!=GHDL_STATUS_SUCCESS) return false;
    const wchar_t* chain=(mode==0)?BCRYPT_CHAIN_MODE_ECB:BCRYPT_CHAIN_MODE_CBC;
    BCryptSetProperty(hAlg,BCRYPT_CHAINING_MODE,(PUCHAR)chain,(ULONG)((wcslen(chain)+1)*sizeof(wchar_t)),0);
    if(BCryptGenerateSymmetricKey(hAlg,&hKey,NULL,0,(PUCHAR)key,32,0)==GHDL_STATUS_SUCCESS){
        uint8_t ivc[16]; if(iv) memcpy(ivc,iv,16); PUCHAR pIv=(mode==1)?ivc:NULL; ULONG ivLen=(mode==1)?16:0; ULONG need=0;
        NTSTATUS st=enc?BCryptEncrypt(hKey,(PUCHAR)in.data(),(ULONG)in.size(),NULL,pIv,ivLen,NULL,0,&need,0)
                       :BCryptDecrypt(hKey,(PUCHAR)in.data(),(ULONG)in.size(),NULL,pIv,ivLen,NULL,0,&need,0);
        if(st==GHDL_STATUS_SUCCESS){ out.resize(need); ULONG got=0; if(iv)memcpy(ivc,iv,16);
            st=enc?BCryptEncrypt(hKey,(PUCHAR)in.data(),(ULONG)in.size(),NULL,pIv,ivLen,out.data(),need,&got,0)
                  :BCryptDecrypt(hKey,(PUCHAR)in.data(),(ULONG)in.size(),NULL,pIv,ivLen,out.data(),need,&got,0);
            if(st==GHDL_STATUS_SUCCESS){out.resize(got);ok=true;} }
        BCryptDestroyKey(hKey);
    }
    BCryptCloseAlgorithmProvider(hAlg,0); return ok;
}
inline bool hmac_sha1(const uint8_t* secret,size_t slen,const Bytes& data,uint8_t out[20]){
    BCRYPT_ALG_HANDLE hAlg=0; BCRYPT_HASH_HANDLE hH=0; bool ok=false;
    if(BCryptOpenAlgorithmProvider(&hAlg,BCRYPT_SHA1_ALGORITHM,NULL,BCRYPT_ALG_HANDLE_HMAC_FLAG)!=GHDL_STATUS_SUCCESS) return false;
    if(BCryptCreateHash(hAlg,&hH,NULL,0,(PUCHAR)secret,(ULONG)slen,0)==GHDL_STATUS_SUCCESS){
        if(BCryptHashData(hH,(PUCHAR)data.data(),(ULONG)data.size(),0)==GHDL_STATUS_SUCCESS && BCryptFinishHash(hH,out,20,0)==GHDL_STATUS_SUCCESS) ok=true;
        BCryptDestroyHash(hH);
    }
    BCryptCloseAlgorithmProvider(hAlg,0); return ok;
}
inline bool sha1_hash(const Bytes& data,uint8_t out[20]){
    BCRYPT_ALG_HANDLE hAlg=0; BCRYPT_HASH_HANDLE hH=0; bool ok=false;
    if(BCryptOpenAlgorithmProvider(&hAlg,BCRYPT_SHA1_ALGORITHM,NULL,0)!=GHDL_STATUS_SUCCESS) return false;
    if(BCryptCreateHash(hAlg,&hH,NULL,0,NULL,0,0)==GHDL_STATUS_SUCCESS){
        if(BCryptHashData(hH,(PUCHAR)data.data(),(ULONG)data.size(),0)==GHDL_STATUS_SUCCESS && BCryptFinishHash(hH,out,20,0)==GHDL_STATUS_SUCCESS) ok=true;
        BCryptDestroyHash(hH);
    }
    BCryptCloseAlgorithmProvider(hAlg,0); return ok;
}
inline bool pkcs7_unpad(Bytes& b){ if(b.empty())return false; uint8_t p=b.back(); if(p<1||p>16||p>b.size())return false; b.resize(b.size()-p); return true; }
inline Bytes pkcs7_pad(const Bytes& in){ size_t p=16-(in.size()%16); Bytes o=in; o.insert(o.end(),p,(uint8_t)p); return o; }
inline bool sym_encrypt_hmac(const uint8_t key[32],const uint8_t hs[16],const Bytes& plain,Bytes& out){
    uint8_t prefix[3]; if(!gen_random(prefix,3))return false;
    Bytes hin(prefix,prefix+3); hin.insert(hin.end(),plain.begin(),plain.end());
    uint8_t h[20]; if(!hmac_sha1(hs,16,hin,h))return false; uint8_t iv[16]; memcpy(iv,h,13); memcpy(iv+13,prefix,3);
    Bytes ei,ct; if(!aes256(key,0,true,NULL,Bytes(iv,iv+16),ei))return false; if(!aes256(key,1,true,iv,pkcs7_pad(plain),ct))return false;
    out=ei; out.insert(out.end(),ct.begin(),ct.end()); return true;
}
inline bool sym_decrypt_hmac(const uint8_t key[32],const uint8_t hs[16],const Bytes& ct,Bytes& out){
    if(ct.size()<32)return false; Bytes ei(ct.begin(),ct.begin()+16),body(ct.begin()+16,ct.end());
    Bytes iv; if(!aes256(key,0,false,NULL,ei,iv))return false; if(iv.size()!=16)return false;
    Bytes plain; if(!aes256(key,1,false,iv.data(),body,plain) || !pkcs7_unpad(plain))return false;
    // Steam's challenge-negotiated channel authenticates the random IV suffix
    // and the unpadded plaintext. Check before exposing a reply to any caller.
    Bytes authenticated(iv.begin()+13,iv.end());
    authenticated.insert(authenticated.end(),plain.begin(),plain.end());
    uint8_t tag[20]{};
    if(!hmac_sha1(hs,16,authenticated,tag)) return false;
    uint8_t difference=0;
    for(size_t i=0;i<13;i++) difference |= tag[i]^iv[i];
    if(difference) return false;
    out=std::move(plain);
    return true;
}
inline bool sym_decrypt(const uint8_t key[32],const Bytes& ct,Bytes& out){
    if(ct.size()<32)return false; Bytes iv; if(!aes256(key,0,false,NULL,Bytes(ct.begin(),ct.begin()+16),iv))return false; if(iv.size()!=16)return false;
    Bytes plain; if(!aes256(key,1,false,iv.data(),Bytes(ct.begin()+16,ct.end()),plain))return false; if(!pkcs7_unpad(plain))return false; out=std::move(plain); return true;
}
inline Bytes b64decode(const std::string& s){
    static constexpr auto T = []{
        std::array<int, 256> table{};
        table.fill(-1);
        constexpr char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        for(int i=0;i<64;++i) table[static_cast<uint8_t>(alphabet[i])] = i;
        return table;
    }();
    Bytes out; unsigned val=0; int bits=-8;
    for(unsigned char c:s){ if(c=='=')break; int d=T[c]; if(d<0)continue; val=(val<<6)|d; bits+=6; if(bits>=0){out.push_back((uint8_t)((val>>bits)&0xff)); bits-=8;} }
    return out;
}

// ==================== decompression (shell zstd.exe / 7za.exe) ====================
// Byte length of the zstd frame at d[0..] (magic 28 b5 2f fd). 0 on parse error.
// Needed so we can hand zstd EXACTLY one frame -- in file (`-o`) mode zstd errors
// out and deletes its output when it sees the trailing Steam footer bytes.
inline size_t zstd_frame_len(const uint8_t* d,size_t n){
    if(n<6 || !(d[0]==0x28&&d[1]==0xb5&&d[2]==0x2f&&d[3]==0xfd)) return 0;
    size_t p=4; uint8_t fhd=d[p++];
    int fcs=(fhd>>6)&3, single=(fhd>>5)&1, checksum=(fhd>>2)&1, did=fhd&3;
    if(!single){ if(p>=n)return 0; p++; }                 // window descriptor
    p += (did==0?0:did==1?1:did==2?2:4);                  // dictionary id
    p += (fcs==0?(single?1:0):fcs==1?2:fcs==2?4:8);       // frame content size
    if(p>n) return 0;
    for(;;){                                              // block sequence
        if(p+3>n) return 0;
        uint32_t bh=d[p]|(d[p+1]<<8)|(d[p+2]<<16); p+=3;
        int last=bh&1, btype=(bh>>1)&3; uint32_t bsz=bh>>3;
        p += (btype==1?1:bsz);                            // RLE stores 1 byte, else bsz
        if(p>n) return 0;
        if(last) break;
    }
    if(checksum) p+=4;
    return p<=n ? p : 0;
}
// IN-PROCESS decoders (bundled: corpus/downloader/vendor/zstddeclib.c + LzmaDec.c).
// Shelling zstd/7za through the loader's CreateProcess surrogate is infeasible: the
// tools link msvcrt.dll (single shared instance) so their stdin fd 0 is cached before
// we can redirect it, and the surrogate gives each child a private vfs overlay that
// blocks file sharing. Decoding in-process sidesteps all of it -- no child at all.
extern "C" {
    size_t   ZSTD_decompress(void* dst, size_t dstCapacity, const void* src, size_t srcSize);
    unsigned ZSTD_isError(size_t code);
    size_t   ZSTD_findFrameCompressedSize(const void* src, size_t srcSize);   // exact frame length
    struct GhISzAlloc { void*(*Alloc)(const void*,size_t); void(*Free)(const void*,void*); };
    int LzmaDecode(unsigned char* dest, size_t* destLen, const unsigned char* src, size_t* srcLen,
                   const unsigned char* propData, unsigned propSize, int finishMode,
                   int* status, const GhISzAlloc* alloc);
}
inline void* gh_lzalloc(const void*, size_t s){ return malloc(s); }
inline void  gh_lzfree(const void*, void* a){ free(a); }
inline GhISzAlloc g_ghLzAlloc = { &gh_lzalloc, &gh_lzfree };
inline bool raw_inflate(const uint8_t* in,size_t inlen,size_t hint,Bytes& out){
    out.assign(hint?hint:inlen*8,0); z_stream s; memset(&s,0,sizeof(s)); if(inflateInit2(&s,-15)!=Z_OK)return false;
    s.next_in=(Bytef*)in; s.avail_in=(uInt)inlen; s.next_out=out.data(); s.avail_out=(uInt)out.size(); int r;
    do{ r=inflate(&s,Z_NO_FLUSH); if(s.avail_out==0&&r!=Z_STREAM_END){size_t u=out.size();out.resize(out.size()*2);s.next_out=out.data()+u;s.avail_out=(uInt)(out.size()-u);} }while(r==Z_OK);
    size_t prod=out.size()-s.avail_out; inflateEnd(&s); if(r!=Z_STREAM_END)return false; out.resize(prod); return true;
}
// For downloaded game chunks the manifest gives the exact decoded size. Keep
// deflate within that allocation even if the ZIP entry's size is incorrect.
inline bool inflate_chunk(const uint8_t* input, uint32_t length, uint32_t expected, Bytes& out) {
    if (!expected || expected == UINT32_MAX) return false;
    out.resize(static_cast<size_t>(expected) + 1);
    z_stream stream{};
    stream.next_in = const_cast<Bytef*>(input);
    stream.avail_in = length;
    stream.next_out = out.data();
    stream.avail_out = expected + 1;
    if (inflateInit2(&stream, -MAX_WBITS) != Z_OK) return false;
    const int result = inflate(&stream, Z_FINISH);
    const bool matches = result == Z_STREAM_END && stream.total_out == expected;
    inflateEnd(&stream);
    if (!matches) { out.clear(); return false; }
    out.resize(expected);
    return true;
}
inline bool unzip_first(const Bytes& zip,Bytes& out,uint32_t expected=0){
    if(zip.size()<30||zip[0]!=0x50||zip[1]!=0x4b||zip[2]!=0x03||zip[3]!=0x04)return false;
    uint16_t method; memcpy(&method,&zip[8],2); uint32_t comp,uncomp; memcpy(&comp,&zip[18],4); memcpy(&uncomp,&zip[22],4);
    uint16_t fnl,exl; memcpy(&fnl,&zip[26],2); memcpy(&exl,&zip[28],2); size_t data=30+(size_t)fnl+exl;
    if(data>zip.size() || comp>zip.size()-data)return false;
    if(expected && uncomp && uncomp!=expected)return false;
    if(method==0){
        if(expected && comp!=expected)return false;
        out.assign(zip.begin()+data,zip.begin()+data+comp);
        return true;
    }
    if(method!=8)return false;
    const uint8_t* input=zip.data()+data;
    return expected ? inflate_chunk(input,comp,expected,out) : raw_inflate(input,comp,uncomp,out);
}
// One-shot zstd of an exact [src,src+slen) slice. ZSTD_decompress accepts
// concatenated frames, which is what SteamKit/JavaSteam feed it (the whole
// VSZa middle, not a single hand-trimmed frame).
inline bool zstd_slice(const uint8_t* src,size_t slen,uint32_t want,Bytes& out){
    if(!src||slen==0||want==0) return false;
    out.resize(want);
    size_t r=ZSTD_decompress(out.data(),want,src,slen);
    return !ZSTD_isError(r) && r==want;
}
inline bool decode_chunk(const Bytes& enc,const uint8_t depotkey[32],uint32_t cb_original,Bytes& out,bool boundZip=false){
    if (boundZip && !cb_original) return false;
    Bytes cont; if(!sym_decrypt(depotkey,enc,cont)) return false;
    auto mag4=[&](){ if(cont.size()<4) return std::string("n=")+std::to_string(cont.size()); char b[16]; sprintf(b,"%02x%02x%02x%02x",cont[0],cont[1],cont[2],cont[3]); return std::string(b); };
    if(cont.size()>=4 && cont[0]=='V'&&cont[1]=='S'&&cont[2]=='Z'&&cont[3]=='a'){   // zstd (SteamKit VZstdUtil)
        // Modern VSZa: 8-byte header (magic+crc32) + zstd + 15-byte footer ending "zsv".
        // Older LC-era chunks: 10-byte footer ending "zv". Feed the WHOLE middle to
        // zstd (concatenated frames); trimming to the first frame left 20XX.exe at 0 bytes.
        const size_t n=cont.size();
        bool zsv = n>=23 && cont[n-3]=='z' && cont[n-2]=='s' && cont[n-1]=='v';
        bool zv  = n>=14 && cont[n-2]=='z' && cont[n-1]=='v';
        if(zsv && zstd_slice(cont.data()+8, n-8-15, cb_original, out)) return true;
        if(zv && n>=18 && zstd_slice(cont.data()+8, n-8-10, cb_original, out)) return true;
        if(zv  && zstd_slice(cont.data()+4, n-4-10, cb_original, out)) return true;
        size_t z=0; bool found=false;
        for(size_t i=0;i+4<=n;i++){ if(cont[i]==0x28&&cont[i+1]==0xb5&&cont[i+2]==0x2f&&cont[i+3]==0xfd){z=i;found=true;break;} }
        if(found){
            size_t end = zsv ? n-15 : (zv ? n-10 : n);
            if(z<end && zstd_slice(cont.data()+z, end-z, cb_original, out)) return true;
            size_t avail=n-z, flen=ZSTD_findFrameCompressedSize(cont.data()+z,avail);
            if(!ZSTD_isError(flen)&&flen>0&&flen<=avail && zstd_slice(cont.data()+z,flen,cb_original,out)) return true;
        }
        ghlog("zstd fail mag="+mag4()+" n="+std::to_string(n)+" want="+std::to_string(cb_original)+" zsv="+std::to_string(zsv));
        return false;
    }
    if(cont.size()>=4 && cont[0]==0x50&&cont[1]==0x4b&&cont[2]==0x03&&cont[3]==0x04)
        return unzip_first(cont,out,boundZip ? cb_original : 0);
    if(cont.size()>=22 && cont[0]=='V'&&cont[1]=='Z'){                              // LZMA-alone
        out.resize(cb_original);
        size_t destLen=cb_original, srcLen=cont.size()-22;                          // body = cont[12 .. size-10)
        int status=0;
        int res=LzmaDecode(out.data(),&destLen, cont.data()+12,&srcLen, cont.data()+7,5, 1/*LZMA_FINISH_END*/, &status, &g_ghLzAlloc);
        if(res!=0 || destLen!=cb_original){ ghlog("lzma res="+std::to_string(res)+" dl="+std::to_string(destLen)+" want="+std::to_string(cb_original)); return false; }
        return true;
    }
    // Uncompressed chunk (decrypted payload IS the bytes). Some depot files store
    // already-packed PEs this way; treating them as unknown left a 0-byte dest.
    if(cb_original && cont.size()==cb_original){ out=std::move(cont); return true; }
    ghlog("decode unknown mag="+mag4()+" n="+std::to_string(cont.size())+" want="+std::to_string(cb_original));
    return false;
}

// ==================== Steam framing ====================
struct SteamMsg { uint32_t emsg=0; uint64_t steamid=0; int32_t sessionid=0; int32_t eresult=2; uint64_t jt=0,js=0; std::string errmsg,jobname; Bytes body; };
inline bool parse_frame(const uint8_t* d,size_t len,SteamMsg& o){
    if(len<4)return false; uint32_t raw; memcpy(&raw,d,4); bool proto=(raw&PROTO_MASK)!=0; o.emsg=raw&~PROTO_MASK;
    if(proto){ if(len<8)return false; uint32_t hl; memcpy(&hl,d+4,4); if(8+(size_t)hl>len)return false;
        PbReader hr(d+8,hl); uint32_t f,w; while(hr.next(f,w)){ if(f==1&&w==1)o.steamid=hr.fix64(); else if(f==2&&w==0)o.sessionid=(int32_t)hr.varint(); else if(f==10&&w==1)o.jt=hr.fix64(); else if(f==11&&w==1)o.js=hr.fix64(); else if(f==12&&w==2){Bytes b=hr.lendelim();o.jobname.assign(b.begin(),b.end());} else if(f==13&&w==0)o.eresult=(int32_t)hr.varint(); else if(f==14&&w==2){Bytes b=hr.lendelim();o.errmsg.assign(b.begin(),b.end());} else hr.skip(w);} if (!hr.valid) return false; o.body.assign(d+8+hl,d+len);
    } else { if(len<20 || o.emsg==EMsg_ClientLogOnResponse)return false; o.body.assign(d+20,d+len); } return true;
}
inline bool gunzip(const Bytes& in,uint32_t osz,Bytes& out){
    out.assign(osz?osz:in.size()*4,0); z_stream s; memset(&s,0,sizeof(s)); if(inflateInit2(&s,15+32)!=Z_OK)return false;
    s.next_in=(Bytef*)in.data(); s.avail_in=(uInt)in.size(); s.next_out=out.data(); s.avail_out=(uInt)out.size();
    int r=inflate(&s,Z_FINISH); size_t prod=out.size()-s.avail_out; inflateEnd(&s); if(r!=Z_STREAM_END&&r!=Z_OK)return false; out.resize(prod); return true;
}
inline void collect(const uint8_t* d,size_t len,std::vector<SteamMsg>& q){
    SteamMsg m; if(!parse_frame(d,len,m))return;
    if(m.emsg==EMsg_Multi){ PbReader r(m.body.data(),m.body.size()); uint32_t f,w,osz=0; Bytes pl;
        while(r.next(f,w)){ if(f==1&&w==0)osz=(uint32_t)r.varint(); else if(f==2&&w==2)pl=r.lendelim(); else r.skip(w);}
        Bytes flat; if(osz>0){ if(!gunzip(pl,osz,flat))return; } else flat=pl;
        size_t off=0; while(off+4<=flat.size()){ uint32_t sz; memcpy(&sz,flat.data()+off,4); off+=4; if(off+sz>flat.size())break; collect(flat.data()+off,sz,q); off+=sz; }
    } else q.push_back(std::move(m));
}
inline Bytes build_proto_frame(uint32_t emsg,const Bytes& hdr,const Bytes& body){
    Bytes f; uint32_t e=emsg|PROTO_MASK; f.insert(f.end(),(uint8_t*)&e,(uint8_t*)&e+4);
    uint32_t hl=(uint32_t)hdr.size(); f.insert(f.end(),(uint8_t*)&hl,(uint8_t*)&hl+4);
    f.insert(f.end(),hdr.begin(),hdr.end()); f.insert(f.end(),body.begin(),body.end()); return f;
}
inline Bytes make_nonproto_hdr(uint32_t emsg){ Bytes h; h.insert(h.end(),(uint8_t*)&emsg,(uint8_t*)&emsg+4); int64_t n=-1; for(int i=0;i<2;i++)h.insert(h.end(),(uint8_t*)&n,(uint8_t*)&n+8); return h; }

inline bool recv_all(SOCKET s,uint8_t* b,size_t n){ size_t g=0; while(g<n){int r=recv(s,(char*)b+g,(int)(n-g),0); if(r<=0)return false; g+=r;} return true; }
inline bool send_all(SOCKET s,const uint8_t* b,size_t n){ size_t g=0; while(g<n){int r=send(s,(const char*)b+g,(int)(n-g),0); if(r<=0)return false; g+=r;} return true; }

// Forward decls: these are defined below CmClient but used by its PICS methods.
inline Bytes http_fetch(const std::wstring& host,const std::wstring& path);
inline std::wstring towide(const std::string& s);

// ==================== text VDF (Valve KeyValues) mini-parser ====================
// PICS ClientPICSProductInfoResponse delivers each app's appinfo as a TEXT VDF blob
// (JavaSteam PICSProductInfo.readAsText). We only need to walk it to depots -> <id> ->
// manifests -> <branch> -> gid, so a tiny ordered-tree parser suffices. Keys are
// case-insensitive (Steam semantics). Handles quoted/unquoted tokens, // comments,
// and \\ \" \n \t escapes inside quotes.
struct VdfNode {
    std::string value;                                        // leaf value ("" for objects)
    std::vector<std::pair<std::string,VdfNode>> kids;         // ordered subkeys
    const VdfNode* find(const char* k) const {
        for(auto& c:kids) if(_stricmp(c.first.c_str(),k)==0) return &c.second; return nullptr; }
};
struct VdfParser {
    const char* p; const char* e;
    VdfParser(const char* d,size_t n):p(d),e(d+n){}
    void ws(){ for(;;){ while(p<e&&(*p==' '||*p=='\t'||*p=='\r'||*p=='\n'))p++;
        if(p+1<e&&p[0]=='/'&&p[1]=='/'){ while(p<e&&*p!='\n')p++; } else break; } }
    bool tok(std::string& o){ ws(); if(p>=e||*p=='{'||*p=='}')return false; o.clear();
        if(*p=='"'){ p++; while(p<e&&*p!='"'){ if(*p=='\\'&&p+1<e){ p++; char c=*p++; o.push_back(c=='n'?'\n':c=='t'?'\t':c); } else o.push_back(*p++); } if(p<e)p++; return true; }
        while(p<e&&*p!=' '&&*p!='\t'&&*p!='\r'&&*p!='\n'&&*p!='{'&&*p!='}') o.push_back(*p++); return !o.empty(); }
    void obj(VdfNode& n){ for(;;){ ws(); if(p>=e)return; if(*p=='}'){p++;return;}
        std::string k; if(!tok(k)){ if(p<e&&*p=='}'){p++;} return; }
        ws(); if(p<e&&*p=='{'){ p++; VdfNode c; obj(c); n.kids.emplace_back(std::move(k),std::move(c)); }
        else { std::string v; tok(v); VdfNode c; c.value=std::move(v); n.kids.emplace_back(std::move(k),std::move(c)); } } }
};
struct DepotInfo { uint32_t depot=0; uint64_t manifest=0; std::string branch; uint32_t app=0; };   // branch the manifest came from; app = owning app for depotfromapp (0 = this app)

// One owned title, as Player.GetOwnedGames#1 reports it. The play figures are
// NOT a second request: the response we already ask for carries them (the call
// sets include_appinfo=2 and include_extended_appinfo=8), and the parse loop
// used to skip past them. Minutes, as Steam counts them; `lastPlayed` is a unix
// time, 0 when the title has never been started.
struct OwnedGame {
    uint32_t    app = 0;
    std::string name;
    uint32_t    playForever = 0;    // playtime_forever  (field 4), minutes
    uint32_t    play2Weeks  = 0;    // playtime_2weeks   (field 3), minutes
    uint32_t    lastPlayed  = 0;    // rtime_last_played (field 11), unix seconds
};
inline bool vdf_all_digits(const std::string& s){ if(s.empty())return false; for(char c:s) if(c<'0'||c>'9')return false; return true; }
// Resolve the downloadable depots (numeric depot id + public-branch manifest gid) from
// an appinfo VDF. Skips: named sub-sections (branches/baselanguages/...), depots with an
// oslist that excludes windows, other-language depots (config.language set and not english)
// and lowviolence depots. A depotfromapp depot comes back with manifest=0 and app=<owner>:
// its manifest, key and manifest code live under the owning app (HL2 220 pulls the Source
// engine/episode depots this way), resolved by get_app_depots. DLC/unowned depots are left
// in -- an explicit entitlement denial excludes them at download time.
inline void parse_app_depots_vdf(const Bytes& vdf,const std::string& branch,std::vector<DepotInfo>& out){
    VdfNode root; VdfParser((const char*)vdf.data(),vdf.size()).obj(root);
    if(root.kids.empty())return; const VdfNode* app=&root.kids[0].second;
    const VdfNode* depots=app->find("depots"); if(!depots)return;
    for(auto& kv:depots->kids){ if(!vdf_all_digits(kv.first))continue; const VdfNode& d=kv.second;
        const VdfNode* cfg=d.find("config");
        if(cfg){ const VdfNode* os=cfg->find("oslist"); if(os&&!os->value.empty()&&os->value.find("windows")==std::string::npos) continue;
            const VdfNode* lang=cfg->find("language"); if(lang&&!lang->value.empty()&&_stricmp(lang->value.c_str(),"english")!=0) continue;
            const VdfNode* lv=cfg->find("lowviolence"); if(lv&&lv->value=="1") continue; }
        if(const VdfNode* fa=d.find("depotfromapp")){
            DepotInfo di; di.depot=(uint32_t)strtoul(kv.first.c_str(),0,10); di.app=(uint32_t)strtoul(fa->value.c_str(),0,10);
            if(di.depot&&di.app) out.push_back(di); continue; }
        const VdfNode* mans=d.find("manifests"); if(!mans)continue;
        // A beta lists only the depots it changes; the rest come from public.
        std::string from=branch; const VdfNode* pub=mans->find(branch.c_str());
        if(!pub&&branch!="public"){ pub=mans->find("public"); from="public"; }
        if(!pub)continue;
        std::string gid; if(!pub->kids.empty()){ const VdfNode* g=pub->find("gid"); if(g)gid=g->value; } else gid=pub->value;
        // A listed branch with an unreadable GID must fail for an entitled depot.
        DepotInfo di; di.depot=(uint32_t)strtoul(kv.first.c_str(),0,10); di.manifest=strtoull(gid.c_str(),0,10); di.branch=from;
        if(di.depot) out.push_back(di); }
}

// Internal to the provider. The host only receives a credential-free event.
inline bool (*g_rejectSavedLogin)(uint64_t, const std::string&, const std::string&) = nullptr;

struct CmClient {
    static constexpr uint32_t Protocol = 65581;
    std::unique_ptr<CmWebSocket> ws;
    bool directQr = false;
    bool directoryUnavailable = false;
    SOCKET s=INVALID_SOCKET; uint8_t key[32]={0},hmac[16]={0}; bool secured=false;
    uint64_t steamid=ANON_STEAMID; int32_t sessionid=0; uint64_t jobid=1;
    int32_t logonResult = 0;  // No CM response until ClientLogOnResponse arrives.
    bool rejectedCurrentLogin = false;
    bool authenticatedChannel = false;
    std::vector<uint32_t> licenses; bool want_licenses=false;   // captured during token logon
    bool recv_message(Bytes& out){ uint8_t hd[8]; if(!recv_all(s,hd,8))return false; uint32_t len; memcpy(&len,hd,4); if(memcmp(hd+4,"VT01",4) || len > (16u << 20))return false; out.resize(len); return len?recv_all(s,out.data(),len):true; }
    bool send_message(const Bytes& m){ uint8_t pre[8]; uint32_t len=(uint32_t)m.size(); memcpy(pre,&len,4); memcpy(pre+4,"VT01",4); return send_all(s,pre,8)&&send_all(s,m.data(),m.size()); }
    bool send_enc(const Bytes& p){ if(ws)return ws->send(p); if(!secured)return send_message(p); Bytes e; if(!sym_encrypt_hmac(key,hmac,p,e))return false; return send_message(e); }
    bool recv_dec(Bytes& p){ if(ws)return ws->receive(p); Bytes r; if(!recv_message(r))return false; if(!secured){p=std::move(r);return true;} return authenticatedChannel ? sym_decrypt_hmac(key,hmac,r,p) : sym_decrypt(key,r,p); }
    Bytes header(uint64_t jid=0xFFFFFFFFFFFFFFFFull,const std::string& method=""){
        // jobid_source is field 10 in this build (confirmed: content-service um() works with 10,
        // dies with 11). The response echoes it back as jobid_target in field 11.
        Bytes h; pb_fix64(h,1,steamid); if(sessionid)pb_u32(h,2,(uint32_t)sessionid);
        if(jid!=0xFFFFFFFFFFFFFFFFull)pb_fix64(h,10,jid); if(!method.empty())pb_str(h,12,method); return h; }
    // er (optional) receives the response's EResult.
    bool um(const std::string& method,const Bytes& body,Bytes& respbody,int32_t* er=nullptr,bool exactJob=false){
        const uint64_t myjid=jobid++;
        Bytes h;
        if (directQr) {
            // The pre-login Authentication service uses a zero session and a
            // target job name. Never send account or game calls on this route.
            if (method!="Authentication.BeginAuthSessionViaQR#1" &&
                method!="Authentication.PollAuthSessionStatus#1") return false;
            pb_fix64(h,1,0); pb_u32(h,2,0); pb_fix64(h,10,myjid); pb_str(h,12,method); pb_u32(h,32,1);
        } else h=header(myjid,method);
        const auto call = directQr ? EMsg_ServiceMethodCallFromClientNonAuthed : EMsg_ServiceMethodCallFromClient;
        if(!send_enc(build_proto_frame(call,h,body)))return false;
        // Read past the post-login flood (hundreds of EMsg 766 persona-state updates for the
        // account's friends) until OUR response arrives (jobid_target echoes our jobid_source).
        // Time-bounded rather than message-count-bounded: a big friends list otherwise buries
        // the ServiceMethodResponse past any fixed count.
        bool have=false; SteamMsg best; DWORD start=GetTickCount(); int reads=0;
        while(!have && !cancelled() && GetTickCount()-start<30000){ Bytes raw; if(!recv_dec(raw)){ ghlog("um recv-fail wsa="+std::to_string(WSAGetLastError())+" reads="+std::to_string(reads)); break; } reads++; std::vector<SteamMsg> q; collect(raw.data(),raw.size(),q);
            for(auto&m:q){ if(directQr && m.emsg==EMsg_ClientLogOnResponse)return false;
                if(m.emsg==EMsg_ServiceMethodResponse){
                if(m.js==myjid || (!directQr && m.jt==myjid)){ best=std::move(m); have=true;
                    if(best.eresult!=1) ghlog("um "+method+" er="+std::to_string(best.eresult));
                    break; }
                if(!exactJob && best.emsg==0){ best=m; }   // fallback: first seen
            } }
            (void)reads; }
        if(best.emsg==0 || (exactJob && !have)) return false;
        if(er) *er=best.eresult;
        respbody=std::move(best.body); return true; }

    // ---- QR device auth over this connection (no steamclient engine) ----
    // WebSocket uses Steam's pre-login Authentication service. On TCP keep
    // the anonymous session first, as required by the original CM client.
    // Only the user scans the challenge URL. The refresh token qr_poll may return is
    // a SECRET: callers persist it and scrub it, and nothing here logs it.
    struct QrSession { uint64_t client_id=0; Bytes request_id; std::string url; float interval=5.f; };
    int32_t qr_begin(const std::string& device,QrSession& qs){
        qs = QrSession{};
        Bytes dd; pb_str(dd,1,device); pb_u32(dd,2,1);              // device_details: name, platform SteamClient
        Bytes body; pb_str(body,1,device); pb_u32(body,2,1);         // device_friendly_name, platform_type
        pb_bytes(body,3,dd); pb_str(body,4,"Client");                // device_details, website_id
        Bytes r; int32_t er=2;
        if(!um("Authentication.BeginAuthSessionViaQR#1",body,r,&er,true)) return -1;
        if(er!=1) return er;
        PbReader pr(r.data(),r.size()); uint32_t f,w;
        while(pr.next(f,w)){
            if(f==1&&w==0) qs.client_id=pr.varint();
            else if(f==2&&w==2){ Bytes b=pr.lendelim(); qs.url.assign(b.begin(),b.end()); }
            else if(f==3&&w==2) qs.request_id=pr.lendelim();
            else if(f==4&&w==5){ if(!pr.available(4))return -2; uint32_t v=0; for(int i=0;i<4;i++) v|=(uint32_t)(*pr.p++)<<(8*i); memcpy(&qs.interval,&v,4); }
            else pr.skip(w);
        }
        if (!pr.valid || !qs.client_id || qs.request_id.empty() || qs.request_id.size() > 1024 ||
            qs.url.empty() || qs.url.size() > 2048 || qs.url.find('\0')!=std::string::npos) return -2;
        if (!(qs.interval >= 1.f && qs.interval <= 60.f)) qs.interval=5.f;
        return 1;
    }
    // One poll. Follows challenge rotation in place (qs.client_id / qs.url change;
    // rotated reports it). Returns the EResult; token/account are set only once
    // the user has approved on their phone.
    int32_t qr_poll(QrSession& qs,bool& remote,bool& rotated,std::string& token,std::string& account){
        remote=false; rotated=false;
        Bytes body; pb_u64(body,1,qs.client_id); pb_bytes(body,2,qs.request_id);
        Bytes r; int32_t er=2;
        if(!um("Authentication.PollAuthSessionStatus#1",body,r,&er,true)) return -1;
        if(er!=1) return er;
        PbReader pr(r.data(),r.size()); uint32_t f,w;
        while(pr.next(f,w)){
            if(f==1&&w==0){ uint64_t v=pr.varint(); if(v&&v!=qs.client_id){ qs.client_id=v; rotated=true; } }
            else if(f==2&&w==2){ Bytes b=pr.lendelim(); if(b.size()>1){ qs.url.assign(b.begin(),b.end()); rotated=true; } }
            else if(f==3&&w==2){ Bytes b=pr.lendelim(); token.assign(b.begin(),b.end()); if (!b.empty()) SecureZeroMemory(b.data(),b.size()); }   // refresh_token (SECRET)
            else if(f==5&&w==0) remote=pr.varint()!=0;
            else if(f==6&&w==2){ Bytes b=pr.lendelim(); account.assign(b.begin(),b.end()); }
            else pr.skip(w);
        }
        const bool valid = pr.valid && qs.url.size() <= 2048 && qs.url.find('\0') == std::string::npos &&
            token.find_first_of("\r\n\0",0,3) == std::string::npos &&
            account.find_first_of("\r\n\0",0,3) == std::string::npos;
        if (!r.empty()) SecureZeroMemory(r.data(),r.size());
        return valid ? 1 : -2;
    }
    bool winsockStarted = false;
    static bool wait_socket(SOCKET fd, bool writing, ULONGLONG deadline) {
        while (!cancelled()) {
            const auto now = GetTickCount64();
            if (now >= deadline) return false;
            const auto ms = (std::min)(deadline - now, ULONGLONG{200});
            timeval interval{0, long(ms * 1000)};
            fd_set ready, errors;
            FD_ZERO(&ready); FD_SET(fd, &ready);
            FD_ZERO(&errors); FD_SET(fd, &errors);
            const int n = select(0, writing ? nullptr : &ready, writing ? &ready : nullptr, &errors, &interval);
            if (n == SOCKET_ERROR || (n > 0 && FD_ISSET(fd, &errors))) return false;
            if (n > 0 && FD_ISSET(fd, &ready)) return true;
        }
        return false;
    }

    static bool socket_timeouts(SOCKET fd, DWORD ms) {
        return setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, (const char*)&ms, sizeof(ms)) == 0 &&
               setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, (const char*)&ms, sizeof(ms)) == 0;
    }

    static SOCKET connect_address(const sockaddr* address, int length, ULONGLONG deadline) {
        if (cancelled() || GetTickCount64()>=deadline) return INVALID_SOCKET;
        SOCKET fd=socket(address->sa_family,SOCK_STREAM,IPPROTO_TCP);
        if (fd==INVALID_SOCKET) return INVALID_SOCKET;
        u_long nonblocking=1;
        bool ok=ioctlsocket(fd,FIONBIO,&nonblocking)==0;
        if (ok && ::connect(fd,address,length)==SOCKET_ERROR) {
            const int err=WSAGetLastError();
            int status=0, size=sizeof(status);
            ok=(err==WSAEWOULDBLOCK || err==WSAEINPROGRESS) && wait_socket(fd,true,deadline) &&
                getsockopt(fd,SOL_SOCKET,SO_ERROR,(char*)&status,&size)==0 && status==0;
        }
        nonblocking=0;
        if (ok && ioctlsocket(fd,FIONBIO,&nonblocking)==0 && socket_timeouts(fd,6000)) return fd;
        closesocket(fd);
        return INVALID_SOCKET;
    }

    static SOCKET connect_cm(const CmEndpoint& endpoint, ULONGLONG deadline) {
        if (cancelled() || GetTickCount64()>=deadline) return INVALID_SOCKET;
        // Valve normally supplies numeric TCP endpoints. A literal requires
        // no namespace provider and can go directly to the socket.
        char* end=nullptr;
        const unsigned long number=strtoul(endpoint.port.c_str(),&end,10);
        if (!number || number>65535 || *end) return INVALID_SOCKET;
        sockaddr_in v4{};
        if (InetPtonA(AF_INET,endpoint.host.c_str(),&v4.sin_addr)==1) {
            v4.sin_family=AF_INET; v4.sin_port=htons((u_short)number);
            return connect_address((sockaddr*)&v4,sizeof(v4),deadline);
        }
        sockaddr_in6 v6{};
        if (InetPtonA(AF_INET6,endpoint.host.c_str(),&v6.sin6_addr)==1) {
            v6.sin6_family=AF_INET6; v6.sin6_port=htons((u_short)number);
            return connect_address((sockaddr*)&v6,sizeof(v6),deadline);
        }
        const std::wstring host(endpoint.host.begin(),endpoint.host.end());
        const std::wstring port(endpoint.port.begin(),endpoint.port.end());
        ADDRINFOEXW hints{};
        hints.ai_family=AF_UNSPEC; hints.ai_socktype=SOCK_STREAM; hints.ai_protocol=IPPROTO_TCP;
        ADDRINFOEXW* resolved=nullptr;
        OVERLAPPED query{};
        query.hEvent=WSACreateEvent(); // manual-reset completion event
        if (query.hEvent==WSA_INVALID_EVENT) return INVALID_SOCKET;
        HANDLE operation=nullptr;
        int result=GetAddrInfoExW(host.c_str(),port.c_str(),NS_DNS,nullptr,&hints,&resolved,nullptr,
                                  &query,nullptr,&operation);
        if (result==WSA_IO_PENDING) {
            DWORD wait=WAIT_TIMEOUT;
            while (!cancelled() && wait==WAIT_TIMEOUT) {
                const auto now=GetTickCount64();
                if (now>=deadline) break;
                wait=WaitForSingleObject(query.hEvent,(DWORD)(std::min)(deadline-now,ULONGLONG{200}));
            }
            if (wait==WAIT_OBJECT_0) {
                result=GetAddrInfoExOverlappedResult(&query);
            } else {
                // The provider still owns the result and OVERLAPPED until it
                // signals completion, including when cancellation races a reply.
                GetAddrInfoExCancel(&operation);
                WaitForSingleObject(query.hEvent,INFINITE);
                result=WSA_E_CANCELLED;
            }
        }
        WSACloseEvent(query.hEvent);
        SOCKET connected=INVALID_SOCKET;
        if (result==0) {
            for (auto* addr=resolved; addr && !cancelled() && GetTickCount64()<deadline; addr=addr->ai_next) {
                // Leave time for the other family if its route is available.
                const auto limit=addr->ai_next ? (std::min)(deadline,GetTickCount64()+1500) : deadline;
                connected=connect_address(addr->ai_addr,int(addr->ai_addrlen),limit);
                if (connected!=INVALID_SOCKET) break;
            }
        } else ghlog("CM hostname lookup failed result="+std::to_string(result));
        if (resolved) FreeAddrInfoExW(resolved);
        return connected;
    }

    // Handshake packets are small and plaintext. Check their length before
    // allocating, and keep one deadline through fragmented reads.
    bool handshake_frame(SteamMsg& msg, ULONGLONG deadline) {
        auto read = [&](uint8_t* to, size_t count) {
            while (count) {
                if (!wait_socket(s,false,deadline)) return false;
                const int n=recv(s,(char*)to,(int)count,0);
                if (n<=0) return false;
                to+=n; count-=size_t(n);
            }
            return true;
        };
        uint8_t header[8], payload[512];
        if (!read(header,sizeof(header)) || memcmp(header+4,"VT01",4)) return false;
        uint32_t count=0; memcpy(&count,header,4);
        return count>=20 && count<=sizeof(payload) && read(payload,count) && parse_frame(payload,count,msg);
    }

    bool secure_cm(ULONGLONG deadline) {
        SteamMsg request;
        if (!handshake_frame(request,deadline) || request.emsg!=EMsg_ChannelEncryptRequest ||
            request.body.size()<8 || request.body.size()>8+54) return false;
        uint32_t version, universe;
        memcpy(&version,request.body.data(),4); memcpy(&universe,request.body.data()+4,4);
        if (version!=1 || universe!=1) return false; // This client uses Steam's public-universe key.
        uint8_t sk[32];
        if (!gen_random(sk,sizeof(sk))) return false;
        Bytes oaep(sk,sk+32);
        oaep.insert(oaep.end(),request.body.begin()+8,request.body.end());
        Bytes enc;
        if (!rsa_oaep_encrypt(oaep,enc) || enc.size()!=128) return false;
        Bytes resp=make_nonproto_hdr(EMsg_ChannelEncryptResponse);
        auto append32=[&](uint32_t v) { const auto* p=(const uint8_t*)&v; resp.insert(resp.end(),p,p+4); };
        append32(version); append32((uint32_t)enc.size());
        resp.insert(resp.end(),enc.begin(),enc.end());
        append32((uint32_t)crc32(0,enc.data(),(uInt)enc.size())); append32(0);
        if (cancelled() || !wait_socket(s,true,deadline) || !send_message(resp)) return false;
        SteamMsg result;
        if (!handshake_frame(result,deadline) || result.emsg!=EMsg_ChannelEncryptResult || result.body.size()<4)
            return false;
        uint32_t er=0; memcpy(&er,result.body.data(),4);
        if (er!=1 || !socket_timeouts(s,25000)) return false;
        memcpy(key,sk,sizeof(key)); memcpy(hmac,sk,sizeof(hmac));
        authenticatedChannel = request.body.size() >= 8 + 16;
        secured=true;
        return true;
    }

    void close_channel() {
        ws.reset();
        if (s!=INVALID_SOCKET) { closesocket(s); s=INVALID_SOCKET; }
        secured=authenticatedChannel=directQr=false;
        SecureZeroMemory(key,sizeof(key));
        SecureZeroMemory(hmac,sizeof(hmac));
    }
    bool hello() {
        Bytes body;
        pb_u32(body,1,Protocol);
        return send_enc(build_proto_frame(EMsg_ClientHello,{},body));
    }

    // No login data is sent until the transport has authenticated the peer.
    // A local loopback fixture can stop after the transport handshake.
    bool try_channels(const std::vector<CmEndpoint>& candidates, bool greet=false) {
        return TryCmEndpoints(candidates,[&](const CmEndpoint& endpoint) {
            if (endpoint.websocket) {
                ws=std::make_unique<CmWebSocket>();
                ws->cancel=cancelled;
                if (ws->open(endpoint)) {
                    secured=authenticatedChannel=true;
                    if (!greet || hello()) return true;
                }
                ghlog("CM secure WebSocket connection failed");
            } else {
                s=connect_cm(endpoint,GetTickCount64()+4000);
                if (s!=INVALID_SOCKET && secure_cm(GetTickCount64()+6000) && (!greet || hello())) return true;
                ghlog(s==INVALID_SOCKET ? "CM TCP connection failed" : "CM secure channel failed");
            }
            close_channel();
            return false;
        },cancelled);
    }

    bool connect_and_secure(bool qr=false, unsigned round=0) {
        if (secured) return s!=INVALID_SOCKET || (ws && ws->active());
        if (cancelled()) return false;
        WSADATA wsa{};
        if (WSAStartup(MAKEWORD(2,2),&wsa)!=0) return false;
        winsockStarted=true;
        auto directory=ReadCmDirectory();
        if (directory.empty() && !cancelled()) directory=ReadCmDirectory(true);
        directoryUnavailable=directory.empty();
        if (directoryUnavailable) ghlog("CM directory unavailable, trying Steam bootstrap servers");
        auto routes=CmRoutes(directory,qr && round%2==0,round);
        // Give the other transport a turn even when the first server accepts
        // connections but fails during sign-in. Keep QR startup bounded.
        if (qr && routes.size()>2) routes.resize(2);
        const bool ok=try_channels(routes,true);
        if (!ok) { WSACleanup(); winsockStarted=false; }
        directQr=ok && qr && ws!=nullptr;
        return ok;
    }
    void parse_licenses(const Bytes& body){
        PbReader r(body.data(),body.size()); uint32_t f,w;
        while(r.next(f,w)){ if(w==2&&(f==2||f==3)){ Bytes lic=r.lendelim(); PbReader lr(lic.data(),lic.size()); uint32_t lf,lw; uint32_t pkg=0;
                while(lr.next(lf,lw)){ if(lw==0){ uint64_t v=lr.varint(); if(lf==1)pkg=(uint32_t)v; } else lr.skip(lw); }
                if(pkg)licenses.push_back(pkg);
            } else r.skip(w); }
    }
    static int32_t read_logon_result(const Bytes& body) {
        PbReader reader(body.data(),body.size());
        uint32_t field, wire;
        uint64_t result=0;
        bool seen=false;
        while(reader.next(field,wire)) {
            if(field!=1) { reader.skip(wire); continue; }
            if(seen || wire!=0) return 0;
            seen=true;
            result=reader.varint();
        }
        return reader.valid && seen && result<=INT32_MAX ? static_cast<int32_t>(result) : 0;
    }
    bool await_logon(){
        bool logged=false, ok=false; int after=0;
        for(int i=0;i<300;i++){ Bytes raw; if(!recv_dec(raw))break; std::vector<SteamMsg> q; collect(raw.data(),raw.size(),q);
            for(auto&m:q){
                if(m.emsg==EMsg_ClientLogOnResponse){ if(m.steamid)steamid=m.steamid; sessionid=m.sessionid;   // don't clobber our sid with a 0 header
                    logonResult = read_logon_result(m.body);
                    logged=true; ok=(logonResult==1);
                    ghlog("logon-resp er="+std::to_string(logonResult)); }
                else if(m.emsg==EMsg_ClientLicenseList){ parse_licenses(m.body); }
            }
            if(logged){ if(!ok)return false; if(!want_licenses||!licenses.empty())break; if(++after>=60)break; }   // read on for the license list (token login only)
        }
        return ok;
    }
    bool login_anon(){
        Bytes body, h=header();
        pb_u32(h,2,0);
        pb_u32(body,1,Protocol); pb_u32(body,3,0); pb_str(body,6,"english"); pb_u32(body,7,20);
        return send_enc(build_proto_frame(EMsg_ClientLogon,h,body)) && await_logon();
    }
    // Token logon. account_name (field 50) is REQUIRED for a full USER session — without it the
    // CM auths a degraded session and Player.* service calls return InvalidSteamID (JavaSteam
    // always sets accountName + accessToken). Also send client_os_type + machine fields.
    bool login_token(uint64_t sid,const std::string& token,const std::string& account=""){
        logonResult=0;
        rejectedCurrentLogin=false;
        steamid=sid; want_licenses=true; Bytes body;
        pb_u32(body,1,Protocol);                       // protocol_version
        pb_u32(body,5,1561159470);                  // client_package_version
        pb_u32(body,7,20);                          // client_os_type (Windows)
        pb_bool(body,8,true);                        // should_remember_password
        if(!account.empty()) pb_str(body,50,account); // account_name  <-- the fix
        pb_bool(body,102,true);                      // supports_rate_limit_response
        pb_str(body,108,token);                      // access_token (refresh token)
        if(!send_enc(build_proto_frame(EMsg_ClientLogon,header(),body))) return false;
        if(await_logon()) return true;
        if(secured && authenticatedChannel && sid && !token.empty() && saved_login_needs_qr(logonResult))
            rejectedCurrentLogin = !g_rejectSavedLogin || g_rejectSavedLogin(sid, token, account);
        return false;
    }
    bool get_depot_key(uint32_t app,uint32_t depot,Bytes& out,bool* denied=nullptr){
        if(denied) *denied=false;
        Bytes body; pb_u32(body,1,depot); pb_u32(body,2,app); if(!send_enc(build_proto_frame(EMsg_ClientGetDepotDecryptionKey,header(jobid++),body)))return false;
        for (int i=0; i<60; ++i) {
            Bytes raw;
            if (!recv_dec(raw)) return false;
            std::vector<SteamMsg> messages;
            collect(raw.data(), raw.size(), messages);
            for (auto& message : messages) {
                if (message.emsg != EMsg_ClientGetDepotDecryptionKeyResponse) continue;
                PbReader reader(message.body.data(), message.body.size());
                uint32_t f,w,replyDepot=0;
                int32_t result=0;
                Bytes key;
                while (reader.next(f,w)) {
                    if (f==1 && w==0) result=static_cast<int32_t>(reader.varint());
                    else if (f==2 && w==0) replyDepot=static_cast<uint32_t>(reader.varint());
                    else if (f==3 && w==2) key=reader.lendelim();
                    else reader.skip(w);
                }
                if (!reader.valid) return false;
                if (replyDepot && replyDepot!=depot) continue;
                if (result!=1) {
                    // EResult::AccessDenied or InsufficientPrivilege.
                    if (denied) *denied = result==15 || result==24;
                    return false;
                }
                if (key.size()!=32) return false;
                out=std::move(key);
                return true;
            }
        }
        return false;
    }
    bool get_content_servers(std::vector<std::string>& out){
        Bytes body; pb_u32(body,1,0); pb_u32(body,2,20); Bytes resp; if(!um("ContentServerDirectory.GetServersForSteamPipe#1",body,resp))return false;
        PbReader r(resp.data(),resp.size()); uint32_t f,w;
        while(r.next(f,w)){ if(f==1&&w==2){ Bytes srv=r.lendelim(); PbReader sr(srv.data(),srv.size()); uint32_t sf,sw; std::string host;
            while(sr.next(sf,sw)){ if(sf==8&&sw==2){Bytes b=sr.lendelim();host.assign(b.begin(),b.end());} else sr.skip(sw);} if(!host.empty())out.push_back(host); } else r.skip(w); } return !out.empty();
    }
    bool get_manifest_code(uint32_t app,uint32_t depot,uint64_t manifest,const std::string& branch,uint64_t& out){
        Bytes body; pb_u32(body,1,app); pb_u32(body,2,depot); pb_u64(body,3,manifest); pb_str(body,4,branch); Bytes resp; if(!um("ContentServerDirectory.GetManifestRequestCode#1",body,resp))return false;
        PbReader r(resp.data(),resp.size()); uint32_t f,w; out=0; while(r.next(f,w)){if(f==1&&w==0)out=r.varint();else r.skip(w);} return out!=0;
    }
    // PICS access token for an app (CMsgClientPICSAccessTokenRequest, EMsg 8905->8906). Many
    // apps need this token in the ProductInfo request or they come back missing_token. Returns
    // true if a response arrived (tok=0 means the app is public / token denied -- still usable).
    bool pics_access_token(uint32_t app,uint64_t& tok){
        tok=0; Bytes body; pb_u32(body,2,app);                    // appids = repeated field 2
        if(!send_enc(build_proto_frame(EMsg_ClientPICSAccessTokenRequest,header(jobid++),body)))return false;
        DWORD start=GetTickCount();
        while(GetTickCount()-start<20000){ Bytes raw; if(!recv_dec(raw))return false; std::vector<SteamMsg> q; collect(raw.data(),raw.size(),q);
            for(auto&m:q) if(m.emsg==EMsg_ClientPICSAccessTokenResponse){ PbReader r(m.body.data(),m.body.size()); uint32_t f,w;
                while(r.next(f,w)){ if(f==3&&w==2){ Bytes at=r.lendelim(); PbReader ar(at.data(),at.size()); uint32_t af,aw; uint32_t aid=0; uint64_t t=0;
                        while(ar.next(af,aw)){ if(af==1&&aw==0)aid=(uint32_t)ar.varint(); else if(af==2&&aw==0)t=ar.varint(); else ar.skip(aw); }
                        if(aid==app)tok=t; }
                    else r.skip(w); }
                return true; } }
        return false;
    }
    // PICS product info for an app (EMsg 8903->8904) -> the appinfo TEXT VDF (vdf). Handles
    // both inline delivery (AppInfo.buffer, drop trailing NUL) and HTTP delivery for large apps
    // (http_host + sha -> https://host/appinfo/<app>/sha/<hex>.txt.gz, gzip'd text VDF).
    bool pics_product_info(uint32_t app,uint64_t tok,Bytes& vdf){
        Bytes ai; pb_u32(ai,1,app); if(tok)pb_u64(ai,2,tok);      // AppInfo{ appid=1, access_token=2 }
        Bytes body; pb_bytes(body,2,ai); pb_bool(body,3,false);   // apps = repeated field 2; meta_data_only=false
        if(!send_enc(build_proto_frame(EMsg_ClientPICSProductInfoRequest,header(jobid++),body)))return false;
        DWORD start=GetTickCount();
        while(GetTickCount()-start<30000){ Bytes raw; if(!recv_dec(raw))return false; std::vector<SteamMsg> q; collect(raw.data(),raw.size(),q);
            for(auto&m:q){ if(m.emsg!=EMsg_ClientPICSProductInfoResponse)continue;
                std::string httpHost; Bytes sha; uint32_t sz=0; PbReader r(m.body.data(),m.body.size()); uint32_t f,w;
                while(r.next(f,w)){ if(f==1&&w==2){ Bytes appi=r.lendelim(); PbReader ar(appi.data(),appi.size()); uint32_t af,aw; uint32_t aid=0; Bytes buf,sh; uint32_t s2=0;
                        while(ar.next(af,aw)){ if(af==1&&aw==0)aid=(uint32_t)ar.varint(); else if(af==4&&aw==2)sh=ar.lendelim(); else if(af==5&&aw==2)buf=ar.lendelim(); else if(af==7&&aw==0)s2=(uint32_t)ar.varint(); else ar.skip(aw); }
                        if(aid==app){ if(!buf.empty()){ if(buf.back()==0)buf.pop_back(); vdf=std::move(buf); return true; } sha=sh; sz=s2; } }
                    else if(f==8&&w==2){ Bytes b=r.lendelim(); httpHost.assign(b.begin(),b.end()); }
                    else r.skip(w); }
                if(!httpHost.empty()&&!sha.empty()){ char sh[64]={0}; for(size_t i=0;i<sha.size();i++)sprintf(sh+i*2,"%02x",sha[i]);
                    char path[128]; sprintf(path,"/appinfo/%u/sha/%s.txt.gz",app,sh);
                    Bytes gz=http_fetch(towide(httpHost),towide(path)); Bytes txt; if(!gz.empty()&&gunzip(gz,0,txt)){ vdf=std::move(txt); return true; }
                    ghlog("pics http-appinfo fetch failed host="+httpHost); }
            }
        }
        return false;
    }
    // Resolve an app's downloadable depots+public-branch manifests (access token -> product info -> VDF walk).
    bool get_app_depots(uint32_t app,const std::string& branch,std::vector<DepotInfo>& out){
        uint64_t tok=0; pics_access_token(app,tok);              // best-effort; 0 = public app
        Bytes vdf; if(!pics_product_info(app,tok,vdf)){ ghlog("pics no appinfo app="+std::to_string(app)); return false; }
        parse_app_depots_vdf(vdf,branch,out);
        // depotfromapp: take the manifest from the owning app's own depot entry (that app's
        // public branch -- our branch name means nothing there). One appinfo fetch per owner.
        std::vector<std::pair<uint32_t,std::vector<DepotInfo>>> owners;
        for(size_t i=0;i<out.size();){
            DepotInfo& di=out[i]; if(!di.app){ i++; continue; }
            std::vector<DepotInfo>* od=nullptr; for(auto& o:owners) if(o.first==di.app) od=&o.second;
            if(!od){ owners.emplace_back(di.app,std::vector<DepotInfo>()); od=&owners.back().second;
                uint64_t otok=0; pics_access_token(di.app,otok); Bytes ov;
                if(pics_product_info(di.app,otok,ov)) parse_app_depots_vdf(ov,"public",*od);
                else ghlog("pics no appinfo owner app="+std::to_string(di.app)); }
            bool found=false;
            for(auto& o:*od) if(o.depot==di.depot&&!o.app&&o.manifest){ di.manifest=o.manifest; di.branch=o.branch; found=true; break; }
            ghlog("pics depot "+std::to_string(di.depot)+" fromapp="+std::to_string(di.app)+(found?" manifest="+std::to_string(di.manifest):" UNRESOLVED"));
            // Retain unresolved shared depots. After checking entitlement the
            // installer can distinguish optional unowned content from a missing manifest.
            ++i; }
        ghlog("pics app="+std::to_string(app)+" depots="+std::to_string(out.size()));
        return !out.empty();
    }
    // Owned library via Player.GetOwnedGames#1 (needs a token login so the ServiceMethod
    // header carries our authenticated steamid+session -- the engine's own unified-message
    // path returns InvalidSteamID). include_appinfo=true -> names in the same response.
    // CPlayer_GetOwnedGames_Request { uint64 steamid=1; bool include_appinfo=2;
    //   bool include_played_free_games=3; }  Response { repeated Game games=2 { int32 appid=1;
    //   string name=2; uint32 playtime_2weeks=3; uint32 playtime_forever=4; uint32 rtime_last_played=11 } }.
    bool list_owned_games(uint64_t sid,std::vector<OwnedGame>& out){
        ghlog("list_owned licenses(pkgs)="+std::to_string(licenses.size()));
        // Player.GetOwnedGames#1 (matches GameNative/JavaSteam): appid + name in one call.
        // CRITICAL: request-body steamid is `uint64` = VARINT (pb_u64), NOT fixed64 -- unlike the
        // CMsgProtoBufHeader steamid which IS fixed64. Sending fixed64 here is a wiretype mismatch
        // the service reads as steamid=0 -> InvalidSteamID(19). include_appinfo=2, played_free=3,
        // free_sub=5, extended_appinfo=8 (field 7 is `language`, a string).
        Bytes body; pb_u64(body,1,sid); pb_bool(body,2,true); pb_bool(body,5,true); pb_bool(body,8,true);
        // Ask for subscribed games, without adding titles solely for past free play.
        pb_bool(body,3,false);
        Bytes resp;
        int32_t result = 0;
        if(!um("Player.GetOwnedGames#1",body,resp,&result,true) || result != 1)return false;
        PbReader r(resp.data(),resp.size()); uint32_t f,w;
        while(r.next(f,w)){
            if(f==2&&w==2){ Bytes g=r.lendelim(); PbReader gr(g.data(),g.size()); uint32_t gf,gw; OwnedGame og;
                while(gr.next(gf,gw)){
                    if(gf==1&&gw==0)og.app=(uint32_t)gr.varint();
                    else if(gf==2&&gw==2){Bytes b=gr.lendelim();og.name.assign(b.begin(),b.end());}
                    // The three figures that used to be skipped. Varints, all of
                    // them; a wiretype that is not varint means a field we have
                    // guessed wrong about, so it is skipped rather than coerced.
                    else if(gf==3&&gw==0)og.play2Weeks=(uint32_t)gr.varint();
                    else if(gf==4&&gw==0)og.playForever=(uint32_t)gr.varint();
                    else if(gf==11&&gw==0)og.lastPlayed=(uint32_t)gr.varint();
                    else gr.skip(gw); }
                if(og.app)out.push_back(og); }
            else r.skip(w);
        }
        ghlog("list_owned games="+std::to_string(out.size()));
        return true;
    }
};

struct CmConnectionCleanup {
    CmClient& client;
    void close() {
        client.close_channel();
        if (client.winsockStarted) {
            WSACleanup();
            client.winsockStarted = false;
        }
    }
    ~CmConnectionCleanup() { close(); }
};

// Authenticate with Steam and read the owned games for this account.
inline int ListOwnedGames(uint64_t sid,const std::string& token,const std::string& account,std::vector<OwnedGame>& out){
    if(!sid||token.empty())return -10;
    CmClient c;
    CmConnectionCleanup connection{c};
    if (!c.connect_and_secure() || !c.login_token(sid,token,account)) {
        return c.rejectedCurrentLogin ? -2 : -1;
    }
    return c.list_owned_games(sid,out) ? 0 : -3;
}

// A fresh session per GET remains the legacy path. Only depot chunk GETs in
// an opted-in acquisition share this transport; metadata never enters its pool.
struct WinHttpCdnTransport {
    using Handle = HINTERNET;
    bool legacy;
    size_t bodyLimit = SIZE_MAX;
    const std::atomic<bool>* stop = nullptr;
    TransferMetrics* metrics = nullptr;

    Handle openSession() {
        Handle session = WinHttpOpen(L"gh", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0);
        // A stall must eventually advance to the next host.
        if (session) WinHttpSetTimeouts(session, 15000, 15000, 30000, stop ? 15000 : 60000);
        return session;
    }
    Handle connect(Handle session, const std::wstring& host) {
        return WinHttpConnect(session, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
    }
    void close(Handle handle) { WinHttpCloseHandle(handle); }

    Bytes get(Handle connection, const std::wstring& path) {
        std::unique_ptr<void, decltype(&WinHttpCloseHandle)> request(
            WinHttpOpenRequest(connection, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER,
                               WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE), &WinHttpCloseHandle);
        if (!request) return {};
        if (legacy) {
            DWORD flags = SECURITY_FLAG_IGNORE_UNKNOWN_CA | SECURITY_FLAG_IGNORE_CERT_CN_INVALID |
                          SECURITY_FLAG_IGNORE_CERT_DATE_INVALID | SECURITY_FLAG_IGNORE_CERT_WRONG_USAGE;
            WinHttpSetOption(request.get(), WINHTTP_OPTION_SECURITY_FLAGS, &flags, sizeof(flags));
        }
        DWORD status = 0;
        DWORD size = sizeof(status);
        if (!WinHttpSendRequest(request.get(), nullptr, 0, nullptr, 0, 0, 0) ||
            !WinHttpReceiveResponse(request.get(), nullptr) ||
            !WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                 WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX) ||
            status != 200) return {};

        return readBody(request.get());
    }

    Bytes readBody(Handle request) const {
        if (stop && stop->load()) return {};
        auto read = [&](uint8_t* dest, size_t capacity) -> ptrdiff_t {
            DWORD received = 0;
            if ((stop && stop->load()) ||
                !WinHttpReadData(request, dest, static_cast<DWORD>(capacity), &received)) return -1;
            if (received && metrics) metrics->AddNetworkBytes(received);
            return received;
        };
        DWORD length = 0, size = sizeof(length);
        const bool hasLength = WinHttpQueryHeaders(request, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER,
                                                   WINHTTP_HEADER_NAME_BY_INDEX, &length, &size, WINHTTP_NO_HEADER_INDEX) != 0;
        if (hasLength && bodyLimit != SIZE_MAX && !legacy)
            return read_sized_chunk(length, bodyLimit, read);

        // A nonempty result ends CDN retries. Never return a manifest prefix
        // after a failed read or short EOF, even on a one-shot connection.
        if (hasLength && length > bodyLimit) return {};
        const size_t limit = hasLength ? length : bodyLimit;
        Bytes body;
        if (bodyLimit != SIZE_MAX) body.reserve(bodyLimit);
        uint8_t buffer[16384];
        for (;;) {
            const auto count = read(buffer, sizeof(buffer));
            if (!count) break;
            if (count < 0 || static_cast<size_t>(count) > limit - body.size()) return {};
            body.insert(body.end(), buffer, buffer + count);
        }
        if (hasLength && body.size() != length) return {};
        return body;
    }
};

using WinHttpCdnConnection = CdnConnection<WinHttpCdnTransport>;

inline Bytes http_fetch(const std::wstring& host, const std::wstring& path) {
    WinHttpCdnTransport legacy{true};
    WinHttpCdnConnection once(legacy);
    return once.get(host, path);
}

inline Bytes http_fetch_retry(const std::vector<std::string>& servers, const char* path,
                              TransferMetrics* metrics = nullptr) {
    if (!path) return {};
    const auto widePath = towide(path);
    return cdn_get_with_retry(servers, [&](const std::string& host) {
        const auto wideHost = towide(host);
        WinHttpCdnTransport transport{true};
        transport.metrics = metrics;
        WinHttpCdnConnection request(transport);
        return request.get(wideHost, widePath);
    }, cancelled);
}
struct Chunk { Bytes sha; uint64_t offset=0; uint32_t cb_original=0,cb_compressed=0,crc=0; };
struct FileEntry { std::string name; uint64_t size=0; uint32_t flags=0; std::string linktarget; Bytes sha_content; std::vector<Chunk> chunks; };
inline bool parse_manifest(const Bytes& man,std::vector<FileEntry>& files,bool& filenames_encrypted){
    filenames_encrypted=false; bool payloadSeen=false; size_t off=0;
    while(off+4<=man.size()){
        uint32_t magic; memcpy(&magic,&man[off],4); off+=4; if(magic==0x32C415ABu) return off==man.size() && payloadSeen;
        if(off+4>man.size())break; uint32_t seclen; memcpy(&seclen,&man[off],4); off+=4; if(seclen>man.size()-off)break;
        if(magic==0x71F617D0u){ payloadSeen=true; PbReader pr(man.data()+off,seclen); uint32_t f,w;
            while(pr.next(f,w)){ if(f==1&&w==2){ Bytes mp=pr.lendelim(); PbReader mr(mp.data(),mp.size()); uint32_t mf,mw; FileEntry fe;
                while(mr.next(mf,mw)){ if(mf==1&&mw==2){Bytes b=mr.lendelim();fe.name.assign(b.begin(),b.end());}
                    else if(mf==2&&mw==0)fe.size=mr.varint(); else if(mf==3&&mw==0)fe.flags=(uint32_t)mr.varint();
                    else if(mf==5&&mw==2)fe.sha_content=mr.lendelim();
                    else if(mf==7&&mw==2){Bytes b=mr.lendelim();fe.linktarget.assign(b.begin(),b.end());}
                    else if(mf==6&&mw==2){ Bytes ck=mr.lendelim(); PbReader cr(ck.data(),ck.size()); uint32_t cf,cw; Chunk c;
                        while(cr.next(cf,cw)){
                            if(cf==1&&cw==2)c.sha=cr.lendelim();
                            else if(cf==2&&cw==5){ if(!cr.available(4)) return false; memcpy(&c.crc,cr.p,4); cr.p+=4; }
                            else if(cf==3&&cw==0)c.offset=cr.varint();
                            else if(cf==4&&cw==0)c.cb_original=(uint32_t)cr.varint();
                            else if(cf==5&&cw==0)c.cb_compressed=(uint32_t)cr.varint();
                            else cr.skip(cw);
                        } if(!cr.valid) return false; fe.chunks.push_back(c);
                    } else mr.skip(mw); } if(!mr.valid) return false; files.push_back(std::move(fe)); } else pr.skip(w); }
            if(!pr.valid) return false;
        } else if(magic==0x1F4812BEu){ PbReader pr(man.data()+off,seclen); uint32_t f,w; while(pr.next(f,w)){ if(f==4&&w==0)filenames_encrypted=pr.varint()!=0; else pr.skip(w); } if(!pr.valid) return false; }
        off+=seclen;
    }
    return false; // Incomplete section or missing manifest end marker.
}
inline bool prepare_manifest_names(std::vector<FileEntry>& files, bool encrypted, const Bytes& key) {
    for (auto& file : files) {
        if (encrypted) {
            Bytes decoded;
            if (key.size() != 32 || !sym_decrypt(key.data(), b64decode(file.name), decoded)) return false;
            while (!decoded.empty() && decoded.back() == 0) decoded.pop_back();
            file.name.assign(decoded.begin(), decoded.end());
        }
        std::replace(file.name.begin(), file.name.end(), '/', '\\');
        if (file.flags & FLAG_DIRECTORY) {
            while (!file.name.empty() && file.name.back() == '\\') file.name.pop_back();
        }
        if (file.name.empty() || file.name.find(':') != std::string::npos ||
            file.name.find('\0') != std::string::npos) return false;
        size_t start = 0;
        while (true) {
            const auto next = file.name.find('\\', start);
            const auto part = std::string_view(file.name).substr(start, next - start);
            if (part.empty() || part == "." || part == "..") return false;
            if (next == std::string::npos) break;
            start = next + 1;
        }
    }
    return true;
}

inline bool installable_file(const FileEntry& file) {
    return !(file.flags & (FLAG_DIRECTORY | FLAG_SYMLINK));
}

struct InstallTotals {
    int files = 0, chunks = 0;
    uint64_t bytes = 0;

    // Count only the effective manifest, after cross-depot overlays resolve.
    bool Count(const FileEntry& file) {
        if (!installable_file(file)) return true;
        if (files == INT_MAX || file.chunks.size() > static_cast<size_t>(INT_MAX - chunks) ||
            file.size > UINT64_MAX - bytes) return false;
        ++files;
        chunks += static_cast<int>(file.chunks.size());
        bytes += file.size;
        return true;
    }
};

// Bytes already under a folder (resumed files need no new space).
inline uint64_t folder_bytes(const std::wstring& dir){
    uint64_t n=0; WIN32_FIND_DATAW fd; HANDLE f=FindFirstFileW((dir+L"\\*").c_str(),&fd);
    if(f==INVALID_HANDLE_VALUE) return 0;
    do { if(!wcscmp(fd.cFileName,L".")||!wcscmp(fd.cFileName,L"..")) continue;
        if(fd.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT) continue;
        if(fd.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY) n+=folder_bytes(dir+L"\\"+fd.cFileName);
        else n+=((uint64_t)fd.nFileSizeHigh<<32)|fd.nFileSizeLow; } while(FindNextFileW(f,&fd));
    FindClose(f); return n;
}
// Free space DownloadApp leaves on the games drive (Tsushima's spill file and the
// Workshop live there too).
inline uint64_t g_dlReserve = 2ull << 30;
// Charge growing install trees against the same volume's free space. The check
// and registration are one operation even when two downloads finish metadata together.
struct InstallSpaceCheck {
    uint64_t need = 0, available = 0, shortfall = 0;
    bool measured = false;
};

class InstallSpace {
    inline static std::mutex mutex;
    inline static std::vector<const InstallSpace*> active;
    std::vector<std::pair<std::wstring, uint64_t>> files;
    std::wstring directory;
    wchar_t drive = 0;

    uint64_t Needed() const {
        uint64_t remaining = 0;
        for (const auto& file : files) {
            WIN32_FILE_ATTRIBUTE_DATA info{};
            uint64_t used = 0;
            if (GetFileAttributesExW(file.first.c_str(), GetFileExInfoStandard, &info) &&
                !(info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT |
                                            FILE_ATTRIBUTE_SPARSE_FILE | FILE_ATTRIBUTE_COMPRESSED)))
                used = (uint64_t(info.nFileSizeHigh) << 32) | info.nFileSizeLow;
            const auto missing = file.second - (std::min)(file.second, used);
            if (UINT64_MAX - remaining < missing) return UINT64_MAX;
            remaining += missing;
        }
        return remaining;
    }
    InstallSpaceCheck MeasureLocked() const {
        InstallSpaceCheck check;
        check.need = Needed();
        // Read outstanding work before free space. A running job may grow while
        // these snapshots are taken: its write must count in at least one.
        std::vector<uint64_t> pending;
        for (const auto* other : active) {
            if (other == this || (drive && other->drive && drive != other->drive)) continue;
            pending.push_back(other->Needed());
        }
        ULARGE_INTEGER free{};
        if (!GetDiskFreeSpaceExW(directory.c_str(), &free, nullptr, nullptr)) return check;
        check.measured = true;
        check.available = free.QuadPart;
        uint64_t left = check.available;
        // Subtract the available bytes first so near-limit manifests cannot wrap
        // the sum or understate how much space two in-progress installs require.
        auto charge = [&](uint64_t bytes) {
            const uint64_t covered = (std::min)(left, bytes);
            left -= covered;
            check.shortfall += (std::min)(UINT64_MAX - check.shortfall, bytes - covered);
        };
        charge(g_dlReserve);
        charge(check.need);
        for (const auto bytes : pending) charge(bytes);
        return check;
    }
public:
    void Add(std::wstring path, uint64_t size) {
        if (size) files.emplace_back(std::move(path), size);
    }
    InstallSpaceCheck Reserve(const std::wstring& parent) {
        directory = parent;
        drive = parent.size() > 1 && parent[1] == L':' ? towupper(parent[0]) : 0;
        std::lock_guard lock(mutex);
        const auto check = MeasureLocked();
        if (!check.shortfall) active.push_back(this);
        return check;
    }
    InstallSpaceCheck Recheck() const {
        std::lock_guard lock(mutex);
        return MeasureLocked();
    }
    ~InstallSpace() {
        std::lock_guard lock(mutex);
        active.erase(std::remove(active.begin(), active.end(), this), active.end());
    }
};
// Depots DownloadApp leaves out (the title config's steamSkipDepots, set by the add-on).
inline thread_local std::vector<uint32_t> g_dlSkipDepots;
inline void mkdirs(const std::wstring& path){ std::wstring cur; for(size_t i=0;i<path.size();i++){ wchar_t c=path[i]; cur+=c; if(c==L'\\'||c==L'/') CreateDirectoryW(cur.c_str(),NULL); } }
inline bool ensure_manifest_directory(const std::wstring& path) {
    mkdirs(path + L"\\");
    const DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY);
}
inline std::wstring towide(const std::string& s){ int n=MultiByteToWideChar(CP_UTF8,0,s.c_str(),-1,NULL,0); std::wstring w(n?n-1:0,0); if(n)MultiByteToWideChar(CP_UTF8,0,s.c_str(),-1,&w[0],n); return w; }
inline uint64_t existing_size(const std::wstring& path){
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if(!GetFileAttributesExW(path.c_str(),GetFileExInfoStandard,&fad)) return (uint64_t)-1;
    ULARGE_INTEGER u; u.LowPart=fad.nFileSizeLow; u.HighPart=fad.nFileSizeHigh; return u.QuadPart;
}
inline std::string manifest_path_key(std::string path) {
    for (char& ch : path) {
        if (ch == '/') ch = '\\';
        if (ch >= 'A' && ch <= 'Z') ch += 'a' - 'A';
    }
    return path;
}
// The same path can occur more than once in a depot. Keep
// the mapping with more chunks so a later empty CREATE_ALWAYS cannot wipe a PE.
inline void merge_file_entries(std::vector<FileEntry>& files) {
    std::unordered_map<std::string, size_t> destinations;
    destinations.reserve(files.size());
    size_t unique = 0;
    for (size_t i = 0; i < files.size(); ++i) {
        auto& entry = files[i];
        const auto [position, inserted] = destinations.emplace(manifest_path_key(entry.name), unique);
        if (inserted) {
            if (i != unique) files[unique] = std::move(entry);
            ++unique;
        } else {
            auto& kept = files[position->second];
            if (entry.chunks.size() > kept.chunks.size() ||
                (entry.chunks.size() == kept.chunks.size() && entry.size > kept.size))
                kept = std::move(entry);
        }
    }
    files.resize(unique);
}

struct DepotWork { uint32_t depot; Bytes key; std::vector<FileEntry> files; };

// Keep the existing write order across depots: the later payload wins. A stub
// without chunks must never replace real content. Entries stay in their own
// depot so the request and decryption always use the winning manifest's key.
inline void resolve_depot_overlays(std::vector<DepotWork>& work) {
    if (work.size() < 2) return;
    std::unordered_map<std::string, FileEntry*> owners;
    for (auto& depot : work) {
        for (auto& file : depot.files) {
            if (!installable_file(file)) continue;
            auto [it, inserted] = owners.emplace(manifest_path_key(file.name), &file);
            if (inserted) continue;
            FileEntry* previous = it->second;
            if (!previous->chunks.empty() && file.chunks.empty()) {
                file.name.clear();
            } else {
                previous->name.clear();
                it->second = &file;
            }
        }
    }
    for (auto& depot : work)
        std::erase_if(depot.files, [](const FileEntry& file) { return file.name.empty(); });
}

// Only preserve a player's existing GMod configuration. Never exempt default
// bindings, shipped menu scripts, engine files or a missing/empty config.
// Remove it before totals and batching so verification remains consistent.
template<class Existing>
inline void retain_gmod_bindings(uint32_t app, std::vector<DepotWork>& work, Existing existing) {
    if (app != 4000) return;
    constexpr std::string_view config = R"(garrysmod\cfg\config.cfg)";
    for (auto& depot : work)
        std::erase_if(depot.files, [&](const FileEntry& f) {
            return installable_file(f) && f.name.size() == config.size() &&
                   manifest_path_key(f.name) == config && existing(f.name);
        });
}

typedef void(*ShaTickFn)(void* ctx, uint64_t hashed, uint64_t total);
inline bool sha1_handle_range(HANDLE h, uint64_t off, uint64_t len, uint8_t out[20],
                              ShaTickFn tick=nullptr, void* tctx=nullptr,
                              TransferMetrics* metrics=nullptr, DWORD* lastHeartbeat=nullptr){
    if(h==INVALID_HANDLE_VALUE || !len) return false;
    BCRYPT_ALG_HANDLE hAlg=0; BCRYPT_HASH_HANDLE hH=0; bool ok=false;
    if(BCryptOpenAlgorithmProvider(&hAlg,BCRYPT_SHA1_ALGORITHM,NULL,0)!=GHDL_STATUS_SUCCESS) return false;
    if(BCryptCreateHash(hAlg,&hH,NULL,0,NULL,0,0)==GHDL_STATUS_SUCCESS){
        LARGE_INTEGER li; li.QuadPart=(LONGLONG)off;
        if(SetFilePointerEx(h,li,NULL,FILE_BEGIN)){
            uint8_t buf[1<<16];
            uint64_t left=len, since=0;
            DWORD localHeartbeat = GetTickCount();
            DWORD& previous = lastHeartbeat ? *lastHeartbeat : localHeartbeat;
            bool fail=false;
            while(left){
                DWORD n=(DWORD)((left>sizeof(buf))?sizeof(buf):left);
                DWORD got=0;
                const BOOL read = ReadFile(h,buf,n,&got,nullptr);
                if(metrics && got) metrics->AddDiskReadBytes(got);
                fail = !read || got != n || BCryptHashData(hH,buf,got,0)!=GHDL_STATUS_SUCCESS;
                if(!fail){ left-=got; since+=got; }
                // Share the clock across chunk hashes: on a slow disk even a
                // sequence of small reads can otherwise go a long time without
                // updating download telemetry or observing a controller cancel.
                const DWORD now = GetTickCount();
                if(since >= (8u<<20) || now - previous >= 150){
                    previous=now; since=0;
                    if(tick) tick(tctx, len-left, len);
                    if(cancelled()) fail=true;
                }
                if(fail) break;
            }
            if(!fail && BCryptFinishHash(hH,out,20,0)==GHDL_STATUS_SUCCESS) ok=true;
        }
        BCryptDestroyHash(hH);
    }
    BCryptCloseAlgorithmProvider(hAlg,0);
    return ok;
}
inline bool sha1_path_range(const std::wstring& path, uint64_t off, uint64_t len, uint8_t out[20],
                            ShaTickFn tick=nullptr, void* tctx=nullptr,
                              TransferMetrics* metrics=nullptr, DWORD* lastHeartbeat=nullptr){
    HANDLE h=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
    if(h==INVALID_HANDLE_VALUE) return false;
    bool ok=sha1_handle_range(h,off,len,out,tick,tctx,metrics,lastHeartbeat);
    CloseHandle(h);
    return ok;
}
inline bool completed_install(const std::wstring& outdir, uint32_t app) {
    return read_install_marker(outdir, app) == InstallState::Complete;
}
// Keep the previous marker visible until the replacement is complete. A failed
// final update therefore still identifies the game as resumable to the launcher.
inline bool write_install_marker(const std::wstring& outdir, uint32_t app, bool complete) {
    const std::wstring path = outdir + L"\\gh_install.txt";
    const std::wstring tmp = path + L".tmp." + std::to_wstring(GetCurrentThreadId());
    const std::string text = "app=" + std::to_string(app) + (complete ? "\ncomplete=1\n" : "\ncomplete=0\n");
    HANDLE file = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    DWORD error = ERROR_SUCCESS;
    if (!WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr)) error = GetLastError();
    else if (written != text.size()) error = ERROR_WRITE_FAULT;
    if (!CloseHandle(file) && !error) error = GetLastError();
    if (!error && !MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        error = GetLastError();
    if (error) {
        DeleteFileW(tmp.c_str());
        SetLastError(error);
        return false;
    }
    return true;
}

inline bool storage_exhausted(DWORD error) { return error == ERROR_DISK_FULL || error == ERROR_HANDLE_DISK_FULL; }

struct InstallCompletion {
    const char* phase;
    int failures;
};
inline InstallCompletion finalize_install(const std::wstring& dir, uint32_t app, int files, int totalFiles,
                                         int chunks, int totalChunks, int failures, bool full, bool stopped) {
    const int failureCount = (std::max)(failures, 1);
    if (full) return {"storage full", failureCount};
    if (stopped) return {"stopped - resume available", failureCount};
    if (failures || totalFiles <= 0 || files != totalFiles || chunks != totalChunks)
        return {"error-incomplete-files", failureCount};
    if (!write_install_marker(dir, app, true))
        return {storage_exhausted(GetLastError()) ? "storage full" : "error-install-marker", 1};
    return {"done", 0};
}

using ChunkFetchFn = Bytes(*)(void*, size_t, uint32_t, const Chunk&, size_t, const std::atomic<bool>&);

struct ParallelDepotFetch {
    struct Lane {
        WinHttpCdnTransport transport{false};
        WinHttpCdnConnection connection{transport};
        size_t preferredHost = 0;
    };
    std::array<Lane,kChunkLaneCount> lanes;
    const std::vector<std::string>& servers;
    TransferMetrics* metrics;

    ParallelDepotFetch(const std::vector<std::string>& hosts, TransferMetrics* counters)
        : servers(hosts), metrics(counters) {}

    static Bytes read(void* context, size_t laneId, uint32_t depot, const Chunk& chunk,
                      size_t limit, const std::atomic<bool>& stop) {
        auto& self = *static_cast<ParallelDepotFetch*>(context);
        auto& lane = self.lanes[laneId];
        lane.transport.bodyLimit = limit;
        lane.transport.stop = &stop;
        lane.transport.metrics = self.metrics;
        const auto path = towide("/depot/" + std::to_string(depot) + "/chunk/" +
                                 hex_bytes(chunk.sha.data(), chunk.sha.size()));
        return cdn_get_with_retry(self.servers, [&](const std::string& host) {
            auto body = lane.connection.get(towide(host), path);
            // After a failed CDN, keep the working host for subsequent chunks.
            if (!body.empty()) lane.preferredHost = static_cast<size_t>(&host - self.servers.data());
            return body;
        }, [&] { return stop.load(); }, lane.preferredHost);
    }
};

struct RepairCtx {
    ChunkPipeline* pipeline=nullptr;
    ChunkFetchFn fetchChunk=nullptr;
    void* fetchContext=nullptr;
    TransferMetrics* metrics=nullptr;
    DWORD lastDiskHeartbeat=GetTickCount();
    uint32_t depot=0;
    const Bytes* key=nullptr;
    const std::vector<std::string>* servers=nullptr;
    bool verify=false;
    ProgressFn cb=nullptr;
    void* cbctx=nullptr;
    int totalChunks=0;
    int totalFiles=0;
    int* nchunks=nullptr;
    int* nfiles=nullptr;
    int* failures=nullptr;
    unsigned long long* totbytes=nullptr;
    bool* disk_full=nullptr;
};
inline int transfer_percent(int completed, int total) {
    if (total <= 0) return 2;
    const int64_t percent = 2 + (int64_t(completed) * 97) / total;
    return static_cast<int>((std::clamp)(percent, int64_t(2), int64_t(99)));
}
inline int repair_pct(const RepairCtx& x){
    return transfer_percent(x.nchunks ? *x.nchunks : 0, x.totalChunks);
}
inline void repair_cb(const RepairCtx& x, const char* ph){
    if(x.cb) x.cb(x.cbctx, ph, repair_pct(x), x.nfiles?*x.nfiles:0, x.totalFiles, x.totbytes?*x.totbytes:0);
}
inline void sha_tick_repair(void* p, uint64_t, uint64_t){
    RepairCtx* x=(RepairCtx*)p;
    repair_cb(*x, x->verify ? "checking files" : "downloading");
}
inline bool fetch_decode_chunk(uint32_t depot, const Bytes& key, const Chunk& ck,
                               const std::vector<std::string>& servers, Bytes& raw,
                               TransferMetrics* metrics=nullptr){
    if(key.size()!=32 || ck.sha.size()!=20) return false;
    char sh[64]={0}; for(size_t i=0;i<ck.sha.size() && i<20;i++) sprintf(sh+i*2,"%02x",ck.sha[i]);
    char cp[128]; sprintf(cp,"/depot/%u/chunk/%s",depot,sh);
    Bytes enc=http_fetch_retry(servers,cp,metrics);
    if(enc.empty() || !decode_chunk(enc,key.data(),ck.cb_original,raw,true) || raw.size()!=ck.cb_original) return false;
    uint8_t dg[20];
    return sha1_hash(raw,dg) && memcmp(dg,ck.sha.data(),20)==0;
}

// Steam normally supplies the encrypted wire size. Allow one IV and one block
// of AES padding for manifests that describe the compressed plaintext instead.
inline size_t chunk_wire_limit(const Chunk& chunk) {
    if (chunk.sha.size() != 20 || !chunk.cb_original || chunk.cb_original > kExceptionalChunkLimit ||
        chunk.cb_compressed > kExceptionalChunkLimit) return 0;
    if (!chunk.cb_compressed) // older manifests omit this hint
        return chunk.cb_original > kChunkWireLimit ? kExceptionalChunkLimit : kChunkWireLimit;
    return (std::min)(kExceptionalChunkLimit, static_cast<size_t>(chunk.cb_compressed) + 32);
}

inline bool parallel_chunk_order(const FileEntry& file, std::vector<const Chunk*>& order, bool boundedWire=true) {
    if (file.size > INT64_MAX) return false;
    order.clear();
    order.reserve(file.chunks.size());
    for (const auto& chunk : file.chunks) order.push_back(&chunk);
    std::sort(order.begin(), order.end(), [](const Chunk* a, const Chunk* b) { return a->offset < b->offset; });
    uint64_t next = 0;
    for (const Chunk* chunk : order) {
        if (chunk->offset != next || !chunk->cb_original || chunk->cb_original > file.size - next ||
            chunk->sha.size() != 20 || (boundedWire && !chunk_wire_limit(*chunk)))
            return false;
        next += chunk->cb_original;
    }
    return next == file.size;
}

inline bool decode_verified_chunk(const Chunk& chunk, const Bytes& key, const Bytes& encrypted, Bytes& raw) {
    if (key.size() != 32 || encrypted.empty() || encrypted.size() > chunk_wire_limit(chunk)) return false;
    if (!decode_chunk(encrypted, key.data(), chunk.cb_original, raw, true) || raw.size() != chunk.cb_original) return false;
    uint8_t digest[20];
    return sha1_hash(raw, digest) && memcmp(digest, chunk.sha.data(), sizeof(digest)) == 0;
}

inline void note_write_error(RepairCtx& ctx, DWORD error) {
    if (ctx.disk_full && storage_exhausted(error)) *ctx.disk_full = true;
}

inline bool commit_chunk(HANDLE file, const Chunk& chunk, const Bytes& raw, RepairCtx& ctx) {
    LARGE_INTEGER pos;
    pos.QuadPart = static_cast<LONGLONG>(chunk.offset);
    DWORD written = 0;
    if (raw.size() != chunk.cb_original || !SetFilePointerEx(file, pos, nullptr, FILE_BEGIN)) return false;
    const BOOL ok = WriteFile(file, raw.data(), static_cast<DWORD>(raw.size()), &written, nullptr);
    if (!ok || written != raw.size()) {
        const DWORD error = ok ? ERROR_WRITE_FAULT : GetLastError();
        ghlog_always("chunk write failed err=" + std::to_string(error));
        note_write_error(ctx, error);
        if (storage_exhausted(error)) repair_cb(ctx, "storage full");
        return false;
    }
    if (ctx.totbytes) *ctx.totbytes += written;
    if (ctx.metrics) ctx.metrics->AddInstalledBytes(written);
    if (ctx.nchunks) ++*ctx.nchunks;
    return true;
}

inline bool poll_transfer(RepairCtx& ctx, const char* phase, DWORD& lastTick) {
    const DWORD now = GetTickCount();
    const bool full = ctx.disk_full && *ctx.disk_full;
    if (now - lastTick >= 150) {
        repair_cb(ctx, full ? "storage full" : phase);
        lastTick = now;
    }
    return cancelled() || full;
}

inline bool transfer_file_chunks(HANDLE handle, const std::vector<const Chunk*>& order,
                                 uint64_t before, RepairCtx& ctx) {
    if (!ctx.key || ctx.key->size() != 32 || !ctx.fetchChunk) return false;
    const char* phase = ctx.verify ? "repairing" : "downloading";
    auto prepare = [&](size_t i) -> size_t {
        const Chunk& chunk = *order[i];
        if (before != UINT64_MAX && chunk.offset + chunk.cb_original <= before) {
            uint8_t digest[20];
            if (sha1_handle_range(handle, chunk.offset, chunk.cb_original, digest,
                                  sha_tick_repair, &ctx, ctx.metrics, &ctx.lastDiskHeartbeat) &&
                memcmp(digest, chunk.sha.data(), sizeof(digest)) == 0) {
                if (ctx.nchunks) ++*ctx.nchunks;
                if (ctx.totbytes) *ctx.totbytes += chunk.cb_original;
                return 0;
            }
        }
        return chunk_reservation(chunk_wire_limit(chunk), chunk.cb_original);
    };
    auto fetch = [&](size_t lane, size_t i, size_t, const std::atomic<bool>& stop) {
        const Chunk& chunk = *order[i];
        return ctx.fetchChunk(ctx.fetchContext, lane, ctx.depot, chunk, chunk_wire_limit(chunk), stop);
    };
    auto consume = [&](size_t i, const Bytes& encrypted) {
        Bytes raw;
        return decode_verified_chunk(*order[i], *ctx.key, encrypted, raw) &&
               commit_chunk(handle, *order[i], raw, ctx);
    };
    DWORD lastTick = GetTickCount();
    auto poll = [&] { return poll_transfer(ctx, phase, lastTick); };
    return ctx.pipeline->run(order.size(), prepare, fetch, consume, poll, kExceptionalChunkLimit);
}

// Resume verifies existing bytes. Partial / missing files keep
// good on-disk chunks (SHA1 of [offset, cb_original)) and only CDN-fetch the rest.
// Verify: hash size-matching files against sha_content (else every chunk) and
// repair mismatches in place. Never CREATE_ALWAYS — that discarded a partial
// multi-GB asset on the next pass.
inline bool write_or_repair_file(const FileEntry& fe, const std::wstring& full, RepairCtx& x, bool trace){
    if(x.disk_full && *x.disk_full) return false;
    if(cancelled()){ if(x.failures) (*x.failures)++; return false; }
    uint64_t before=existing_size(full);
    bool missing=(before==(uint64_t)-1);
    uint64_t have=missing?0:before;
    const char* busy = x.verify ? "checking files" : "downloading";
    const char* fetch_ph = x.verify ? "repairing" : "downloading";

    std::vector<const Chunk*> order;
    if(!parallel_chunk_order(fe,order,x.pipeline!=nullptr)){
        if(x.failures) ++*x.failures;
        ghlog("invalid or unsupported chunk layout");
        return false;
    }
    if(fe.size && have==fe.size && fe.sha_content.size()==20){
        repair_cb(x, busy);
        uint8_t dg[20];
        if(sha1_path_range(full,0,fe.size,dg,sha_tick_repair,&x,x.metrics,&x.lastDiskHeartbeat) && memcmp(dg,fe.sha_content.data(),20)==0){
            if(x.nfiles) (*x.nfiles)++;
            if(x.totbytes) *x.totbytes += fe.size;
            if(x.nchunks) *x.nchunks += (int)fe.chunks.size();
            if(trace) trace_exe("SKIP sha_content");
            repair_cb(x, busy);
            return true;
        }
        if(cancelled()){ if(x.failures) (*x.failures)++; return false; }
        if(trace) trace_exe("sha_content mismatch, repairing");
        ghlog(std::string("verify mismatch ")+fe.name);
    }
    HANDLE h=CreateFileW(full.c_str(),GENERIC_READ|GENERIC_WRITE,0,NULL,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
    if(h==INVALID_HANDLE_VALUE){
        DWORD err=GetLastError();
        note_write_error(x, err);
        if(x.failures) (*x.failures)++;
        if(trace) trace_exe(std::string("OPEN fail err=")+std::to_string(err));
        return false;
    }
    if(x.pipeline){
        bool complete = transfer_file_chunks(h, order, before, x);
        if(complete && (before != fe.size || missing)){
            LARGE_INTEGER end;
            end.QuadPart = static_cast<LONGLONG>(fe.size);
            complete = SetFilePointerEx(h,end,nullptr,FILE_BEGIN) && SetEndOfFile(h);
            if (!complete) note_write_error(x, GetLastError());
        }
        if (!CloseHandle(h)) {
            note_write_error(x, GetLastError());
            complete = false;
        }
        if(!complete){
            if(x.failures) ++*x.failures;
            return false;
        }
        if(x.nfiles) ++*x.nfiles;
        repair_cb(x, fetch_ph);
        return true;
    }
    int file_fail=0;
    uint64_t wrote_new=0;
    for(size_t ci=0;ci<fe.chunks.size();ci++){
        if(x.disk_full && *x.disk_full) break;
        if(cancelled()){ file_fail++; if(x.failures) (*x.failures)++; break; }
        const Chunk& ck=fe.chunks[ci];
        uint32_t orig=ck.cb_original;
        bool on_disk = !missing && orig>0 && have>=ck.offset+(uint64_t)orig;
        bool chunk_ok=false;
        if(on_disk && ck.sha.size()==20){
            uint8_t dg[20];
            if(sha1_handle_range(h,ck.offset,orig,dg,sha_tick_repair,&x,x.metrics,&x.lastDiskHeartbeat) && memcmp(dg,ck.sha.data(),20)==0) chunk_ok=true;
        }
        if(chunk_ok){
            if(x.nchunks) (*x.nchunks)++;
            if(x.totbytes) *x.totbytes += orig;
            if(trace) trace_exe(std::string("  SKIP chunk i=")+std::to_string(ci)+" off="+std::to_string(ck.offset));
            continue;
        }
        Bytes raw;
        if(!x.key || !x.servers || !fetch_decode_chunk(x.depot,*x.key,ck,*x.servers,raw,x.metrics)){
            if(x.failures) (*x.failures)++;
            file_fail++;
            ghlog(std::string("chunk fail ")+fe.name+" off="+std::to_string(ck.offset)+" want="+std::to_string(orig));
            if(trace) trace_exe(std::string("  CKfail i=")+std::to_string(ci)+" orig="+std::to_string(orig)+
                               " off="+std::to_string(ck.offset));
            continue;
        }
        if (!commit_chunk(h, ck, raw, x)) {
            if (x.failures) ++*x.failures;
            ++file_fail;
            break;
        }
        wrote_new += raw.size();
        if(have < ck.offset + raw.size()) have=ck.offset+raw.size();
        repair_cb(x, fetch_ph);
    }
    if(file_fail==0){
        LARGE_INTEGER end; end.QuadPart=(LONGLONG)fe.size;
        if(!SetFilePointerEx(h,end,nullptr,FILE_BEGIN) || !SetEndOfFile(h)) {
            note_write_error(x, GetLastError());
            ++file_fail;
        }
        if(file_fail && x.failures) ++*x.failures;
    }
    if (!CloseHandle(h)) {
        note_write_error(x, GetLastError());
        ++file_fail;
        if(x.failures) ++*x.failures;
    }
    if(x.disk_full && *x.disk_full && wrote_new==0 && missing) DeleteFileW(full.c_str());
    if(trace) trace_exe(std::string("FILE done wrote_new=")+std::to_string(wrote_new)+" want="+std::to_string(fe.size)+
                        " fail="+std::to_string(file_fail));
    if(file_fail && fe.size && wrote_new<fe.size)
        ghlog(std::string("short file ")+fe.name+" wrote="+std::to_string(wrote_new)+" want="+std::to_string(fe.size));
    if(x.nfiles && !file_fail) (*x.nfiles)++;
    repair_cb(x, fetch_ph);
    return file_fail==0;
}

#include "cm_small_files.h"

// One manifest into outdir over an already logged-on connection. The workshop sync
// fetches every subscribed item this way on a single logon (one logon per item
// would be dozens of logons a minute). depotkey/servers are the caller's, fetched
// once per depot. Same return contract as DownloadDepot; never closes c.
inline int DownloadManifestOn(CmClient& c,const Bytes& depotkey,const std::vector<std::string>& servers,
                              uint32_t app,uint32_t depot,uint64_t manifest,const std::wstring& outdir,
                              const std::string& branch,ProgressFn cb,void* ctx){
    #define GHDL_CB(ph,pc,fd,ft,by) do{ if(cb) cb(ctx,ph,pc,fd,ft,by); }while(0)
    GHDL_CB("fetching-manifest",2,0,0,0);
    uint64_t mcode; if(!c.get_manifest_code(app,depot,manifest,branch,mcode)){ GHDL_CB("error-manifest",0,0,0,0); return -5; }
    char mp[256]; sprintf(mp,"/depot/%u/manifest/%llu/5/%llu",depot,(unsigned long long)manifest,(unsigned long long)mcode);
    Bytes zip=http_fetch_retry(servers,mp); Bytes man; if(!unzip_first(zip,man)){ GHDL_CB("error-manifest-dl",0,0,0,0); return -6; }
    std::vector<FileEntry> files; bool fenc=false; if(!parse_manifest(man,files,fenc)){ GHDL_CB("error-parse",0,0,0,0); return -7; }
    if(!prepare_manifest_names(files,fenc,depotkey)){ GHDL_CB("error-filenames",0,0,0,0); return -7; }
    const int totalFiles = static_cast<int>(std::count_if(files.begin(), files.end(), installable_file));
    int total_chunks=0; for(auto& fe:files) if(installable_file(fe)) total_chunks+=(int)fe.chunks.size();
    GHDL_CB("downloading",2,0,totalFiles,0);
    mkdirs(outdir+L"\\");
    int nfiles=0,nchunks=0,failures=0; unsigned long long totbytes=0; bool disk_full=false;
    RepairCtx rx; rx.depot=depot; rx.key=&depotkey; rx.servers=&servers; rx.verify=false;
    rx.cb=cb; rx.cbctx=ctx; rx.totalChunks=total_chunks; rx.totalFiles=totalFiles;
    rx.nchunks=&nchunks; rx.nfiles=&nfiles; rx.failures=&failures; rx.totbytes=&totbytes; rx.disk_full=&disk_full;
    for(auto& fe:files){
        std::string rel=fe.name; for(char& ch:rel) if(ch=='/')ch='\\';
        std::wstring full=outdir+L"\\"+towide(rel);
        if(fe.flags&FLAG_DIRECTORY){ if(!ensure_manifest_directory(full)) ++failures; continue; }
        if(fe.flags&FLAG_SYMLINK) continue;
        size_t sl=full.find_last_of(L"\\/"); if(sl!=std::wstring::npos) mkdirs(full.substr(0,sl+1));
        write_or_repair_file(fe,full,rx,false);
        if(disk_full) break;
        if(cancelled()){ if(!failures) failures=1; break; }
    }
    DeleteFileW(gh_tmp(L"_ghdl_in.zst").c_str()); DeleteFileW(gh_tmp(L"_ghdl_in.lzma").c_str());
    DeleteFileW(gh_tmp(L"_ghdl_out.bin").c_str());
    if(!failures && (nfiles!=totalFiles || nchunks!=total_chunks)) ++failures;
    GHDL_CB(disk_full?"storage full":(failures?"error-chunks":"done"), (disk_full||failures)?transfer_percent(nchunks,total_chunks):100, nfiles,totalFiles,totbytes);
    #undef GHDL_CB
    return disk_full ? (failures?failures:1) : failures;
}

// ==================== the library entry point ====================
// outdir = full destination path for the game tree (e.g. <LocalState>\game\<name>).
// token empty => anonymous logon. cb may be null. Returns 0 on success, >0 chunk
// failures, <0 on a setup failure (negated phase). progress phases:
//   connecting(0) logon(1) fetching-manifest(2) downloading(2..99) done(100)
inline int DownloadDepot(uint32_t app,uint32_t depot,uint64_t manifest,const std::wstring& outdir,
                         const std::string& branch,const std::string& token,uint64_t token_sid,
                         ProgressFn cb,void* ctx){
    #define GHDL_CB(ph,pc,fd,ft,by) do{ if(cb) cb(ctx,ph,pc,fd,ft,by); }while(0)
    GHDL_CB("connecting",0,0,0,0);
    CmClient c;
    CmConnectionCleanup connection{c};
    if(!c.connect_and_secure()){ GHDL_CB("error-connect",0,0,0,0); return -1; }
    GHDL_CB("logon",1,0,0,0);
    bool ok = (!token.empty()&&token_sid) ? c.login_token(token_sid,token) : c.login_anon();
    if(!ok){ GHDL_CB("error-logon",0,0,0,0); return -2; }
    Bytes depotkey; if(!c.get_depot_key(app,depot,depotkey)||depotkey.size()!=32){ GHDL_CB("error-depotkey",0,0,0,0); return -3; }
    std::vector<std::string> servers; if(!c.get_content_servers(servers)){ GHDL_CB("error-servers",0,0,0,0); return -4; }
    #undef GHDL_CB
    int rc=DownloadManifestOn(c,depotkey,servers,app,depot,manifest,outdir,branch,cb,ctx);
    return rc;
}

// ==================== whole-app download (appid -> all depots) ====================
// Resolves an app's depots via PICS (no pre-staged depot/manifest), then downloads every
// windows-branch depot the account can obtain a key for, into <outdir> as one game tree.
// Reuses ONE CM connection for all depots. Two passes: (1) fetch each depot's key+manifest
// to count total chunks so the progress bar is accurate; (2) fetch/decode/verify/write all
// chunks. verify=true hashes size-matching files (Steam "verify integrity") and repairs
// mismatches in place; verify=false skips size-matching files and only fills holes
// (resume). Requires a token login (owned depots need the user's session). Returns 0 on
// full success, >0 = chunk failures, <0 = a setup failure (negated phase).
inline int DownloadApp(uint32_t app,const std::wstring& outdir,const std::string& branch,
                       const std::string& token,uint64_t token_sid,const std::string& account,
                       ProgressFn cb,void* ctx,bool verify=false,bool reuseCdnConnection=false,TransferMetrics* metrics=nullptr,
                       void (*metadataFinished)()=nullptr, void (*payloadPlan)(uint64_t bytes)=nullptr,
                       void (*spaceShortfall)(uint64_t bytes)=nullptr){
    auto report = [&](const char* phase, int percent, int files, int total, unsigned long long bytes) {
        if (percent == 100 || strncmp(phase, "error-", 6) == 0 || strcmp(phase, "storage full") == 0 ||
            strcmp(phase, "stopped - resume available") == 0) {
            ghlog_always("install app=" + std::to_string(app) + " phase=" + phase +
                         " files=" + std::to_string(files) + "/" + std::to_string(total));
        }
        if (cb) cb(ctx, phase, percent, files, total, bytes);
    };
    report("connecting",0,0,0,0);
    trace_exe_reset();
    { std::string dest(outdir.begin(), outdir.end());
      trace_exe(std::string("BEGIN dest=")+dest+" app="+std::to_string(app)+" verify="+std::to_string((int)verify)); }
    CmClient c;
    CmConnectionCleanup connection{c};
    if(cancelled()) return -1;
    if(!c.connect_and_secure()){ report("error-connect",0,0,0,0); trace_exe("END rc=-1 connect"); return -1; }
    report("signing in",1,0,0,0);
    bool ok = (!token.empty()&&token_sid) ? c.login_token(token_sid,token,account) : c.login_anon();
    if(!ok){ report("error-logon",0,0,0,0); trace_exe("END rc=-2 logon"); return -2; }
    report("finding files",1,0,0,0);
    std::vector<DepotInfo> depots;
    if(!c.get_app_depots(app,branch,depots)){ report("error-appinfo",0,0,0,0); return -3; }
    std::vector<std::string> servers; if(!c.get_content_servers(servers)){ report("error-servers",0,0,0,0); return -4; }

    // Pass 1: per-depot key + manifest; build the work list and count chunks.
    std::vector<DepotWork> work;
    for(auto& d:depots){
        if(cancelled()) return -1;
        if(std::find(g_dlSkipDepots.begin(),g_dlSkipDepots.end(),d.depot)!=g_dlSkipDepots.end()){
            ghlog_always("depot "+std::to_string(d.depot)+" skipped (title config)"); continue; }
        uint32_t kapp=d.app?d.app:app;   // depotfromapp: key + manifest code belong to the owner
        Bytes key;
        bool denied = false;
        if (!c.get_depot_key(kapp,d.depot,key,&denied)) {
            if (denied) continue; // Steam explicitly denied entitlement to this depot.
            report("error-depotkey",0,0,0,0);
            return -10;
        }
        uint64_t mcode = 0;
        if (!d.manifest || !c.get_manifest_code(kapp,d.depot,d.manifest,d.branch.empty()?branch:d.branch,mcode)) {
            report("error-manifest",0,0,0,0);
            return -5;
        }
        char mp[256]; sprintf(mp,"/depot/%u/manifest/%llu/5/%llu",d.depot,(unsigned long long)d.manifest,(unsigned long long)mcode);
        Bytes zip=http_fetch_retry(servers,mp); Bytes man;
        if (!unzip_first(zip,man)) { report("error-manifest-dl",0,0,0,0); return -6; }
        std::vector<FileEntry> files; bool fenc=false;
        if (!parse_manifest(man,files,fenc) || !prepare_manifest_names(files,fenc,key)) {
            report("error-manifest-data",0,0,0,0);
            return -7;
        }
        merge_file_entries(files);
        int depotChunks=0, empty=0, exeChunks=-1; uint64_t exeSz=0;
        for(auto& fe:files){
            if (!installable_file(fe)) continue;
            depotChunks+=(int)fe.chunks.size();
            if(fe.size && fe.chunks.empty()) empty++;
            if(is_20xx_exe(fe.name)){
                exeChunks=(int)fe.chunks.size(); exeSz=fe.size;
                trace_exe(std::string("MANIFEST depot=")+std::to_string(d.depot)+" name="+fe.name+
                          " size="+std::to_string(fe.size)+" flags="+std::to_string(fe.flags)+
                          " nchunks="+std::to_string(fe.chunks.size()));
                for(size_t i=0;i<fe.chunks.size();i++){
                    const Chunk& ck=fe.chunks[i];
                    trace_exe(std::string("  CK ")+std::to_string(i)+
                              " sha="+hex_bytes(ck.sha.empty()?nullptr:ck.sha.data(),ck.sha.size())+
                              " off="+std::to_string(ck.offset)+
                              " orig="+std::to_string(ck.cb_original)+
                              " comp="+std::to_string(ck.cb_compressed)+
                              " crc="+std::to_string(ck.crc));
                }
            }
        }
        ghlog_always("depot "+std::to_string(d.depot)+" files="+std::to_string(files.size())+" chunks="+std::to_string(depotChunks)+" empty="+std::to_string(empty)+" exe.chunks="+std::to_string(exeChunks)+" exe.sz="+std::to_string(exeSz));
        work.push_back({d.depot, std::move(key), std::move(files)});
        report("finding files",2,0,0,0);
    }
    // All authorized manifests and keys are now in memory. The remaining
    // transfer uses CDN HTTP only; release the CM session before playing.
    connection.close();
    if (metadataFinished) metadataFinished();
    resolve_depot_overlays(work);
    // A missing or denied base depot must never become a completed branch
    // just because an earlier version left a working executable behind.
    if (!ghtitlefiles::Complete(app, branch, [&](const ghtitlefiles::Entry& required) {
        for (const auto& depot : work) {
            if (depot.depot != required.depot) continue;
            for (const auto& file : depot.files)
                if (installable_file(file) && file.size >= required.minBytes && !file.chunks.empty() &&
                    manifest_path_key(file.name) == required.path) return true;
        }
        return false;
    })) {
        report("error-incomplete-files",0,0,0,0);
        return -8;
    }
    retain_gmod_bindings(app,work,[&](const std::string& relative) {
        WIN32_FILE_ATTRIBUTE_DATA a{};
        const auto path=outdir + L"\\" + towide(relative);
        return GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &a) &&
               !(a.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) &&
               !a.nFileSizeHigh && a.nFileSizeLow > 0 && a.nFileSizeLow <= 256*1024;
    });
    InstallTotals plan;
    for (const auto& depot : work)
        for (const auto& file : depot.files)
            if (!plan.Count(file)) { report("error-manifest-data", 0, 0, 0, 0); return -7; }
    const int totalFiles = plan.files, totalChunks = plan.chunks;
    if(!totalFiles){ report("error-nodepots",0,0,0,0); trace_exe("END rc=-8 nodepots"); return -8; }

    // Space check before writing anything: the whole app must fit, less what a resume
    // already has on disk, with g_dlReserve left over. Each depot's size is logged.
    InstallSpace spaceReservation;
    { const uint64_t want = plan.bytes;
      for (const auto& depot : work) {
          uint64_t bytes = 0;
          for (const auto& file : depot.files) {
              if (!installable_file(file)) continue;
              std::wstring relative = towide(file.name);
              std::replace(relative.begin(), relative.end(), L'/', L'\\');
              spaceReservation.Add(outdir + L"\\" + relative, file.size);
              bytes += file.size;
          }
          ghlog_always("depot " + std::to_string(depot.depot) + " bytes=" + std::to_string(bytes));
      }
      std::wstring root=outdir; size_t cut=root.find_last_of(L"\\/"); if(cut!=std::wstring::npos) root.resize(cut+1);
      const auto check = spaceReservation.Reserve(root);
      const uint64_t have = want >= check.need ? want - check.need : 0;
      ghlog_always("space app="+std::to_string(app)+" want="+std::to_string(want>>20)+"MB have="+std::to_string(have>>20)+
                   "MB need="+std::to_string(check.need>>20)+"MB free="+(check.measured?std::to_string(check.available>>20)+"MB":std::string("?"))+
                   " reserve="+std::to_string(g_dlReserve>>20)+"MB");
      if(check.shortfall){
          if (spaceShortfall) spaceShortfall(check.shortfall);
          report("storage full",0,0,totalFiles,0); trace_exe("END rc=-9 space"); return -9; } }

    // Pass 2: download every chunk across all depots, with a single global counter.
    // Exes first: LocalState quota fills mid-walk (ERROR_DISK_FULL 112) and used to
    // leave 20XX.exe at 0 bytes while the bar still reached 100%.
    for(auto& dw:work){
        std::stable_sort(dw.files.begin(), dw.files.end(), [](const FileEntry& a, const FileEntry& b){
            int pa=file_write_prio(a.name), pb=file_write_prio(b.name);
            if(pa!=pb) return pa<pb;
            return a.name<b.name;
        });
    }
    // From here onward progressFiles.bytes counts content confirmed in place or
    // decoded, hash-checked and written.
    if (payloadPlan) payloadPlan(plan.bytes);
    report(verify?"checking files":"downloading",2,0,totalFiles,0);
    mkdirs(outdir+L"\\");
    // A repair can stop with a corrupt file whose length already matches the
    // manifest. A later resume must validate it, even if fast mode was turned off.
    if(!write_install_marker(outdir, app, false)){
        const bool full = storage_exhausted(GetLastError());
        if (full && spaceShortfall) spaceShortfall(spaceReservation.Recheck().shortfall);
        report(full ? "storage full" : "error-install-marker",0,0,totalFiles,0);
        return -11;
    }
    int nchunks=0,nfiles=0,failures=0; unsigned long long totbytes=0;
    bool disk_full=false;
    {   // Join workers and release their WinHTTP handles before socket cleanup.
        ParallelDepotFetch pooledFetch(servers,metrics);
        ChunkPipeline pipeline;
        for(auto& dw:work){
            if(disk_full) break;
            if(cancelled()){ if(!failures) failures=1; break; }
            RepairCtx rx; rx.depot=dw.depot; rx.key=&dw.key; rx.servers=&servers; rx.verify=verify;
            rx.metrics=metrics;
            if(reuseCdnConnection){
                rx.pipeline=&pipeline;
                rx.fetchChunk=ParallelDepotFetch::read;
                rx.fetchContext=&pooledFetch;
            }
            rx.cb=cb; rx.cbctx=ctx; rx.totalChunks=totalChunks; rx.totalFiles=totalFiles;
            rx.nchunks=&nchunks; rx.nfiles=&nfiles; rx.failures=&failures; rx.totbytes=&totbytes; rx.disk_full=&disk_full;
            for(size_t fileIndex = 0; fileIndex < dw.files.size(); ){
                if(disk_full) break;
                if(cancelled()){ if(!failures) failures=1; break; }
                const size_t batched = download_small_file_batch(dw.files, fileIndex, outdir, rx);
                if (batched) { fileIndex += batched; continue; }
                const auto& fe = dw.files[fileIndex++];
                std::string rel=fe.name; for(char& ch:rel) if(ch=='/')ch='\\';
                std::wstring full=outdir+L"\\"+towide(rel);
                if(fe.flags&FLAG_DIRECTORY){ if(!ensure_manifest_directory(full)) ++failures; continue; }
                if(fe.flags&FLAG_SYMLINK) continue;
                size_t sl=full.find_last_of(L"\\/"); if(sl!=std::wstring::npos) mkdirs(full.substr(0,sl+1));
                bool trace=is_20xx_exe(rel);
                if(trace){
                    uint64_t before=existing_size(full);
                    std::string dp(full.begin(), full.end());
                    trace_exe(std::string("FILE dest=")+dp+" existing="+(before==(uint64_t)-1?"missing":std::to_string(before))+
                              " size="+std::to_string(fe.size)+" flags="+std::to_string(fe.flags)+
                              " nchunks="+std::to_string(fe.chunks.size()));
                }
                write_or_repair_file(fe,full,rx,trace);
            }
        }
    }
    const auto result = finalize_install(outdir, app, nfiles, totalFiles, nchunks, totalChunks,
                                         failures, disk_full, cancelled());
    const int percent = result.failures ? transfer_percent(nchunks,totalChunks) : 100;
    if (spaceShortfall && strcmp(result.phase, "storage full") == 0)
        spaceShortfall(spaceReservation.Recheck().shortfall);
    report(result.phase,percent,nfiles,totalFiles,totbytes);
    trace_exe(std::string("END rc=")+std::to_string(result.failures)+" nfiles="+std::to_string(nfiles)+" nchunks="+std::to_string(nchunks)+" disk_full="+std::to_string(disk_full)+" verify="+std::to_string((int)verify));
    return result.failures;
}

} // namespace ghdl
#endif // GH_CM_DOWNLOADER_H
