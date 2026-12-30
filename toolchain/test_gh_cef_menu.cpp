// Exercise CEF 86's renderer contract with local, synthetic browser objects.
// This test never starts Chromium or loads game files.
#include <cassert>
#include <iostream>
static unsigned progress;
static void GhGmodMenuSignal(unsigned bits) { progress |= bits; }
#include "gh_cef_menu.h"
using namespace ghcefmenu;

struct Table {
    Base base{
        sizeof(Base)+48*sizeof(Obj),
        [](Obj p){++static_cast<Table*>(p)->refs;},
        [](Obj p){assert(--static_cast<Table*>(p)->refs>=0);return 0;},
        [](Obj){return 0;}, [](Obj){return 1;}
    };
    Obj slots[48]{};
    int refs=0;
    Obj Own() { base.retain(this); return this; }
    template<class F> void Set(size_t i,F f) { slots[i]=reinterpret_cast<Obj>(+f); }
};
static Table browser,frame,context,global,object,method,message,fields,list,number,argument,callback;
static Table* const tables[] = {&browser,&frame,&context,&global,&object,&method,&message,&fields,&list,
                               &number,&argument,&callback};
static std::wstring_view url=L"about:blank",operation=L"RegisterFunction",function=L"Run";
static const wchar_t* mainPage=L"asset://garrysmod/html/menu.html#/start";
static int browserId=20,depth=0,bindings=0,dispatches=0,callbacks=0,scripts=0,cb=-1;
static bool mainFrame=true;
static Str* Text(std::wstring_view s) {return new Str(View(s));}
static std::wstring_view Read(const Str* s) {return {s->text,s->length};}
static Handler* activeHandler;
static int Valid(Obj){return 1;}
static void Setup() {
    api.freeString=[](Str* s){delete s;};
    api.current=[](){return context.Own();};
    api.newObject=[](Obj,Obj){return object.Own();};
    api.newFunction=[](const Str* name,Obj h){
        assert(Read(name)==L"lua#Run");
        activeHandler=static_cast<Handler*>(h);
        return method.Own();
    };
    api.newMessage=[](const Str* s){assert(Read(s)==L"ExecuteFunction");return message.Own();};
    api.list=[](){return list.Own();};
    api.value=[](){return number.Own();};
    api.number=[](double n){assert(n==42);return argument.Own();};
    browser.Set(9,[](Obj){return browserId;});
    frame.Set(0,Valid);
    frame.Set(14,[](Obj){return int(mainFrame);});
    frame.Set(19,[](Obj){return Text(url);});
    frame.Set(21,[](Obj){return context.Own();});
    frame.Set(24,[](Obj,int pid,Obj msg){Ref consume(msg);assert(pid==0 && msg==&message);++dispatches;});
    context.Set(1,Valid);
    context.Set(2,[](Obj){return browser.Own();});
    context.Set(3,[](Obj){return frame.Own();});
    context.Set(4,[](Obj){return global.Own();});
    context.Set(5,[](Obj){++depth;return 1;});
    context.Set(6,[](Obj){--depth;return 1;});
    context.Set(7,[](Obj,Obj c){Ref consume(c);return int(c==&context);});
    context.Set(8,[](Obj,Str* src,Str*,int start,Obj*,Obj*){
        assert(Read(src)==L"fixture" && start==1 && depth==1); ++scripts; return 1;
    });
    global.Set(30,[](Obj,Str* key)->Obj{assert(Read(key)==L"lua");return nullptr;});
    global.Set(32,[](Obj,Str* key,Obj value,int attr){
        Ref consume(value); assert(value==&object && Read(key)==L"lua" && attr==0); return 1;
    });
    object.Set(32,[](Obj,Str* key,Obj value,int attr){
        Ref consume(value);assert(value==&method && Read(key)==L"Run" && !attr);++bindings;return 1;
    });
    argument.Set(6,Valid);
    argument.Set(17,[](Obj){return 42.0;});
    callback.Set(12,Valid);
    callback.Set(45,[](Obj,Obj receiver,size_t n,Obj* args){
        assert(!receiver && n==1 && args[0]==&argument);Ref take(args[0]);++callbacks;return method.Own();
    });
    number.Set(6,[](Obj){return 4;});
    number.Set(9,[](Obj){return 42.0;});
    number.Set(17,[](Obj,double d){assert(d==42);return 1;});
    message.Set(0,Valid);
    message.Set(3,[](Obj){return Text(operation);});
    message.Set(4,[](Obj){return fields.Own();});
    fields.Set(6,[](Obj,size_t n){assert(n==4);return 1;});
    fields.Set(13,[](Obj,size_t i){assert(!i);return cb;});
    fields.Set(15,[](Obj,size_t i){
        if(operation==L"RegisterFunction") return Text(i?function:L"lua");
        return Text(i?L"fixture":L"local");
    });
    fields.Set(18,[](Obj,size_t i){assert(i==1);return list.Own();});
    fields.Set(22,[](Obj,size_t i,int v){assert(i==2);cb=v;return 1;});
    fields.Set(24,[](Obj,size_t i,Str* v){assert(Read(v)==(i==0?L"lua":L"Run"));return 1;});
    fields.Set(27,[](Obj,size_t i,Obj l){Ref consume(l);assert(l==&list && i==3);return 1;});
    list.Set(6,[](Obj,size_t n){assert(n==1);return 1;});
    list.Set(7,[](Obj){return size_t(1);});
    list.Set(11,[](Obj,size_t i){assert(!i);return number.Own();});
    list.Set(19,[](Obj,size_t i,Obj v){Ref consume(v);assert(v==&number && !i);return 1;});
}
static int Notify(int source=0){
    return Message(nullptr,browser.Own(),frame.Own(),source,message.Own());
}
static int Click(bool withCallback=false) {
    Str name=View(L"lua#Run");
    Obj args[2]={argument.Own(),withCallback ? callback.Own() : nullptr};
    return activeHandler->execute(activeHandler,&name,object.Own(),withCallback?2:1,args,nullptr,nullptr);
}
static void Healthy() {
    assert(depth==0);
    for(auto table:tables) assert(!table->refs);
}
int main(){
    Setup();
    assert(!MenuURL(L"asset://garrysmod/html/menu.html.evil"));
    assert(!MenuURL(L"asset://garrysmod.other/html/menu.html"));
    assert(!MenuURL(L"https://example.invalid/#asset://garrysmod/html/menu.html"));
    assert(!Identifier(L"constructor") && !Identifier(L"__proto__") && !Identifier(L"foo.bar"));
    Table shortTable;
    shortTable.base.size=sizeof(Base);
    shortTable.Set(14,Valid);
    assert(!Call<int>(&shortTable,14));
    assert(!Load([](const char*)->Obj{return nullptr;}));
    assert(!Notify(1) && !bindings);
    function=L"__proto__"; assert(!Notify()); function=L"Run";
    assert(Notify() && !bindings && State().at(browserId).bindings.size()==1);
    auto* renderer=static_cast<Renderer*>(Get(nullptr));
    auto create=[&]{renderer->contextCreated(renderer,browser.Own(),frame.Own(),context.Own());};
    create();assert(!bindings);
    url=mainPage;
    mainFrame=false;create();assert(!bindings);
    mainFrame=true;create();assert(bindings==1 && activeHandler);
    assert(Notify() && bindings==2 && State().at(browserId).bindings.size()==1);
    assert(Click() && dispatches==1 && cb==-1);
    assert(Click(true) && cb==0 && dispatches==2 && callback.refs==1);
    operation=L"ExecuteCallback";
    assert(Notify() && callbacks==1 && !callback.refs && !context.refs);
    Healthy();
    operation=L"ExecuteJavaScript";
    assert(Notify() && scripts==1);
    url=L"https://example.invalid/";
    assert(!Notify() && !Click() && scripts==1 && dispatches==2);
    url=mainPage;mainFrame=false;
    assert(!Notify() && !Click());
    mainFrame=true;browserId=21;
    assert(!Notify() && !Click());
    browserId=20;
    assert(Click(true));
    renderer->contextReleased(renderer,browser.Own(),frame.Own(),context.Own());
    assert(!callback.refs && !context.refs);
    renderer->destroyed(renderer,browser.Own());
    assert(State().empty() && !Click());
    Healthy();
    assert((progress & 0xff0)==0xff0 && !(progress & 8192));
    std::cout<<"CEF 86 menu registration, dispatch, callback, frame isolation and lifetimes passed\n";
}
