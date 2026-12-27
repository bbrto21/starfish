/*
 * Copyright (c) 2026-present Samsung Electronics Co., Ltd
 *
 *  This library is free software; you can redistribute it and/or
 *  modify it under the terms of the GNU Lesser General Public
 *  License as published by the Free Software Foundation; either
 *  version 2.1 of the License, or (at your option) any later version.
 *
 *  This library is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 *  Lesser General Public License for more details.
 *
 *  You should have received a copy of the GNU Lesser General Public
 *  License along with this library; if not, write to the Free Software
 *  Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301
 *  USA
 */

#include "ShellConfig.h"

#include "gtest/gtest.h"

#include "LWEWebView.h"
#include "Window.h"

#include <arpa/inet.h>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <netinet/in.h>
#include <string>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>

namespace StarfishShell {

LWE::WebContainer::WebContainerArguments getWebContainerArgs();
LWE::WebContainer::RendererGLConfiguration getRendererConfig(Window* window);

namespace {

    // Set once Destroy() of the view under test has returned. The embedder
    // may free what its callbacks use from then on.
    std::atomic<bool> destroyed;
    std::atomic<int> callbacksAfterDestroy;

    void noteCallback()
    {
        if (destroyed) {
            callbacksAfterDestroy++;
        }
    }

    LWE::WebContainer::RendererGLConfiguration watchedConfig(Window* window)
    {
        auto inner = getRendererConfig(window);
        LWE::WebContainer::RendererGLConfiguration config;
        config.onMakeCurrent = [inner](LWE::WebContainer* c) {
            noteCallback();
            inner.onMakeCurrent(c);
        };
        config.onSwapBuffers = [inner](LWE::WebContainer* c, bool sync) {
            noteCallback();
            inner.onSwapBuffers(c, sync);
        };
        config.onCreateSharedContext = [inner](LWE::WebContainer* c) {
            noteCallback();
            return inner.onCreateSharedContext(c);
        };
        config.onDestroyContext = [inner](LWE::WebContainer* c, uintptr_t x) {
            noteCallback();
            return inner.onDestroyContext(c, x);
        };
        config.onClearCurrentContext = [inner](LWE::WebContainer* c) {
            noteCallback();
            return inner.onClearCurrentContext(c);
        };
        config.onMakeCurrentWithContext = [inner](LWE::WebContainer* c,
                                                  uintptr_t x) {
            noteCallback();
            return inner.onMakeCurrentWithContext(c, x);
        };
        config.onGetProcAddress = [inner](LWE::WebContainer* c,
                                          const char* name) {
            noteCallback();
            return inner.onGetProcAddress(c, name);
        };
        config.onIsSupportedExtension = [inner](LWE::WebContainer* c,
                                                const char* name) {
            noteCallback();
            return inner.onIsSupportedExtension(c, name);
        };
        return config;
    }

    struct GLContainer {
        using View = LWE::WebContainer;
        static View* create(Window* window, bool watched)
        {
            if (!watched) {
                return LWE::WebContainer::CreateGL(getWebContainerArgs(),
                                                   getRendererConfig(window));
            }
            View* view = LWE::WebContainer::CreateGL(getWebContainerArgs(),
                                                     watchedConfig(window));
            view->RegisterOnConsoleMessageHandler(
                [](View*, const LWE::ConsoleMessage&) { noteCallback(); });
            view->RegisterShowAlertHandler(
                [](View*, const std::string&, const std::string&) {
                    noteCallback();
                });
            return view;
        }
        static void addTimeout(View* view, void (*callback)(void*))
        {
            view->AddTimeout(callback, nullptr, 100);
        }
    };

#if defined(STARFISH_SHELL_X11)
    // Owns its X window and EGL context, and frees both in Destroy().
    struct X11View {
        using View = LWE::WebView;
        static View* create(Window*, bool)
        {
            return LWE::WebView::Create(nullptr, 0, 0, 320, 240, 1, "serif",
                                        "ko-KR", "Asia/Seoul");
        }
        static void addTimeout(View*, void (*)(void*))
        {
            FAIL() << "LWE::WebView has no timeouts";
        }
    };
#endif

