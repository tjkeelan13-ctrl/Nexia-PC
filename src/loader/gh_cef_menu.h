// Local Garry's Mod title screen bridge for single-process CEF 86.
// The public build's browser app supplies no renderer. Support the IPC contract
// published in Facepunch/gmod-html, html_chromium/chromium_process/ChromiumApp.cpp.
// This adapter is limited to the signed app 4000 profile, the main menu frame,
// and methods explicitly registered for that browser. No remote web origins.
//
// MIT License
//
// Copyright (c) 2020 Facepunch Studios LTD
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ghcefmenu {
using Obj = void*;
struct Str { const wchar_t* text; size_t length; void* drop; };
inline Str View(std::wstring_view s) { return {s.data(),s.size(),nullptr}; }

// Chromium Embedded Framework, branch 4240, include/capi. All CEF pointers
// cross the x64 ABI as a single word. Slots below exclude the standard
// cef_base_ref_counted_t header. Ref arguments and return values transfer
// one reference across the boundary, except for the self argument.
struct Base {
    size_t size;
    void (*retain)(Obj);
    int (*release)(Obj);
    int (*one)(Obj);
    int (*any)(Obj);
};
static_assert(sizeof(Base)==40 && sizeof(Str)==24);
inline bool Has(Obj p,size_t count) {
    return p && static_cast<Base*>(p)->size >= sizeof(Base)+count*sizeof(Obj);
}
template<typename R,typename... A> R Call(Obj p,size_t index,A... args) {
    using F = R(*)(Obj,A...);
    F fn = nullptr;
    if (Has(p,index+1)) std::memcpy(&fn,static_cast<uint8_t*>(p)+sizeof(Base)+index*sizeof(Obj),sizeof(fn));
    if (!fn) return R();
    return fn(p,args...);
}
struct Ref {
    Obj p;
    explicit Ref(Obj ptr=nullptr) : p(ptr) {}
    Ref(Ref&& r) noexcept : p(r.Take()) {}
    Ref& operator=(Ref&& r) noexcept { std::swap(p,r.p); return *this; }
    ~Ref() { if (Has(p,0) && static_cast<Base*>(p)->release) static_cast<Base*>(p)->release(p); }
    Obj Take() { return std::exchange(p,nullptr); }
    Obj Share() const {
        if (!Has(p,0) || !static_cast<Base*>(p)->retain) return nullptr;
        static_cast<Base*>(p)->retain(p);
        return p;
    }
};
struct Api {
    void (*freeString)(Str*);
    void (*clearString)(Str*);
    Obj (*keys)();
    void (*freeKeys)(Obj);
    size_t (*keyCount)(Obj);
    int (*keyAt)(Obj,size_t,Str*);
    Obj (*current)();
    Obj (*newObject)(Obj,Obj);
    Obj (*newFunction)(const Str*,Obj);
    Obj (*undefined)();
    Obj (*boolean)(int);
    Obj (*number)(double);
    Obj (*string)(const Str*);
    Obj (*array)(int);
    Obj (*newMessage)(const Str*);
    Obj (*list)();
    Obj (*dictionary)();
    Obj (*value)();
};
inline Api api{};
template<typename Lookup> bool Load(Lookup lookup) {
    auto info = reinterpret_cast<int(*)(int)>(lookup("cef_version_info"));
    if (!info || info(4)!=86 || info(6)!=4240) return false;
    Api a{};
#define GH_CEF_MENU_BIND(field,symbol) \
    a.field = reinterpret_cast<decltype(a.field)>(lookup("cef_" #symbol)); if (!a.field) return false
    GH_CEF_MENU_BIND(freeString,string_userfree_utf16_free);
    GH_CEF_MENU_BIND(clearString,string_utf16_clear);
    GH_CEF_MENU_BIND(keys,string_list_alloc);
    GH_CEF_MENU_BIND(freeKeys,string_list_free);
    GH_CEF_MENU_BIND(keyCount,string_list_size);
    GH_CEF_MENU_BIND(keyAt,string_list_value);
    GH_CEF_MENU_BIND(current,v8context_get_current_context);
    GH_CEF_MENU_BIND(newObject,v8value_create_object);
    GH_CEF_MENU_BIND(newFunction,v8value_create_function);
    GH_CEF_MENU_BIND(undefined,v8value_create_undefined);
    GH_CEF_MENU_BIND(boolean,v8value_create_bool);
    GH_CEF_MENU_BIND(number,v8value_create_double);
    GH_CEF_MENU_BIND(string,v8value_create_string);
    GH_CEF_MENU_BIND(array,v8value_create_array);
    GH_CEF_MENU_BIND(newMessage,process_message_create);
    GH_CEF_MENU_BIND(list,list_value_create);
    GH_CEF_MENU_BIND(dictionary,dictionary_value_create);
    GH_CEF_MENU_BIND(value,value_create);
#undef GH_CEF_MENU_BIND
    api=a;
    return true;
}

struct OwnedString {
    Str* s;
    ~OwnedString() { if (s) api.freeString(s); }
    std::wstring_view Read() const {
        if (!s || !s->text || s->length>4*1024*1024) return {};
        return {s->text,s->length};
    }
};
struct Enter {
    Obj ctx;
    explicit Enter(Obj c) : ctx(Call<int>(c,1) && Call<int>(c,5) ? c : nullptr) {}
    ~Enter() { if (ctx) Call<int>(ctx,6); }
};
inline bool MenuURL(std::wstring_view url) {
    return url.substr(0,url.find_first_of(L"?#"))==L"asset://garrysmod/html/menu.html";
}
inline bool Trusted(Obj frame) {
    if (!Call<int>(frame,0) || !Call<int>(frame,14)) return false;
    return MenuURL(OwnedString{Call<Str*>(frame,19)}.Read());
}
inline bool Identifier(std::wstring_view s) {
    if (s.empty() || s.size()>100 || s==L"__proto__" || s==L"constructor" || s==L"prototype") return false;
    return std::all_of(s.begin(),s.end(),[](wchar_t c){
        return (c>=L'a' && c<=L'z') || (c>=L'A' && c<=L'Z') ||
               (c>=L'0' && c<=L'9') || c==L'_' || c==L'$';
    });
}

struct Keys {
    Obj list = api.keys();
    ~Keys() { if (list) api.freeKeys(list); }
};
struct Key {
    Str data{};
    ~Key() { api.clearString(&data); }
};

// Preserve the browser's numeric convention (all JS numbers are doubles).
// Bound the work on cyclic or very large values and fail the whole conversion.
inline Ref ToMessage(Obj in,unsigned& remaining,unsigned depth=0) {
    if (depth>16 || !remaining || !Has(in,41)) return Ref{};
    --remaining;
    Ref out(api.value());
    if (!Has(out.p,22)) return Ref{};
    int ok=0;
    if (Call<int>(in,1) || Call<int>(in,2)) ok=Call<int>(out.p,14);
    else if (Call<int>(in,3)) ok=Call<int>(out.p,15,Call<int>(in,14));
    else if (Call<int>(in,4) || Call<int>(in,5) || Call<int>(in,6))
        ok=Call<int>(out.p,17,Call<double>(in,17));
    else if (Call<int>(in,8)) {
        OwnedString str{Call<Str*>(in,19)};
        auto s=View(str.Read());
        ok=Call<int>(out.p,18,&s);
    } else if (Call<int>(in,10)) {
        int n=Call<int>(in,40);
        Ref list(api.list());
        if (n<0 || unsigned(n)>remaining || !Call<int>(list.p,6,size_t(n))) return Ref{};
        for (int i=0;i<n;++i) {
            Ref child(Call<Obj>(in,31,i));
            Ref v=ToMessage(child.p,remaining,depth+1);
            if (!v.p || !Call<int>(list.p,19,size_t(i),v.Take())) return Ref{};
        }
        ok=Call<int>(out.p,21,list.Take());
    } else if (Call<int>(in,9)) {
        Keys keys;
        Ref dict(api.dictionary());
        if (!keys.list || !Call<int>(in,35,keys.list)) return Ref{};
        const auto n=api.keyCount(keys.list);
        if (n>remaining) return Ref{};
        for(size_t i=0;i<n;++i) {
            Key key;
            if (!api.keyAt(keys.list,i,&key.data)) return Ref{};
            Ref child(Call<Obj>(in,30,&key.data));
            Ref v=ToMessage(child.p,remaining,depth+1);
            if (!v.p || !Call<int>(dict.p,20,&key.data,v.Take())) return Ref{};
        }
        ok=Call<int>(out.p,20,dict.Take());
    }
    return ok ? Ref(out.Take()) : Ref{};
}

inline Ref ToV8(Obj in,unsigned& remaining,unsigned depth=0) {
    if (depth>16 || !remaining || !Has(in,14)) return Ref{};
    --remaining;
    switch (Call<int>(in,6)) {
    case 1: return Ref(api.undefined());
    case 2: return Ref(api.boolean(Call<int>(in,7)));
    case 3: return Ref(api.number(double(Call<int>(in,8))));
    case 4: return Ref(api.number(Call<double>(in,9)));
    case 5: {
        OwnedString str{Call<Str*>(in,10)};
        auto s=View(str.Read());
        return Ref(api.string(&s));
    }
    case 7: {
        Ref dict(Call<Obj>(in,12)), obj(api.newObject(nullptr,nullptr));
        Keys keys;
        if (!keys.list || !Call<int>(dict.p,9,keys.list)) return Ref{};
        const auto n=api.keyCount(keys.list);
        if (n>remaining) return Ref{};
        for(size_t i=0;i<n;++i) {
            Key key;
            if (!api.keyAt(keys.list,i,&key.data)) return Ref{};
            if (key.data.text && std::wstring_view(key.data.text,key.data.length)==L"__proto__") continue;
            Ref child(Call<Obj>(dict.p,12,&key.data));
            Ref v=ToV8(child.p,remaining,depth+1);
            if (!v.p || !Call<int>(obj.p,32,&key.data,v.Take(),0)) return Ref{};
        }
        return obj;
    }
    case 8: {
        Ref list(Call<Obj>(in,13));
        const auto n=Call<size_t>(list.p,7);
        if (n>remaining) return Ref{};
        Ref array(api.array(int(n)));
        for(size_t i=0;i<n;++i) {
            Ref child(Call<Obj>(list.p,11,i));
            Ref v=ToV8(child.p,remaining,depth+1);
            if (!v.p || !Call<int>(array.p,33,int(i),v.Take())) return Ref{};
        }
        return array;
    }
    default: return Ref{};
    }
}

using Name = std::pair<std::wstring,std::wstring>;
struct Callback { Ref context, function; };
struct Page {
    std::vector<Name> bindings;
    std::map<int,Callback> callbacks;
    int next = 0;
};
using Pages = std::map<int,Page>;
// CEF runs these callbacks on the renderer thread. Do not hold a lock while
// invoking page code. Destroy page-specific V8 handles on the same thread.
inline Pages& State() {
    static thread_local Pages pages;
    return pages;
}
inline int BrowserID(Obj browser) {
    return Has(browser,10) ? Call<int>(browser,9) : 0;
}
inline bool Matches(const Page& page, const Name& name) {
    return std::find(page.bindings.begin(),page.bindings.end(),name)!=page.bindings.end();
}
struct Args {
    size_t count;
    Obj const* args;
    ~Args() { if (args) for (size_t i=0;i<count;++i) { Ref release(args[i]); } }
};

inline int Invoke(Obj, const Str* name, Obj object, size_t n, Obj const* args, Obj*, Str*) noexcept {
    Ref self(object);
    Args owned{n,args};
    try {
        if (!name || !name->text || name->length>201 || n>512 || (n && !args)) return 0;
        const std::wstring_view code(name->text,name->length);
        const auto sep=code.find(L'#');
        if (sep==code.npos) return 0;
        Name binding{std::wstring(code.substr(0,sep)),std::wstring(code.substr(sep+1))};
        Ref context(api.current());
        if (!Call<int>(context.p,1)) return 0;
        Ref frame(Call<Obj>(context.p,3));
        if (!Trusted(frame.p) || !Has(frame.p,25)) return 0;
        Ref browser(Call<Obj>(context.p,2));
        const auto id=BrowserID(browser.p);
        const auto page=State().find(id);
        if (page==State().end() || !Matches(page->second,binding)) return 0;
        auto command=View(L"ExecuteFunction");
        Ref message(api.newMessage(&command)), fields(Call<Obj>(message.p,4)), values(api.list());
        auto obj=View(binding.first), fn=View(binding.second);
        if (!Has(fields.p,28) || !Call<int>(fields.p,6,size_t(4)) ||
            !Call<int>(fields.p,24,size_t(0),&obj) || !Call<int>(fields.p,24,size_t(1),&fn)) return 0;
        const bool wantsCallback=n && Call<int>(args[n-1],12);
        const auto length=n-size_t(wantsCallback);
        if (!Has(values.p,20) || (length && !Call<int>(values.p,6,length))) return 0;
        unsigned remaining=16384;
        for (size_t i=0;i<length;++i) {
            Ref v=ToMessage(args[i],remaining);
            if (!v.p || !Call<int>(values.p,19,i,v.Take())) return 0;
        }
        // A getter invoked by V8 may run script. Recheck the frame and
        // registrations before dispatching anything to the browser.
        if (!Trusted(frame.p) || !Call<int>(context.p,1)) return 0;
        const auto target=State().find(id);
        if (target==State().end() || !Matches(target->second,binding)) return 0;
        auto& p=target->second;
        const int callback=wantsCallback ? p.next : -1;
        if (!Call<int>(fields.p,22,size_t(2),callback) || !Call<int>(fields.p,27,size_t(3),values.Take())) return 0;
        if (wantsCallback) {
            if (p.callbacks.size()>=1024 || p.callbacks.count(callback)) return 0;
            auto* base=static_cast<Base*>(args[n-1]);
            if (!base || !base->retain) return 0;
            base->retain(base);
            p.callbacks.emplace(callback,Callback{std::move(context),Ref(base)});
            p.next=(p.next+1)%16384;
        }
        Call<void>(frame.p,24,0,message.Take()); // PID_BROWSER
        GhGmodMenuSignal(512);
        return 1;
    } catch (...) { GhGmodMenuSignal(8192); return 0; }
}

// The app owns one permanent reference to each static C API table. No
// browser, page, V8 context or game object is stored in either table.
inline Base StaticBase(size_t bytes) {
    return {bytes,[](Obj){},[](Obj){return 0;},[](Obj){return 0;},[](Obj){return 1;}};
}
struct Handler { Base base; decltype(&Invoke) execute; };
inline bool Bind(Obj ctx,const Name& name) {
    Enter enter(ctx);
    if (!enter.ctx) return false;
    Ref window(Call<Obj>(ctx,4));
    if (!Has(window.p,33)) return false;
    auto objName=View(name.first), fnName=View(name.second);
    Ref obj(Call<Obj>(window.p,30,&objName));
    if (!Call<int>(obj.p,9)) {
        obj=Ref(api.newObject(nullptr,nullptr));
        if (!obj.p || !Call<int>(window.p,32,&objName,obj.Share(),0)) return false;
    }
    const std::wstring full=name.first+L"#"+name.second;
    auto key=View(full);
    static Handler handler{StaticBase(sizeof(Handler)),&Invoke};
    Ref fn(api.newFunction(&key,&handler));
    if (!fn.p || !Call<int>(obj.p,32,&fnName,fn.Take(),0)) return false;
    GhGmodMenuSignal(256);
    return true;
}

inline void ContextCreated(Obj, Obj browser, Obj frame, Obj context) noexcept {
    Ref b(browser),f(frame),c(context);
    try {
        GhGmodMenuSignal(32);
        if (!Trusted(frame)) return;
        GhGmodMenuSignal(64);
        const auto page=State().find(BrowserID(browser));
        if (page==State().end()) return;
        // Snapshot the names before an invocation can change the page.
        const auto names=page->second.bindings;
        for (const auto& name:names) if (!Bind(context,name)) GhGmodMenuSignal(8192);
    } catch (...) { GhGmodMenuSignal(8192); }
}
inline void ContextReleased(Obj, Obj browser, Obj frame, Obj context) noexcept {
    Ref b(browser),f(frame),c(context);
    const auto page=State().find(BrowserID(browser));
    if (page!=State().end() && Call<int>(frame,14)) page->second.callbacks.clear();
}
inline void Destroyed(Obj, Obj browser) noexcept {
    Ref b(browser);
    State().erase(BrowserID(browser));
}
inline bool Deliver(Page& page,Obj ctx,Obj fields,bool forget) {
    const int id=Call<int>(fields,13,size_t(0));
    auto found=page.callbacks.find(id);
    if (found==page.callbacks.end()) return false;
    Callback target=std::move(found->second);
    page.callbacks.erase(found);
    if (forget) return true;
    if (!Call<int>(target.context.p,1) || !Call<int>(ctx,7,target.context.Share())) return false;
    Ref list(Call<Obj>(fields,18,size_t(1)));
    const auto count=Call<size_t>(list.p,7);
    if (!list.p || count>512 || !Has(target.function.p,46)) return false;
    std::vector<Ref> values;
    std::vector<Obj> args;
    unsigned remaining=16384;
    for (size_t i=0;i<count;++i) {
        Ref child(Call<Obj>(list.p,11,i));
        values.emplace_back(ToV8(child.p,remaining));
        if (!values.back().p) return false;
    }
    args.reserve(count);
    for (auto& v:values) args.push_back(v.Take());
    Ref result(Call<Obj>(target.function.p,45,Obj(nullptr),count,args.data()));
    if (result.p) GhGmodMenuSignal(2048);
    return result.p!=nullptr;
}
inline int Message(Obj, Obj browser, Obj frame, int source, Obj message) noexcept {
    Ref b(browser),f(frame),m(message);
    try {
        const int id=BrowserID(browser);
        if (source!=0 || id<=0 || !Call<int>(message,0)) return 0;
        OwnedString name{Call<Str*>(message,3)};
        const auto op=name.Read();
        Ref fields(Call<Obj>(message,4));
        if (!Has(fields.p,19)) return 0;
        if (op==L"RegisterFunction") {
            // The browser registers these before navigating away from its blank
            // initial document. Save names only. Bind later in the menu context.
            OwnedString object{Call<Str*>(fields.p,15,size_t(0))},function{Call<Str*>(fields.p,15,size_t(1))};
            if (!Identifier(object.Read()) || !Identifier(function.Read())) return 0;
            if (!State().count(id) && State().size()>=64) return 0;
            auto& page=State()[id];
            Name binding{std::wstring(object.Read()),std::wstring(function.Read())};
            if (!Matches(page,binding)) {
                if (page.bindings.size()>=512) return 0;
                page.bindings.push_back(binding);
            }
            GhGmodMenuSignal(128);
            if (Trusted(frame)) {
                Ref context(Call<Obj>(frame,21));
                if (context.p && !Bind(context.p,binding)) GhGmodMenuSignal(8192);
            }
            return 1;
        }
        if (!Trusted(frame)) return 0;
        const auto page=State().find(id);
        if (page==State().end()) return 0;
        Ref ctx(Call<Obj>(frame,21));
        Enter enter(ctx.p);
        if (!enter.ctx) return 0;
        if (op==L"ExecuteJavaScript") {
            // Only the game's own PID_BROWSER may send the normal menu
            // update, never a network document, subframe or another renderer.
            OwnedString url{Call<Str*>(fields.p,15,size_t(0))},sourceCode{Call<Str*>(fields.p,15,size_t(1))};
            if (sourceCode.Read().empty()) return 0;
            Obj result=nullptr,exception=nullptr;
            const int ok=Call<int>(ctx.p,8,sourceCode.s,url.s,1,&result,&exception);
            Ref value(result),error(exception);
            GhGmodMenuSignal(ok ? 1024 : 8192);
            return 1;
        }
        if (op==L"ExecuteCallback" || op==L"ForgetCallback") {
            if (!Deliver(page->second,ctx.p,fields.p,op==L"ForgetCallback")) GhGmodMenuSignal(8192);
            return 1;
        }
    } catch (...) { GhGmodMenuSignal(8192); }
    return 0;
}

struct Renderer {
    Base base;
    Obj webkit,created;
    decltype(&Destroyed) destroyed;
    Obj load;
    decltype(&ContextCreated) contextCreated;
    decltype(&ContextReleased) contextReleased;
    Obj exception,focus;
    decltype(&Message) message;
};
static_assert(sizeof(Renderer)==112 && sizeof(Handler)==48);
inline Obj Get(Obj) {
    static Renderer handler{StaticBase(sizeof(Renderer)),nullptr,nullptr,&Destroyed,nullptr,
                            &ContextCreated,&ContextReleased,nullptr,nullptr,&Message};
    GhGmodMenuSignal(16);
    return &handler;
}
} // namespace ghcefmenu
