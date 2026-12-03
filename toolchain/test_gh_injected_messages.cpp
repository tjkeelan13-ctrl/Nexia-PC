#include "../src/loader/gh_injected_messages.h"

#include <cassert>
#include <deque>
#include <limits>

using ghinjected::ActivationBurst;
using ghinjected::Filter;
using ghinjected::ReadQueued;

namespace {

constexpr uintptr_t mainWindow = 2;
constexpr uintptr_t helperWindow = 3;
constexpr uintptr_t threadOnly = std::numeric_limits<uintptr_t>::max();
constexpr uint32_t activateApp = 0x001C;
constexpr uint32_t activate = 0x0006;
constexpr uint32_t setFocus = 0x0007;
constexpr uint32_t nonClientActivate = 0x0086;
constexpr uint32_t keyDown = 0x0100;
constexpr uint32_t keyUp = 0x0101;
constexpr uint32_t mouseMove = 0x0200;
constexpr uint32_t clickDown = 0x0201;
constexpr uint32_t clickUp = 0x0202;
constexpr uint32_t activation[] = {activateApp, activate, setFocus, nonClientActivate};

struct Message {
    uint32_t message = 0;
    uint32_t value = 0;
};

constexpr Filter any{0, mainWindow, 0, 0};
constexpr Filter keys{mainWindow, mainWindow, keyDown, keyUp};
constexpr Filter clicks{mainWindow, mainWindow, clickDown, clickUp};

void TestActivation()
{
    ActivationBurst<4> burst;
    assert(burst.Untouched());
    assert(!burst.Read(activation, keys, true, false));
    assert(!burst.Read(activation, keys, true, true));
    assert(burst.Untouched());

    const Filter focus{mainWindow, mainWindow, setFocus, setFocus};
    assert(!burst.Read(activation, focus, true, false));
    assert(burst.Read(activation, focus, false, true) == 2);
    assert(burst.Read(activation, focus, false, true) == 2);
    assert(burst.Untouched());
    assert(burst.Read(activation, focus, true, true) == 2);
    assert(!burst.Untouched());
    assert(!burst.Read(activation, focus, true, true));

    for (auto index : {0, 1, 3})
        assert(burst.Read(activation, any, true, false) == index);
    assert(!burst.Pending());

    burst.Reset();
    assert(burst.Untouched());
    for (auto index : {0, 1, 2, 3})
        assert(burst.Read(activation, any, true, false) == index);
    burst.Reset();
    burst.Hold();
    assert(!burst.Read(activation, any, true, true));
    burst.Reset();
    assert(burst.Read(activation, any, false, true) == 0);
}

void TestQueuedInput()
{
    std::deque<Message> queue{
        {mouseMove, 11}, {keyDown, 12}, {clickDown, 13}, {keyUp, 14}, {clickUp, 15},
    };
    Message msg{99, 88};

    // Stock head-only reads leave an earlier mismatched event in place.
    assert(!ReadQueued(queue, msg, keys, true, false));
    assert(msg.message == 99 && msg.value == 88 && queue.size() == 5);

    // A filtered read can observe or remove the first matching edge without
    // discarding the events before it or reversing the key/click pairs.
    assert(ReadQueued(queue, msg, keys, false, true) && msg.message == keyDown && msg.value == 12);
    assert(ReadQueued(queue, msg, keys, false, true) && msg.message == keyDown && queue.size() == 5);
    assert(ReadQueued(queue, msg, keys, true, true) && msg.message == keyDown && queue.size() == 4);
    assert(ReadQueued(queue, msg, keys, true, true) && msg.message == keyUp && msg.value == 14);
    assert(!ReadQueued(queue, msg, keys, true, true));
    assert(ReadQueued(queue, msg, clicks, true, true) && msg.message == clickDown && msg.value == 13);
    assert(ReadQueued(queue, msg, clicks, true, true) && msg.message == clickUp && msg.value == 15);
    assert(ReadQueued(queue, msg, any, true, true) && msg.message == mouseMove && msg.value == 11);
    assert(queue.empty());
}

void TestInterleavedMovementAndAim()
{
    constexpr uint32_t rawInput=0xff;
    const Filter raw{0,mainWindow,rawInput,rawInput};
    std::deque<Message> queue{{keyDown,1},{mouseMove,2},{rawInput,3},{keyUp,4},{rawInput,5}};
    Message event;
    assert(ReadQueued(queue,event,raw,false,true) && event.value==3);
    assert(ReadQueued(queue,event,raw,true,true) && event.value==3);
    assert(ReadQueued(queue,event,keys,true,true) && event.value==1);
    assert(ReadQueued(queue,event,raw,true,true) && event.value==5);
    assert(ReadQueued(queue,event,keys,true,true) && event.value==4);
    assert(ReadQueued(queue,event,any,true,true) && event.value==2 && queue.empty());
}

void TestWindowFilters()
{
    ActivationBurst<4> burst;
    std::deque<Message> queue{{keyDown, 11}};
    Message msg;
    for (uintptr_t window : {helperWindow, threadOnly}) {
        const Filter rejected{window, mainWindow, 0, 0};
        assert(!burst.Read(activation, rejected, true, true));
        assert(!ReadQueued(queue, msg, rejected, true, true));
    }
    assert(burst.Untouched() && queue.size() == 1);
    assert(ReadQueued(queue, msg, keys, true, true));
    assert(msg.message == keyDown && queue.empty());
}

} // namespace

int main()
{
    TestActivation();
    TestQueuedInput();
    TestInterleavedMovementAndAim();
    TestWindowFilters();
}