    std::string writePage()
    {
        char directory[] = "/tmp/starfish_destroy_test_XXXXXX";
        if (!mkdtemp(directory)) {
            return std::string();
        }
        std::string path = std::string(directory) + "/index.html";
        std::ofstream(path)
            << "<!DOCTYPE html><p id=p>page</p>"
               "<iframe srcdoc='<p>1</p>'></iframe><canvas id=c></canvas>"
               "<canvas id=c2></canvas><canvas id=c3></canvas>"
               "<input id=i><a id=a href='x.html'>a</a>"
               "<form id=f action='y.html'></form>";
        return "file://" + path;
    }

    // Answers every request after a delay, so that the answer reaches a
    // view that is gone by then. Returns its port.
    int serveSlowly()
    {
        int listener = socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in address = {};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        socklen_t length = sizeof(address);
        if (listener < 0 ||
            bind(listener, reinterpret_cast<sockaddr*>(&address), length) ||
            listen(listener, 8) ||
            getsockname(listener, reinterpret_cast<sockaddr*>(&address),
                        &length)) {
            return 0;
        }
        std::thread([listener] {
            while (true) {
                int connection = accept(listener, nullptr, nullptr);
                if (connection < 0) {
                    return;
                }
                char request[2048];
                (void)read(connection, request, sizeof(request));
                usleep(300 * 1000);
                static const char response[] =
                    "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\n"
                    "Access-Control-Allow-Origin: *\r\nContent-Length: 4\r\n"
                    "Connection: close\r\n\r\ndata";
                (void)write(connection, response, sizeof(response) - 1);
                close(connection);
            }
        }).detach();
        return ntohs(address.sin_port);
    }

    // True if another view of the process still runs script and draws.
    template <class View>
    bool stillWorks(View* view)
    {
        static const char* draw = R"JS(
            (function() {
                var gl = document.createElement('canvas').getContext('webgl');
                if (!gl)
                    return 'ok';
                gl.clearColor(1, 0, 0, 1);
                gl.clear(gl.COLOR_BUFFER_BIT);
                var pixel = new Uint8Array(4);
                gl.readPixels(0, 0, 1, 1, gl.RGBA, gl.UNSIGNED_BYTE, pixel);
                return pixel[0] == 255 ? 'ok' : 'wrong color';
            })()
        )JS";
        return view->EvaluateJavaScript(draw) == "ok";
    }

    enum Options {
        None = 0,
        ThreadMode = 1,
        FinalizeAtOnce = 2,
        // The embedder destroys the view by itself 100ms into the script:
        // from a timeout of the view, which embedder.wait() lets run, or
        // from the thread of the test.
        DestroyByTimeout = 4,
        DestroyFromThread = 8
    };

    // Runs in a process of its own. A page calls embedder.exit(), which
    // destroys the page's view, and its script goes on. `script` sees the
    // page's elements as the variables set up below, and SLOW in it is the
    // URL of the slow server.
    template <class Kind>
    void destroyFromScript(std::string script, int options)
    {
        using View = typename Kind::View;
        if (options & ThreadMode) {
            LWE::LWE::Initialize("/tmp/starfish_storage/",
                                 LWE::InitializeOption::PreferSeparateThread);
            ASSERT_TRUE(LWE::LWE::IsUsingSeparateThread());
        } else {
            LWE::LWE::Initialize("/tmp/starfish_storage/");
        }
        Window* window = Window::create();
        window->setInitHint(HINT_VISIBLE, 0);
        window->init("Starfish", 800, 600);

        static std::atomic<View*> view;
        view = Kind::create(window, true);
        View* witness = Kind::create(window, false);
        ASSERT_TRUE(view.load());
        ASSERT_TRUE(witness);

        // Destroy() ends every callback of the view.
        view.load()->RegisterOnPageStartedHandler(
            [](View*, const std::string&) { noteCallback(); });
        view.load()->AddJavaScriptInterface(
            "embedder", "exit", [](const std::string&) -> std::string {
                noteCallback();
                if (View* live = view.exchange(nullptr)) {
                    live->Destroy();
                    destroyed = true;
                }
                return std::string();
            });

        static Window* loopOwner;
        loopOwner = window;
        view.load()->AddJavaScriptInterface(
            "embedder", "wait", [](const std::string&) -> std::string {
                loopOwner->appLoop()->start(0.5);
                return std::string();
            });

        std::string url = writePage();
        ASSERT_FALSE(url.empty());
        view.load()->LoadURL(url);
        witness->LoadURL(url);
        window->appLoop()->start(1);
        ASSERT_TRUE(view.load());

        int port = serveSlowly();
        ASSERT_TRUE(port);
        std::string slow = "'http://127.0.0.1:" + std::to_string(port) + "/'";
        for (size_t at; (at = script.find("SLOW")) != std::string::npos;) {
            script.replace(at, 4, slow);
        }
        // The page shares its local storage with the witness, which is how
        // the test sees that the script went on to its end.
        std::string mark = "went-on-" + std::to_string(getpid());
        // The script of FinalizeAtOnce has to run before the call returns.
        script = std::string(options & FinalizeAtOnce ? "(" : "setTimeout(") +
                 "() => { var d = document, w = window, "
                 "p = d.getElementById('p'), c = d.getElementById('c'), "
                 "i = d.getElementById('i'), a = d.getElementById('a'), "
                 "f = d.getElementById('f'), fr = frames[0], "
                 "x = d.getElementById('c2').getContext('2d'), "
                 "g = d.getElementById('c3').getContext('webgl'); "
                 "x.fillRect(0, 0, 1, 1); try { " +
                 script + "; } finally { localStorage.setItem('" + mark +
                 "', 1) } }" +
                 (options & FinalizeAtOnce ? ")(); 0" : ", 0); 0");
        std::thread other;
        if (options & DestroyByTimeout) {
            Kind::addTimeout(view.load(), [](void*) {
                if (View* live = view.exchange(nullptr)) {
                    live->Destroy();
                    destroyed = true;
                }
            });
        }
        view.load()->EvaluateJavaScript(script);
        if (options & DestroyFromThread) {
            other = std::thread([] {
                usleep(100 * 1000);
                if (View* live = view.exchange(nullptr)) {
                    live->Destroy();
                    destroyed = true;
                }
            });
        }

        if (!(options & FinalizeAtOnce)) {
            window->appLoop()->start(1);
            EXPECT_FALSE(view.load());
            EXPECT_EQ("1", witness->EvaluateJavaScript(
                               "localStorage.getItem('" + mark + "')"));
            witness->EvaluateJavaScript("localStorage.removeItem('" + mark +
                                        "')");
            EXPECT_TRUE(stillWorks(witness));
        }
        EXPECT_EQ(0, callbacksAfterDestroy.load());

        if (other.joinable()) {
            other.join();
        }
        witness->Destroy();
        if (View* live = view.exchange(nullptr)) {
            live->Destroy();
        }
        delete window;
        LWE::LWE::Finalize();
    }

    template <class Kind>
    void expectCleanExit(const char* script, int options)
    {
        GTEST_FLAG_SET(death_test_style, "threadsafe");
        EXPECT_EXIT(
            {
                destroyFromScript<Kind>(script, options);
                exit(::testing::Test::HasFailure() ? 1 : 0);
            },
            ::testing::ExitedWithCode(0), "");
    }

} // namespace

// A process cannot outlive a crash or change its thread mode, hence a fresh
// one for each test.
#define DESTROY_FROM_SCRIPT(name, script)                 \
    TEST(DestroyDuringScriptDeathTest, name)              \
    {                                                     \
        expectCleanExit<GLContainer>(script, None);       \
    }                                                     \
    TEST(DestroyDuringScriptThreadModeDeathTest, name)    \
    {                                                     \
        expectCleanExit<GLContainer>(script, ThreadMode); \
    }

// What a page may go on to do after the call that destroyed its view
// returned.
#define AFTER_DESTROY(name, action) \
    DESTROY_FROM_SCRIPT(name, "embedder.exit('');" action)

AFTER_DESTROY(Title, "d.title='x'")
AFTER_DESTROY(ConsoleLog, "console.log('x')")
AFTER_DESTROY(Remove, "p.remove()")
AFTER_DESTROY(LocationHref, "location.href='about:blank'")
AFTER_DESTROY(WindowOpen, "w.open('about:blank')")
AFTER_DESTROY(SetTimeout, "setTimeout(()=>{},0)")
AFTER_DESTROY(InnerHTML, "p.innerHTML='<b>x</b>'")
AFTER_DESTROY(Append, "d.body.appendChild(d.createElement('div'))")
AFTER_DESTROY(AppendIframe, "d.body.appendChild(d.createElement('iframe'))")
AFTER_DESTROY(AppendImage,
              "var im=new Image();im.src='x.png';d.body.appendChild(im)")
AFTER_DESTROY(AppendScript,
              "var s=d.createElement('script');s.src='x.js';"
              "d.body.appendChild(s)")
AFTER_DESTROY(Style, "p.style.color='red'")
AFTER_DESTROY(GetComputedStyle, "getComputedStyle(p).color")
AFTER_DESTROY(BoundingClientRect, "p.getBoundingClientRect()")
AFTER_DESTROY(OffsetWidth, "p.offsetWidth")
AFTER_DESTROY(ScrollTo, "w.scrollTo(0,10)")
AFTER_DESTROY(Focus, "i.focus()")
AFTER_DESTROY(Click, "a.click()")
AFTER_DESTROY(Submit, "f.submit()")
AFTER_DESTROY(Fetch, "fetch('x.html')")
AFTER_DESTROY(XHR, "var x=new XMLHttpRequest();x.open('GET','x.html');x.send()")
AFTER_DESTROY(XHRSync,
              "var x=new XMLHttpRequest();x.open('GET','x.html',false);"
              "x.send()")
AFTER_DESTROY(RequestAnimationFrame, "requestAnimationFrame(()=>{})")
AFTER_DESTROY(LocalStorage, "localStorage.setItem('a','b')")
AFTER_DESTROY(SessionStorage, "sessionStorage.setItem('a','b')")
AFTER_DESTROY(Cookie, "d.cookie='a=b'")
AFTER_DESTROY(HistoryPushState, "history.pushState(null,'','#x')")
AFTER_DESTROY(HistoryBack, "history.back()")
AFTER_DESTROY(Reload, "location.reload()")
AFTER_DESTROY(Hash, "location.hash='#y'")
AFTER_DESTROY(PostMessage, "w.postMessage('x','*')")
AFTER_DESTROY(Canvas2D, "c.getContext('2d').fillRect(0,0,1,1)")
AFTER_DESTROY(Alert, "alert('x')")
AFTER_DESTROY(DocumentWrite, "d.open();d.write('x');d.close()")
AFTER_DESTROY(FrameAccess, "fr.document.body.innerHTML='x'")
AFTER_DESTROY(FrameRemove, "d.querySelector('iframe').remove()")
AFTER_DESTROY(MatchMedia, "matchMedia('(min-width:1px)').matches")
AFTER_DESTROY(InnerWidth, "w.innerWidth")
AFTER_DESTROY(DevicePixelRatio, "w.devicePixelRatio")
AFTER_DESTROY(Screen, "screen.width")
AFTER_DESTROY(Navigator, "navigator.userAgent")
AFTER_DESTROY(WebSocket, "new WebSocket('ws://127.0.0.1:1/')")
AFTER_DESTROY(Close, "w.close()")
AFTER_DESTROY(Promise, "Promise.resolve().then(()=>{d.title='y'})")
AFTER_DESTROY(DestroyAgain, "embedder.exit('')")
AFTER_DESTROY(Audio, "new Audio('x.mp3').play()")
AFTER_DESTROY(MutationObserver,
              "new MutationObserver(()=>{}).observe(d.body,{childList:true});"
              "d.body.appendChild(d.createElement('p'))")
AFTER_DESTROY(ResizeObserver, "new ResizeObserver(()=>{}).observe(p)")
AFTER_DESTROY(IntersectionObserver,
              "new IntersectionObserver(()=>{}).observe(p)")
AFTER_DESTROY(FontLoad, "d.fonts.load('10px serif')")
AFTER_DESTROY(Selection, "getSelection().selectAllChildren(p)")
AFTER_DESTROY(ElementFromPoint, "d.elementFromPoint(1,1)")
AFTER_DESTROY(Animate, "p.animate([{opacity:0},{opacity:1}],100)")
AFTER_DESTROY(SetInterval, "setInterval(()=>{},10)")
AFTER_DESTROY(DispatchEvent, "p.dispatchEvent(new Event('click'))")
AFTER_DESTROY(CreateObjectURL, "URL.createObjectURL(new Blob(['x']))")
AFTER_DESTROY(PerformanceNow, "performance.now()")
AFTER_DESTROY(Canvas2DOfBefore, "x.fillRect(0,0,2,2);x.getImageData(0,0,1,1)")
AFTER_DESTROY(CanvasToDataURL, "d.getElementById('c2').toDataURL()")
AFTER_DESTROY(CanvasResize,
              "d.getElementById('c2').width=10;x.fillRect(0,0,1,1)")
AFTER_DESTROY(DrawCanvasToCanvas,
              "c.getContext('2d').drawImage(d.getElementById('c2'),0,0)")
AFTER_DESTROY(Video,
              "var v=d.createElement('video');v.src='x.mp4';"
              "d.body.appendChild(v);v.play()")
AFTER_DESTROY(ImageDecode, "var im=new Image();im.src='x.png';im.decode()")
// These throw where the build leaves the interface out.
AFTER_DESTROY(WebGL, "c.getContext('webgl')")
AFTER_DESTROY(WebGLOfBefore,
              "g.clear(g.COLOR_BUFFER_BIT);g.createTexture();"
              "g.getParameter(g.VERSION)")
AFTER_DESTROY(Worker, "new Worker('x.js')")
AFTER_DESTROY(BroadcastChannel, "new BroadcastChannel('x').postMessage(1)")

// Where the call that destroys the view may come from. The frames that ran
// the script use the view again when the script returns.
DESTROY_FROM_SCRIPT(InListenerOfDispatchedEvent,
                    "p.addEventListener('click',()=>embedder.exit(''));"
                    "p.click();d.title='z'")
DESTROY_FROM_SCRIPT(InToStringOfArgument,
                    "d.title={toString(){embedder.exit('');return 'z'}};"
                    "p.remove()")
DESTROY_FROM_SCRIPT(InFrame,
                    "fr.eval(\"parent.embedder.exit('')\");"
                    "fr.document.title='z';d.title='z'")
DESTROY_FROM_SCRIPT(InPromiseReaction,
                    "Promise.resolve().then(()=>{embedder.exit('');"
                    "d.title='z'})")
DESTROY_FROM_SCRIPT(InMutationObserver,
                    "new MutationObserver(()=>{embedder.exit('');d.title='z'})"
                    ".observe(p,{attributes:true});p.title='q'")
DESTROY_FROM_SCRIPT(InAnimationFrame,
                    "requestAnimationFrame(()=>{embedder.exit('');"
                    "p.style.width='10px'});p.style.color='red'")
DESTROY_FROM_SCRIPT(InResizeObserver,
                    "new ResizeObserver(()=>{embedder.exit('');d.title='z'})"
                    ".observe(p)")
DESTROY_FROM_SCRIPT(InIntersectionObserver,
                    "new IntersectionObserver(()=>{embedder.exit('');"
                    "d.title='z'}).observe(p)")
DESTROY_FROM_SCRIPT(InLoadOfImage,
                    "var im=new Image();im.onerror=()=>{embedder.exit('');"
                    "d.title='z'};im.src='none.png';d.body.appendChild(im)")
DESTROY_FROM_SCRIPT(InLoadOfFrame,
                    "var n=d.createElement('iframe');n.onload=()=>{"
                    "embedder.exit('');n.remove()};d.body.appendChild(n)")
DESTROY_FROM_SCRIPT(InFetchReaction,
                    "fetch(SLOW).then(()=>{embedder.exit('');"
                    "d.title='z'})")
// A synchronous load runs a loop of its own inside the script.
DESTROY_FROM_SCRIPT(InSynchronousLoad,
                    "var r=new XMLHttpRequest();r.onreadystatechange=()=>"
                    "embedder.exit('');r.open('GET',SLOW,false);r.send();"
                    "d.title='z'")
AFTER_DESTROY(SynchronousLoad,
              "var r=new XMLHttpRequest();r.open('GET',SLOW,false);r.send();"
              "d.title='z';p.remove()")
// These answers arrive after the script has ended.
AFTER_DESTROY(SlowFetch, "fetch(SLOW).then(()=>{d.title='z'})")
AFTER_DESTROY(SlowXHR,
              "var r=new XMLHttpRequest();r.onload=()=>{d.title='z'};"
              "r.open('GET',SLOW);r.send()")
AFTER_DESTROY(SlowImage,
              "var im=new Image();im.src=SLOW;d.body.appendChild(im)")
AFTER_DESTROY(SlowScript,
              "var s=d.createElement('script');s.src=SLOW;"
              "d.body.appendChild(s)")
AFTER_DESTROY(SlowFrame,
              "var n=d.createElement('iframe');n.src=SLOW;"
              "d.body.appendChild(n)")
AFTER_DESTROY(LaterTimers,
              "setTimeout(()=>{d.title='z'},200);"
              "setInterval(()=>{d.title='y'},100);"
              "requestAnimationFrame(()=>{d.title='x'})")

#undef AFTER_DESTROY
#undef DESTROY_FROM_SCRIPT

// The engine cannot wait for the script once it is finalized.
TEST(DestroyDuringScriptDeathTest, FinalizeRightAfter)
{
    expectCleanExit<GLContainer>("embedder.exit('');d.title='z'",
                                 FinalizeAtOnce);
}

TEST(DestroyDuringScriptThreadModeDeathTest, FinalizeRightAfter)
{
    expectCleanExit<GLContainer>("embedder.exit('');d.title='z'",
                                 FinalizeAtOnce | ThreadMode);
}

// An embedder can run a loop of its own inside its function, a dialog for
// one, and destroy the view from a task of that loop.
TEST(DestroyDuringScriptDeathTest, InLoopOfEmbedderFunction)
{
    expectCleanExit<GLContainer>("embedder.wait('');d.title='z';p.remove()",
                                 DestroyByTimeout);
}

// The call waits for the script, whose view is gone when it goes on.
TEST(DestroyDuringScriptThreadModeDeathTest, FromAnotherThread)
{
    expectCleanExit<GLContainer>(
        "var t=Date.now();while(Date.now()-t<300);d.title='z';p.remove();"
        "setTimeout(()=>{d.title='y'},0)",
        DestroyFromThread | ThreadMode);
}

#if defined(STARFISH_SHELL_X11)
TEST(DestroyDuringScriptDeathTest, ViewWithItsOwnWindow)
{
    expectCleanExit<X11View>(
        "embedder.exit('');x.fillRect(0,0,2,2);c.getContext('2d');"
        "g&&g.clear(g.COLOR_BUFFER_BIT);p.style.color='red';p.offsetWidth",
        None);
}

TEST(DestroyDuringScriptDeathTest, ViewWithItsOwnWindowInAnimationFrame)
{
    expectCleanExit<X11View>(
        "requestAnimationFrame(()=>{embedder.exit('');"
        "p.style.width='10px'});p.style.color='red'",
        None);
}
#endif

} // namespace StarfishShell
