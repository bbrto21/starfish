/*
 * Copyright (c) 2024-present Samsung Electronics Co., Ltd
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

#include <algorithm>
#include <arpa/inet.h>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <netinet/in.h>
#include <string>
#include <sys/socket.h>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace StarfishShell {

LWE::WebContainer::WebContainerArguments getWebContainerArgs()
{
    LWE::WebContainer::WebContainerArguments args{
        .width = 800,
        .height = 600,
        .devicePixelRatio = 1,
        .defaultFontName = "serif",
        .locale = "ko-KR",
        .timezoneID = "Asia/Seoul",
    };
    return args;
}

LWE::WebContainer::RendererGLConfiguration getRendererConfig(Window* window)
{
    LWE::WebContainer::RendererGLConfiguration config;
    config.onMakeCurrent = [window](LWE::WebContainer* wc) {
        if (!window->renderer()) {
            return;
        }
        window->renderer()->makeCurrent();
    };
    config.onSwapBuffers = [window](LWE::WebContainer* wc, bool mayNeedsSync) {
        if (!window->renderer()) {
            return;
        }
        window->renderer()->swapBuffers();
    };
    config.onCreateSharedContext =
        [window](LWE::WebContainer* wc) -> uintptr_t {
        if (!window->renderer()) {
            return 0;
        }
        return window->renderer()->createSharedContext();
    };
    config.onDestroyContext = [window](LWE::WebContainer* wc,
                                       uintptr_t context) -> bool {
        if (!window->renderer()) {
            return false;
        }
        return window->renderer()->destroyContext(context);
    };
    config.onClearCurrentContext = [window](LWE::WebContainer* wc) -> bool {
        if (!window->renderer()) {
            return false;
        }
        return window->renderer()->clearCurrentContext();
    };
    config.onMakeCurrentWithContext = [window](LWE::WebContainer* wc,
                                               uintptr_t context) -> bool {
        if (!window->renderer()) {
            return false;
        }
        return window->renderer()->makeCurrentWithContext(context);
    };
    config.onGetProcAddress = [window](LWE::WebContainer* wc,
                                       const char* name) -> void* {
        if (!window->renderer()) {
            return nullptr;
        }
        return window->renderer()->getProcAddress(name);
    };
    config.onIsSupportedExtension = [window](LWE::WebContainer* wc,
                                             const char* extension) -> bool {
        if (!window->renderer()) {
            return false;
        }
        return window->renderer()->isSupportedExtension(extension);
    };

    return config;
}

class WebContainerCreationTest : public ::testing::Test {
public:
    WebContainerCreationTest() = default;

protected:
    void SetUp() override
    {
        LWE::LWE::Initialize("/tmp/starfish_storage/");
        m_window = Window::create();
        m_window->setInitHint(HINT_VISIBLE, 0);
        m_window->init("Starfish", 800, 600);
    }

    void TearDown()
    {
        if (m_lwe) {
            m_lwe->Destroy();
            m_lwe = nullptr;
        }

        if (m_window) {
            delete m_window;
            m_window = nullptr;
        }
        LWE::LWE::Finalize();
    }

    Window* m_window = nullptr;
    LWE::WebContainer* m_lwe = nullptr;
};

TEST_F(WebContainerCreationTest, CreateGL)
{
    LWE::WebContainer::WebContainerArguments args = getWebContainerArgs();
    LWE::WebContainer::RendererGLConfiguration config =
        getRendererConfig(m_window);

    m_lwe = LWE::WebContainer::CreateGL(args, config);
    EXPECT_TRUE(m_lwe != nullptr);
}

#if defined(__linux__) && !defined(STARFISH_HEADLESS)
// The font files this process has mapped; FreeType maps the file of each
// face it opens.
static size_t countMappedFontFiles()
{
    size_t count = 0;
    std::ifstream maps("/proc/self/maps");
    std::string line;
    while (std::getline(maps, line)) {
        for (const char* suffix : { ".ttf", ".otf", ".ttc" }) {
            size_t length = strlen(suffix);
            if (line.size() >= length &&
                !line.compare(line.size() - length, length, suffix)) {
                count++;
                break;
            }
        }
    }
    return count;
}

// A view opens no face of its own for a system font file another view of
// the thread has open, and a closed view leaves none behind: the second
// view below draws the same text with the faces of the first.
TEST_F(WebContainerCreationTest, ViewsShareSystemFontFaces)
{
    const char* page =
        "<p style='font-family: serif'>serif <b>bold</b></p>"
        "<p style='font-family: sans-serif'>sans <i>it</i></p>"
        "<p style='font-family: monospace'>mono</p>";
    m_lwe = LWE::WebContainer::CreateGL(getWebContainerArgs(),
                                        getRendererConfig(m_window));
    ASSERT_TRUE(m_lwe);
    m_lwe->LoadData(page);
    m_window->appLoop()->start(1);
    size_t withOneView = countMappedFontFiles();
    ASSERT_GT(withOneView, 0u);

    LWE::WebContainer* second = LWE::WebContainer::CreateGL(
        getWebContainerArgs(), getRendererConfig(m_window));
    ASSERT_TRUE(second);
    second->LoadData(page);
    m_window->appLoop()->start(1);
    EXPECT_EQ(withOneView, countMappedFontFiles());

    m_lwe->Destroy();
    m_lwe = second;
    m_window->appLoop()->start(1);
    EXPECT_EQ(withOneView, countMappedFontFiles());
}

// The faces outlive the last view: the next view draws with them instead
// of opening the files again.
TEST_F(WebContainerCreationTest, SystemFontFacesOutliveTheLastView)
{
    const char* page = "<p style='font-family: serif'>serif <b>bold</b></p>";
    size_t withFirstView = 0;
    for (int round = 0; round < 3; round++) {
        LWE::WebContainer* view = LWE::WebContainer::CreateGL(
            getWebContainerArgs(), getRendererConfig(m_window));
        ASSERT_TRUE(view);
        view->LoadData(page);
        m_window->appLoop()->start(1);
        if (round == 0) {
            withFirstView = countMappedFontFiles();
            ASSERT_GT(withFirstView, 0u);
        }
        EXPECT_EQ(withFirstView, countMappedFontFiles());
        view->Destroy();
        m_window->appLoop()->start(1);
    }
}
#endif

#if defined(STARFISH_ENABLE_WEBGL)
TEST_F(WebContainerCreationTest, WebGLAfterRecreatingContainer)
{
    const char* draw = R"JS(
        (() => {
            const canvas = document.querySelector('canvas');
            const gl = canvas.getContext('webgl', { antialias: false });
            if (!gl)
                return false;
            for (let i = 0; i < 8; ++i)
                canvas.width = 64 + i;
            gl.clearColor(0, 1, 0, 1);
            gl.clear(gl.COLOR_BUFFER_BIT);
            const pixel = new Uint8Array(4);
            gl.readPixels(0, 0, 1, 1, gl.RGBA, gl.UNSIGNED_BYTE, pixel);
            return pixel[0] === 0 && pixel[1] === 255 &&
                   pixel[2] === 0 && pixel[3] === 255;
        })()
    )JS";

    for (int i = 0; i < 2; ++i) {
        SCOPED_TRACE(i);
        m_lwe = LWE::WebContainer::CreateGL(getWebContainerArgs(),
                                            getRendererConfig(m_window));
        ASSERT_TRUE(m_lwe);
        m_lwe->LoadData("<canvas></canvas>");
        if (i == 1) {
            // Collect the first view's old surfaces after its native GL
            // context is gone, with the second view already alive.
            auto settings = m_lwe->GetSettings();
            settings.SetIdleModeJob(LWE::IdleModeJob::ForceGC);
            settings.SetIdleModeCheckIntervalInMS(25);
            m_lwe->SetSettings(settings);
        }
        m_window->appLoop()->start(1);
        ASSERT_EQ("true", m_lwe->EvaluateJavaScript(draw));
        if (i == 0) {
            m_lwe->StopLoading();
            m_lwe->Destroy();
            m_lwe = nullptr;
            delete m_window;
            m_window = Window::create();
            m_window->setInitHint(HINT_VISIBLE, 0);
            m_window->init("Starfish", 800, 600);
        }
    }
}

// Tearing one window down must leave the GL of a view on another window
// usable; they share the process' default EGL display.
TEST_F(WebContainerCreationTest, WebGLSurvivesAnotherWindowTeardown)
{
    // Draws red, then green, and reads each back: first on the context the
    // previous call left current, then on a new one.
    static const char* draw = R"JS(
        (function() {
            function drawsBothColors(gl) {
                const pixel = new Uint8Array(4);
                for (const [r, g] of [[1, 0], [0, 1]]) {
                    gl.clearColor(r, g, 0, 1);
                    gl.clear(gl.COLOR_BUFFER_BIT);
                    gl.readPixels(0, 0, 1, 1, gl.RGBA, gl.UNSIGNED_BYTE,
                                  pixel);
                    if (pixel[0] !== r * 255 || pixel[1] !== g * 255 ||
                        pixel[2] !== 0 || pixel[3] !== 255)
                        return false;
                }
                return true;
            }
            function create() {
                return document.createElement('canvas').getContext(
                    'webgl', { antialias: false });
            }
            // The context drawn last is reused by the next call, before
            // anything else binds one.
            const kept = window.keptGL;
            if (kept && !drawsBothColors(kept))
                return false;
            const fresh = create();
            window.keptGL = fresh;
            return !!fresh && drawsBothColors(fresh);
        })()
    )JS";

    Window* otherWindow = Window::create();
    otherWindow->setInitHint(HINT_VISIBLE, 0);
    otherWindow->init("Starfish", 800, 600);
    LWE::WebContainer* other = LWE::WebContainer::CreateGL(
        getWebContainerArgs(), getRendererConfig(otherWindow));
    ASSERT_TRUE(other);
    other->LoadData("<p>other</p>");

    m_lwe = LWE::WebContainer::CreateGL(getWebContainerArgs(),
                                        getRendererConfig(m_window));
    ASSERT_TRUE(m_lwe);
    m_lwe->LoadData("<p>survivor</p>");
    m_window->appLoop()->start(1);
    EXPECT_EQ("true", other->EvaluateJavaScript(draw));
    EXPECT_EQ("true", m_lwe->EvaluateJavaScript(draw));

    other->StopLoading();
    other->Destroy();
    // The survivor binds its own context between the two teardown steps.
    EXPECT_EQ("true", m_lwe->EvaluateJavaScript(draw));
    delete otherWindow;

    m_window->appLoop()->start(1);
    EXPECT_EQ("true", m_lwe->EvaluateJavaScript(draw));
}

static void alternateWebGLBetweenViewsInThreadMode()
{
    // Each view fills a framebuffer of its own with its own colour, and on
    // the next call expects to read that colour back from the context it
    // kept. Landing on the other view's context reads the other colour.
    static const char* draw = R"JS(
        (function() {
            let gl = window.keptGL;
            if (gl) {
                const pixel = new Uint8Array(4);
                gl.readPixels(0, 0, 1, 1, gl.RGBA, gl.UNSIGNED_BYTE, pixel);
                for (let i = 0; i < 3; i++) {
                    if (pixel[i] !== window.viewColor[i] * 255)
                        return false;
                }
            } else {
                gl = window.keptGL = document.createElement('canvas')
                    .getContext('webgl', { antialias: false });
                if (!gl)
                    return false;
                const texture = gl.createTexture();
                gl.bindTexture(gl.TEXTURE_2D, texture);
                gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, 1, 1, 0, gl.RGBA,
                              gl.UNSIGNED_BYTE, null);
                gl.bindFramebuffer(gl.FRAMEBUFFER, gl.createFramebuffer());
                gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0,
                                        gl.TEXTURE_2D, texture, 0);
            }
            gl.clearColor(...window.viewColor, 1);
            gl.clear(gl.COLOR_BUFFER_BIT);
            return gl.getError() === gl.NO_ERROR;
        })()
    )JS";
    static const char* colors[2] = { "window.viewColor = [1, 0, 0]",
                                     "window.viewColor = [0, 1, 0]" };

    LWE::LWE::Initialize("/tmp/starfish_storage/",
                         LWE::InitializeOption::PreferSeparateThread);
    Window* windows[2];
    LWE::WebContainer* views[2];
    // Both windows are set up before the engine thread touches EGL.
    for (int i = 0; i < 2; i++) {
        windows[i] = Window::create();
        windows[i]->setInitHint(HINT_VISIBLE, 0);
        windows[i]->init("Starfish", 800, 600);
    }
    for (int i = 0; i < 2; i++) {
        views[i] = LWE::WebContainer::CreateGL(getWebContainerArgs(),
                                               getRendererConfig(windows[i]));
        ASSERT_TRUE(views[i]);
        views[i]->LoadData("<p>view</p>");
    }
    windows[0]->appLoop()->start(1);
    for (int i = 0; i < 2; i++) {
        views[i]->EvaluateJavaScript(colors[i]);
    }

    for (int round = 0; round < 3; round++) {
        EXPECT_EQ("true", views[0]->EvaluateJavaScript(draw));
        EXPECT_EQ("true", views[1]->EvaluateJavaScript(draw));
    }

    for (int i = 0; i < 2; i++) {
        views[i]->Destroy();
        delete windows[i];
    }
    LWE::LWE::Finalize();
}

// Embedders that host several views run the engine on its own thread, so
// every view's renderer binds its contexts on that one thread. A process
// cannot change its thread mode, hence the fresh one.
TEST(WebContainerThreadModeDeathTest, WebGLAlternatesBetweenViews)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_EXIT(
        {
            alternateWebGLBetweenViewsInThreadMode();
            exit(::testing::Test::HasFailure() ? 1 : 0);
        },
        ::testing::ExitedWithCode(0), "");
}
#endif

class WebContainerDestroyTest : public ::testing::Test {
public:
    WebContainerDestroyTest() = default;

protected:
    void SetUp() override
    {
        LWE::LWE::Initialize("/tmp/starfish_storage/");
        m_window = Window::create();
        m_window->setInitHint(HINT_VISIBLE, 0);
        m_window->init("Starfish", 800, 600);

        LWE::WebContainer::WebContainerArguments args = getWebContainerArgs();
        LWE::WebContainer::RendererGLConfiguration config =
            getRendererConfig(m_window);
        m_lwe = LWE::WebContainer::CreateGL(args, config);
    }

    void TearDown()
    {
        if (m_window) {
            delete m_window;
            m_window = nullptr;
        }
        LWE::LWE::Finalize();
    }

    Window* m_window = nullptr;
    LWE::WebContainer* m_lwe = nullptr;
};

TEST_F(WebContainerDestroyTest, Destroy)
{
    m_lwe->Destroy();
    // Expect no error.
    EXPECT_TRUE(true);
}

TEST_F(WebContainerDestroyTest, AddRemoveJavaScriptInterfaceBeforePageLoad)
{
    // Reproduces a crash where RemoveJavascriptInterface dereferenced
    // mainBrowsingContext() without checking it, which is still null
    // because no page has been loaded yet.
    m_lwe->AddJavaScriptInterface(
        "TEST", "echo1",
        [](std::string param) -> std::string { return param; });
    m_lwe->AddJavaScriptInterface(
        "TEST", "echo2",
        [](std::string param) -> std::string { return param; });
    m_lwe->RemoveJavascriptInterface("TEST", "");
    m_window->appLoop()->start(1);
    m_lwe->Destroy();
    // Expect no crash.
    EXPECT_TRUE(true);
}

class WebContainerTest : public ::testing::Test {
public:
    WebContainerTest() = default;

protected:
    static void SetUpTestCase()
    {
        // give some delay for x11 server
        usleep(1000000);
        LWE::LWE::Initialize("/tmp/starfish_storage/");
        window = Window::create();
        window->setInitHint(HINT_VISIBLE, 0);
        window->init("Starfish", 800, 600);

        LWE::WebContainer::WebContainerArguments args = getWebContainerArgs();
        LWE::WebContainer::RendererGLConfiguration config =
            getRendererConfig(window);
        lwe = LWE::WebContainer::CreateGL(args, config);
    }

    static void TearDownTestCase()
    {
        if (window) {
            window->appLoop()->start(1); // ensure calling all pending jobs.
        }

        if (lwe) {
            lwe->Destroy();
            lwe = nullptr;
        }

        if (window) {
            delete window;
            window = nullptr;
        }
        LWE::LWE::Finalize();
    }

    static Window* window;
    static LWE::WebContainer* lwe;
};

Window* WebContainerTest::window = nullptr;
LWE::WebContainer* WebContainerTest::lwe = nullptr;

TEST_F(WebContainerTest, LoadURL)
{
    bool loaded = false;
    lwe->RegisterOnPageLoadedHandler(
        [&loaded](LWE::WebContainer* wc, const std::string& string) {
            window->appLoop()->stop();
            loaded = true;
        });
    lwe->LoadURL("about:blank");
    window->appLoop()->start(1);
    EXPECT_TRUE(loaded);

    lwe->RegisterOnPageLoadedHandler(
        [](LWE::WebContainer*, const std::string&) {});
}

TEST_F(WebContainerTest, LoadData)
{
    bool loaded = false;
    lwe->RegisterOnPageLoadedHandler(
        [&loaded](LWE::WebContainer* wc, const std::string& string) {
            window->appLoop()->stop();
            loaded = true;
        });
    lwe->LoadData("<html><body>Hello World!</body></html>");
    window->appLoop()->start(1);
    EXPECT_TRUE(loaded);

    lwe->RegisterOnPageLoadedHandler(
        [](LWE::WebContainer*, const std::string&) {});
}

TEST_F(WebContainerTest, GetURL)
{
    std::string onloadUrl;
    lwe->RegisterOnPageLoadedHandler(
        [&onloadUrl](LWE::WebContainer* wc, const std::string& string) {
            window->appLoop()->stop();
            onloadUrl = string;
        });
    lwe->LoadURL("about:blank");
    window->appLoop()->start(1);
    std::string getUrl = lwe->GetURL();
    EXPECT_TRUE(getUrl == onloadUrl);

    lwe->RegisterOnPageLoadedHandler(
        [](LWE::WebContainer*, const std::string&) {});
}

TEST_F(WebContainerTest, ResizeAndWidthHeight)
{
    std::string onloadUrl;
    lwe->ResizeTo(640, 480);
    window->appLoop()->start(1);
    size_t width = lwe->Width();
    size_t height = lwe->Height();
    EXPECT_EQ(width, 640);
    EXPECT_EQ(height, 480);

    lwe->ResizeTo(800, 600);
    window->appLoop()->start(1);
    width = lwe->Width();
    height = lwe->Height();
    EXPECT_EQ(width, 800);
    EXPECT_EQ(height, 600);
}

TEST_F(WebContainerTest, ScrollTo)
{
    std::string onloadUrl;
    lwe->LoadData(
        "<html><head><style> body { overflow-x: scroll; overflow-y: scroll; "
        "width: 2000px; height: 2000px; } </style></head><body> "
        "</body></html>");
    window->appLoop()->start(1);
    lwe->ScrollTo(100, 100);
    int x = lwe->GetScrollX();
    int y = lwe->GetScrollY();
    EXPECT_EQ(x, 100);
    EXPECT_EQ(y, 100);
}

TEST_F(WebContainerTest, JavaScriptInterfaceAndEvaluateJavaScript)
{
    lwe->LoadURL("about:blank");
    lwe->AddJavaScriptInterface(
        "TEST", "echo", [](std::string param) -> std::string { return param; });
    window->appLoop()->start(1);
    std::string result = lwe->EvaluateJavaScript("TEST.echo('test')");
    EXPECT_TRUE(result == "test");

    lwe->RemoveJavascriptInterface("TEST", "echo");
    window->appLoop()->start(1);
    result = lwe->EvaluateJavaScript("TEST.echo('test')");
    EXPECT_TRUE(result != "test");
}

TEST_F(WebContainerTest, Reload)
{
    int cnt = 0;
    lwe->RegisterOnPageLoadedHandler(
        [&cnt](LWE::WebContainer* wc, const std::string& string) {
            window->appLoop()->stop();
            cnt++;
        });
    lwe->LoadURL("about:blank");
    window->appLoop()->start(1);
    lwe->Reload();
    window->appLoop()->start(1);
    EXPECT_EQ(cnt, 2);
    lwe->RegisterOnPageLoadedHandler(
        [](LWE::WebContainer*, const std::string&) {});
}

TEST_F(WebContainerTest, DevicePixelRatio)
{
    int cnt = 0;
    lwe->LoadURL("about:blank");
    EXPECT_EQ(lwe->GetDevicePixelRatio(), 1);
    lwe->SetDevicePixelRatio(2);
    EXPECT_EQ(lwe->GetDevicePixelRatio(), 2);
    lwe->SetDevicePixelRatio(1);
    EXPECT_EQ(lwe->GetDevicePixelRatio(), 1);
}

TEST_F(WebContainerTest, AddIdleCallback)
{
    int called = false;
    lwe->AddIdleCallback(
        [](void* data) {
            int* called = static_cast<int*>(data);
            *called = true;
            window->appLoop()->stop();
        },
        &called);
    lwe->LoadURL("about:blank");
    window->appLoop()->start(3);
    EXPECT_EQ(called, true);
    lwe->AddIdleCallback([](void* data) {}, nullptr);
}

TEST_F(WebContainerTest, PauseResume)
{
    std::string result = "";
    lwe->AddJavaScriptInterface("TEST", "setResult",
                                [&result](std::string param) -> std::string {
                                    result = param;
                                    return param;
                                });
    lwe->LoadData(
        "<html><head></head><body></"
        "body><script>document.addEventListener('visibilitychange',() => {  "
        "TEST.setResult(document.visibilityState);});</script></html>");
    window->appLoop()->start(1);
    lwe->Pause();
    window->appLoop()->start(1);
    EXPECT_EQ(result, "hidden");

    lwe->Resume();
    window->appLoop()->start(1);
    EXPECT_EQ(result, "visible");

    lwe->RemoveJavascriptInterface("TEST", "setResult");
}

class WebContainerLocaleTest : public ::testing::Test {
public:
    WebContainerLocaleTest() = default;

protected:
    void SetUp() override
    {
        LWE::LWE::Initialize("/tmp/starfish_storage/");
        m_window = Window::create();
        m_window->setInitHint(HINT_VISIBLE, 0);
        m_window->init("Starfish", 800, 600);

        LWE::WebContainer::WebContainerArguments args = getWebContainerArgs();
        // An embedder without a system language passes an empty locale; the
        // engine must still expose a well-formed navigator.language.
        args.locale = "";
        LWE::WebContainer::RendererGLConfiguration config =
            getRendererConfig(m_window);
        m_lwe = LWE::WebContainer::CreateGL(args, config);
    }

    void TearDown()
    {
        if (m_lwe) {
            m_lwe->Destroy();
            m_lwe = nullptr;
        }

        if (m_window) {
            delete m_window;
            m_window = nullptr;
        }
        LWE::LWE::Finalize();
    }

    Window* m_window = nullptr;
    LWE::WebContainer* m_lwe = nullptr;
};

TEST_F(WebContainerLocaleTest, EmptyLocaleFallsBackToDefaultLanguage)
{
    bool loaded = false;
    m_lwe->RegisterOnPageLoadedHandler(
        [this, &loaded](LWE::WebContainer*, const std::string&) {
            m_window->appLoop()->stop();
            loaded = true;
        });
    m_lwe->LoadURL("about:blank");
    m_window->appLoop()->start(1);
    EXPECT_TRUE(loaded);

    std::string language = m_lwe->EvaluateJavaScript("navigator.language");
    EXPECT_FALSE(language.empty());

    m_lwe->RegisterOnPageLoadedHandler(
        [](LWE::WebContainer*, const std::string&) {});
}

// Every document of an origin reaches one localStorage map (Storage
// "obtain a local storage bottle map"): a second container sees the first
// one's writes at once, and the file keeps the writes of both.
class LocalStorageSharingTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        mkdir(kStorage, 0700);
        std::remove((std::string(kStorage) + "localStorage.txt").c_str());
        m_page = std::string(kStorage) + "blank.html";
        std::ofstream(m_page) << "<!doctype html><title>blank</title>";
        start();
    }

    void TearDown() override
    {
        stop();
    }

    void start()
    {
        LWE::LWE::Initialize(kStorage);
        m_window = Window::create();
        m_window->setInitHint(HINT_VISIBLE, 0);
        m_window->init("Starfish", 800, 600);
    }

    void stop()
    {
        for (LWE::WebContainer* container : m_containers) {
            container->RegisterOnPageLoadedHandler(
                [](LWE::WebContainer*, const std::string&) {});
            container->Destroy();
        }
        m_containers.clear();
        delete m_window;
        m_window = nullptr;
        LWE::LWE::Finalize();
    }

    LWE::WebContainer* open()
    {
        LWE::WebContainer* container = LWE::WebContainer::CreateGL(
            getWebContainerArgs(), getRendererConfig(m_window));
        m_containers.push_back(container);
        bool loaded = false;
        container->RegisterOnPageLoadedHandler(
            [this, &loaded](LWE::WebContainer*, const std::string&) {
                loaded = true;
                m_window->appLoop()->stop();
            });
        container->LoadURL("file://" + m_page);
        m_window->appLoop()->start(5);
        EXPECT_TRUE(loaded);
        return container;
    }

    static constexpr const char* kStorage =
        "/tmp/starfish_storage_local_sharing/";
    std::string m_page;
    Window* m_window = nullptr;
    std::vector<LWE::WebContainer*> m_containers;
};

TEST_F(LocalStorageSharingTest, ContainersShareOneMapAndFile)
{
    LWE::WebContainer* first = open();
    LWE::WebContainer* second = open();
    ASSERT_TRUE(first && second);

    // The first container reads the map before the second one writes.
    EXPECT_EQ("null", first->EvaluateJavaScript(
                          "JSON.stringify(localStorage.getItem('x'))"));
    second->EvaluateJavaScript("localStorage.setItem('x', '1')");
    EXPECT_EQ("1", first->EvaluateJavaScript("localStorage.getItem('x')"));
    first->EvaluateJavaScript("localStorage.setItem('y', '2')");

    stop();
    start();
    LWE::WebContainer* later = open();
    ASSERT_TRUE(later);
    EXPECT_EQ("1", later->EvaluateJavaScript("localStorage.getItem('x')"));
    EXPECT_EQ("2", later->EvaluateJavaScript("localStorage.getItem('y')"));
}

// A page asks the embedder for new windows and closes the ones it opened.
// https://html.spec.whatwg.org/multipage/nav-history-apis.html#window-open-steps
// Serves the files of a directory over HTTP on the loopback interface. Pages
// loaded from it share an origin, which file: pages never do: each has an
// opaque origin of its own.
class FileServer {
public:
    explicit FileServer(const std::string& root)
        : m_root(root)
    {
        m_socket = socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in address = {};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        socklen_t length = sizeof(address);
        if (bind(m_socket, reinterpret_cast<sockaddr*>(&address), length) ||
            listen(m_socket, 16) ||
            getsockname(m_socket, reinterpret_cast<sockaddr*>(&address),
                        &length)) {
            return;
        }
        m_port = ntohs(address.sin_port);
        m_thread = std::thread([this] { serve(); });
    }

    ~FileServer()
    {
        // Wakes the accept() of serve() with an error.
        shutdown(m_socket, SHUT_RDWR);
        if (m_thread.joinable()) {
            m_thread.join();
        }
        close(m_socket);
    }

    int port() const
    {
        return m_port;
    }

private:
    void serve()
    {
        for (;;) {
            int client = accept(m_socket, nullptr, nullptr);
            if (client < 0) {
                return;
            }
            char buffer[4096];
            ssize_t length = recv(client, buffer, sizeof(buffer), 0);
            // "GET /<path>[?<query>] HTTP/1.1"
            std::string request(buffer, length > 0 ? length : 0);
            size_t start = request.find(' ');
            size_t end = request.find_first_of(" ?", start + 1);
            std::string path =
                start != std::string::npos && end != std::string::npos
                    ? request.substr(start + 1, end - start - 1)
                    : "/";
            std::ifstream file(m_root + path);
            std::string body((std::istreambuf_iterator<char>(file)),
                             std::istreambuf_iterator<char>());
            std::string response =
                std::string("HTTP/1.1 ") + (file ? "200 OK" : "404 Not Found") +
                "\r\nContent-Type: text/html\r\nCache-Control: no-store"
                "\r\nContent-Length: " +
                std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" +
                body;
            send(client, response.data(), response.size(), MSG_NOSIGNAL);
            close(client);
        }
    }

    std::string m_root;
    int m_socket = -1;
    int m_port = 0;
    std::thread m_thread;
};

class WindowOpenTest : public ::testing::Test {
protected:
    struct Request {
        std::string url;
        std::string name;
        bool popup = false;
        bool noopener = false;
        int left = -1;
        int top = -1;
        int width = -1;
        int height = -1;
    };

    void SetUp() override
    {
        mkdir(kDirectory, 0700);
        LWE::LWE::Initialize(kDirectory);
        m_window = Window::create();
        m_window->setInitHint(HINT_VISIBLE, 0);
        m_window->init("Starfish", 800, 600);
        m_opener = create();
        m_server.reset(new FileServer(kDirectory));
        ASSERT_NE(0, m_server->port());
    }

    void TearDown() override
    {
        for (LWE::WebContainer* container : m_containers) {
            container->Destroy();
        }
        m_containers.clear();
        delete m_window;
        m_window = nullptr;
        LWE::LWE::Finalize();
        m_server.reset();
    }

    LWE::WebContainer* create()
    {
        LWE::WebContainer* container = LWE::WebContainer::CreateGL(
            getWebContainerArgs(), getRendererConfig(m_window));
        m_containers.push_back(container);
        return container;
    }

    void destroy(LWE::WebContainer* container)
    {
        m_containers.erase(
            std::find(m_containers.begin(), m_containers.end(), container));
        container->Destroy();
    }

    // Containers made by the handler, in order, with what each was asked.
    void createOnRequest(LWE::WebContainer* opener, bool refuse = false)
    {
        opener->RegisterOnCreateWindowHandler(
            [this, refuse](
                LWE::WebContainer* from,
                const LWE::WindowOpenRequest& request) -> LWE::WebContainer* {
                Request r;
                r.url = request.GetURL();
                r.name = request.GetTargetName();
                r.popup = request.IsPopup();
                r.noopener = request.IsNoOpener();
                request.GetLeft(r.left);
                request.GetTop(r.top);
                request.GetWidth(r.width);
                request.GetHeight(r.height);
                m_requests.push_back(r);
                if (refuse) {
                    return nullptr;
                }
                LWE::WebContainer* created = create();
                m_created.push_back(created);
                return created;
            });
    }

    void closeOnRequest(LWE::WebContainer* container)
    {
        container->RegisterOnCloseWindowHandler(
            [this](LWE::WebContainer* container) { destroy(container); });
    }

    void write(const std::string& path, const std::string& html)
    {
        std::ofstream(std::string(kDirectory) + path) << html;
    }

    void load(LWE::WebContainer* container, const std::string& path,
              const std::string& html)
    {
        std::ofstream(std::string(kDirectory) + path) << html;
        container->LoadURL(std::string("file://") + kDirectory + path);
        spin();
    }

    // `path` of the file server, under one origin or, with `host` set to
    // "localhost", another.
    std::string http(const std::string& path,
                     const std::string& host = "127.0.0.1")
    {
        return "http://" + host + ":" + std::to_string(m_server->port()) + "/" +
               path;
    }

    void serve(LWE::WebContainer* container, const std::string& path,
               const std::string& html)
    {
        write(path, html);
        container->LoadURL(http(path));
        spin();
    }

    void spin(int seconds = 1)
    {
        m_window->appLoop()->start(seconds);
    }

    // Runs the loop until `condition` evaluates to true in `container`.
    bool spinUntil(LWE::WebContainer* container, const std::string& condition)
    {
        for (int i = 0; i < 250; i++) {
            if (container->EvaluateJavaScript("String(!!(" + condition +
                                              "))") == "true") {
                return true;
            }
            m_window->appLoop()->start(0.02);
        }
        return false;
    }

    static constexpr const char* kDirectory = "/tmp/starfish_window_open/";
    Window* m_window = nullptr;
    LWE::WebContainer* m_opener = nullptr;
    std::vector<LWE::WebContainer*> m_containers;
    std::vector<LWE::WebContainer*> m_created;
    std::vector<Request> m_requests;
    std::unique_ptr<FileServer> m_server;
};

TEST_F(WindowOpenTest, OpenWithoutHandlerReturnsNullAndOpensNothing)
{
    load(m_opener, "opener.html", "<p>opener</p>");
    EXPECT_EQ("null", m_opener->EvaluateJavaScript(
                          "String(window.open('child.html', 'c'))"));
    spin();
    EXPECT_EQ(1u, m_containers.size());
    EXPECT_EQ("file:///tmp/starfish_window_open/opener.html",
              m_opener->GetURL());
}

TEST_F(WindowOpenTest, HandlerGetsTheRequestAndEngineLoadsTheURL)
{
    createOnRequest(m_opener);
    std::ofstream(std::string(kDirectory) + "child.html")
        << "<script>window.loaded = 'child:' + window.name;</script>";
    load(m_opener, "opener.html", "<p>opener</p>");
    EXPECT_EQ("[object Window]",
              m_opener->EvaluateJavaScript(
                  "String(window.open('child.html', 'c1', "
                  "'popup,left=10,top=20,width=300,height=200'))"));
    ASSERT_EQ(1u, m_requests.size());
    EXPECT_EQ("file:///tmp/starfish_window_open/child.html", m_requests[0].url);
    EXPECT_EQ("c1", m_requests[0].name);
    EXPECT_TRUE(m_requests[0].popup);
    EXPECT_FALSE(m_requests[0].noopener);
    EXPECT_EQ(10, m_requests[0].left);
    EXPECT_EQ(20, m_requests[0].top);
    EXPECT_EQ(300, m_requests[0].width);
    EXPECT_EQ(200, m_requests[0].height);
    spin();
    ASSERT_EQ(1u, m_created.size());
    EXPECT_EQ("child:c1", m_created[0]->EvaluateJavaScript("window.loaded"));
}

TEST_F(WindowOpenTest, FeaturesAndDefaults)
{
    createOnRequest(m_opener);
    load(m_opener, "opener.html", "<p>opener</p>");
    m_opener->EvaluateJavaScript("window.open()");
    m_opener->EvaluateJavaScript("window.open('', '', 'noopener')");
    m_opener->EvaluateJavaScript(
        "window.open('', '', 'location=yes,toolbar=yes,menubar=yes,"
        "scrollbars=yes,status=yes')");
    m_opener->EvaluateJavaScript("window.open('', '', 'width=abc')");
    ASSERT_EQ(4u, m_requests.size());
    EXPECT_EQ("about:blank", m_requests[0].url);
    EXPECT_EQ("_blank", m_requests[0].name);
    EXPECT_FALSE(m_requests[0].popup);
    EXPECT_TRUE(m_requests[1].noopener);
    // Any feature other than the tab-like ones asks for a popup.
    EXPECT_TRUE(m_requests[1].popup);
    EXPECT_FALSE(m_requests[2].popup);
    EXPECT_EQ(-1, m_requests[3].width);
}

TEST_F(WindowOpenTest, RefusedOpenReturnsNull)
{
    createOnRequest(m_opener, true);
    load(m_opener, "opener.html", "<p>opener</p>");
    EXPECT_EQ("null", m_opener->EvaluateJavaScript(
                          "String(window.open('child.html'))"));
    EXPECT_EQ(1u, m_requests.size());
    spin();
    EXPECT_EQ(1u, m_containers.size());
}

TEST_F(WindowOpenTest, InvalidURLThrowsBeforeAskingForAWindow)
{
    createOnRequest(m_opener);
    load(m_opener, "opener.html", "<p>opener</p>");
    EXPECT_EQ(
        "SyntaxError",
        m_opener->EvaluateJavaScript(
            "try { window.open('http://a:99999') } catch (e) { e.name }"));
    EXPECT_EQ(0u, m_requests.size());
}

TEST_F(WindowOpenTest, BlankTargetLinkOpensAWindowWithoutOpener)
{
    createOnRequest(m_opener);
    std::ofstream(std::string(kDirectory) + "child.html") << "<p>child</p>";
    load(m_opener, "opener.html",
         "<a target=_blank href=child.html>c</a>"
         "<a target=_blank rel=opener href=child.html>o</a>");
    m_opener->EvaluateJavaScript("document.querySelectorAll('a')[0].click()");
    m_opener->EvaluateJavaScript("document.querySelectorAll('a')[1].click()");
    ASSERT_EQ(2u, m_requests.size());
    EXPECT_EQ("file:///tmp/starfish_window_open/child.html", m_requests[0].url);
    EXPECT_TRUE(m_requests[0].noopener);
    EXPECT_FALSE(m_requests[1].noopener);
    spin();
    EXPECT_EQ("file:///tmp/starfish_window_open/opener.html",
              m_opener->GetURL());
    ASSERT_EQ(2u, m_created.size());
    EXPECT_EQ("file:///tmp/starfish_window_open/child.html",
              m_created[0]->GetURL());
    EXPECT_EQ("null",
              m_created[0]->EvaluateJavaScript("String(window.opener)"));
    EXPECT_EQ("true", m_created[1]->EvaluateJavaScript(
                          "String(window.opener !== null)"));
}

TEST_F(WindowOpenTest, BlankTargetLinkWithoutHandlerStaysInPlace)
{
    std::ofstream(std::string(kDirectory) + "child.html") << "<p>child</p>";
    load(m_opener, "opener.html", "<a target=_blank href=child.html>c</a>");
    m_opener->EvaluateJavaScript("document.querySelectorAll('a')[0].click()");
    spin();
    EXPECT_EQ("file:///tmp/starfish_window_open/child.html",
              m_opener->GetURL());
}

TEST_F(WindowOpenTest, NamedWindowIsReused)
{
    createOnRequest(m_opener);
    std::ofstream(std::string(kDirectory) + "one.html") << "<p>one</p>";
    std::ofstream(std::string(kDirectory) + "two.html") << "<p>two</p>";
    load(m_opener, "opener.html", "<a target=named href=two.html>two</a>");
    m_opener->EvaluateJavaScript("window.open('one.html', 'named')");
    spin();
    ASSERT_EQ(1u, m_created.size());
    EXPECT_EQ("file:///tmp/starfish_window_open/one.html",
              m_created[0]->GetURL());
    m_opener->EvaluateJavaScript("document.querySelectorAll('a')[0].click()");
    spin();
    EXPECT_EQ(1u, m_requests.size());
    EXPECT_EQ("file:///tmp/starfish_window_open/two.html",
              m_created[0]->GetURL());
    EXPECT_EQ("named", m_created[0]->EvaluateJavaScript("window.name"));
}

TEST_F(WindowOpenTest, ScriptClosesTheWindowItOpened)
{
    createOnRequest(m_opener);
    load(m_opener, "opener.html", "<p>opener</p>");
    m_opener->EvaluateJavaScript("window.open('about:blank')");
    spin();
    ASSERT_EQ(1u, m_created.size());
    LWE::WebContainer* child = m_created[0];
    int closed = 0;
    child->RegisterOnCloseWindowHandler(
        [this, &closed](LWE::WebContainer* container) {
            closed++;
            destroy(container);
        });
    spin();
    EXPECT_EQ("false", child->EvaluateJavaScript("String(window.closed)"));
    EXPECT_EQ("true",
              child->EvaluateJavaScript("window.close(); window.close(); "
                                        "String(window.closed)"));
    EXPECT_EQ(0, closed);
    spin();
    EXPECT_EQ(1, closed);
    EXPECT_EQ(1u, m_containers.size());
}

TEST_F(WindowOpenTest, WindowIsClosedAsSoonAsCloseIsCalled)
{
    // The embedder registers the close handler as it creates the window,
    // which takes effect only once the loop runs.
    m_opener->RegisterOnCreateWindowHandler(
        [this](LWE::WebContainer*,
               const LWE::WindowOpenRequest&) -> LWE::WebContainer* {
            LWE::WebContainer* created = create();
            m_created.push_back(created);
            closeOnRequest(created);
            return created;
        });
    write("child.html", "<p>child</p>");
    serve(m_opener, "opener.html", "<p>opener</p>");
    EXPECT_EQ("true true",
              m_opener->EvaluateJavaScript(
                  "var w = window.open('child.html', 'c'); w.close();"
                  "w.closed + ' ' + (window.open('', 'c') !== w)"));
    spin();
    // The second open() found no window named "c" and made one.
    EXPECT_EQ(2u, m_created.size());
    EXPECT_EQ(2u, m_containers.size());
}

TEST_F(WindowOpenTest, CloseHandlerOutlivesTheViewItDestroys)
{
    // The embedder destroys the view from its close handler and goes on
    // using what the handler holds.
    int closed = 0;
    m_opener->RegisterOnCreateWindowHandler(
        [this, &closed](LWE::WebContainer*,
                        const LWE::WindowOpenRequest&) -> LWE::WebContainer* {
            LWE::WebContainer* created = create();
            m_created.push_back(created);
            created->RegisterOnCloseWindowHandler(
                [&closed, this](LWE::WebContainer* container) {
                    destroy(container);
                    closed++;
                });
            return created;
        });
    write("child.html", "<p>child</p>");
    serve(m_opener, "opener.html", "<p>opener</p>");
    m_opener->EvaluateJavaScript("window.w = window.open('child.html')");
    spin();
    m_opener->EvaluateJavaScript("w.close()");
    spin();
    EXPECT_EQ(1, closed);
    EXPECT_EQ(1u, m_containers.size());
}

TEST_F(WindowOpenTest, ClosingAWindowKeepsTheOpenersSymbols)
{
    createOnRequest(m_opener);
    write("child.html", "<p>child</p>");
    serve(m_opener, "opener.html", "<p>opener</p>");
    m_opener->EvaluateJavaScript(
        "window.s = Symbol.for('key'); window.w = window.open('child.html')");
    spin();
    ASSERT_EQ(1u, m_created.size());
    closeOnRequest(m_created[0]);
    spin();
    m_opener->EvaluateJavaScript("w.close()");
    spin();
    EXPECT_EQ(1u, m_containers.size());
    EXPECT_EQ("true",
              m_opener->EvaluateJavaScript("String(Symbol.for('key') === s)"));
}

TEST_F(WindowOpenTest, ClosedWindowsTheOpenerDroppedAreCollected)
{
    m_opener->RegisterOnCreateWindowHandler(
        [this](LWE::WebContainer*,
               const LWE::WindowOpenRequest&) -> LWE::WebContainer* {
            LWE::WebContainer* created = create();
            closeOnRequest(created);
            return created;
        });
    write("child.html",
          "<body><script>for (let i = 0; i < 50; i++) "
          "document.body.appendChild(document.createElement('div'));"
          "</script></body>");
    serve(m_opener, "opener.html", "<p>opener</p>");
    // The page keeps the first window it closes, and only that one.
    const char* openChild = "window.w = window.open('child.html'); undefined";
    const char* loaded =
        "w.document.body && "
        "w.document.body.childElementCount > 50";
    m_opener->EvaluateJavaScript(openChild);
    ASSERT_TRUE(spinUntil(m_opener, loaded));
    m_opener->EvaluateJavaScript("window.first = w; w.close(); w = null");
    spin();
    m_opener->EvaluateJavaScript("window.weak = []");
    for (int i = 0; i < 10; i++) {
        SCOPED_TRACE(i);
        m_opener->EvaluateJavaScript(openChild);
        ASSERT_TRUE(spinUntil(m_opener, loaded));
        m_opener->EvaluateJavaScript(
            "weak.push(new WeakRef(w.document)); w.close(); w = null");
        for (int t = 0; t < 50 && m_containers.size() > 1; t++) {
            m_window->appLoop()->start(0.02);
        }
    }
    EXPECT_EQ(1u, m_containers.size());
    spin();

    // Allocating drives the collector.
    m_opener->EvaluateJavaScript(
        "for (let i = 0; i < 100; i++) new Array(100000).fill(i); undefined");
    spin();
    // The indices of the windows still alive.
    EXPECT_EQ("", m_opener->EvaluateJavaScript(
                      "weak.flatMap((r, i) => r.deref() ? [i] : []).join()"));
    EXPECT_EQ("true", m_opener->EvaluateJavaScript("String(first.closed)"));
}

// What the embedder exposes to a page outlives the view that exposed it:
// script that keeps the closed window keeps the exposed function too.
TEST_F(WindowOpenTest, ClosedWindowsWithEmbedderObjectsAreCollected)
{
    m_opener->RegisterOnCreateWindowHandler(
        [this](LWE::WebContainer*,
               const LWE::WindowOpenRequest&) -> LWE::WebContainer* {
            LWE::WebContainer* created = create();
            created->AddJavaScriptInterface(
                "embedder", "echo",
                [](const std::string& value) { return value; });
            closeOnRequest(created);
            return created;
        });
    write("child.html",
          "<body><script>for (let i = 0; i < 50; i++) "
          "document.body.appendChild(document.createElement('div'));"
          "</script></body>");
    serve(m_opener, "opener.html", "<p>opener</p>");
    const char* openChild = "window.w = window.open('child.html'); undefined";
    const char* loaded =
        "w.document.body && "
        "w.document.body.childElementCount > 50 && "
        "w.embedder";
    m_opener->EvaluateJavaScript(openChild);
    ASSERT_TRUE(spinUntil(m_opener, loaded));
    m_opener->EvaluateJavaScript("window.first = w; w.close(); w = null");
    spin();
    m_opener->EvaluateJavaScript("window.weak = []");
    for (int i = 0; i < 10; i++) {
        SCOPED_TRACE(i);
        m_opener->EvaluateJavaScript(openChild);
        ASSERT_TRUE(spinUntil(m_opener, loaded));
        m_opener->EvaluateJavaScript(
            "weak.push(new WeakRef(w.document)); w.close(); w = null");
        for (int t = 0; t < 50 && m_containers.size() > 1; t++) {
            m_window->appLoop()->start(0.02);
        }
    }
    EXPECT_EQ(1u, m_containers.size());
    spin();

    m_opener->EvaluateJavaScript(
        "for (let i = 0; i < 100; i++) new Array(100000).fill(i); undefined");
    spin();
    EXPECT_EQ("", m_opener->EvaluateJavaScript(
                      "weak.flatMap((r, i) => r.deref() ? [i] : []).join()"));
    EXPECT_EQ("function",
              m_opener->EvaluateJavaScript("typeof first.embedder.echo"));
}

TEST_F(WindowOpenTest, ClosedWindowCannotCallTheEmbedder)
{
    int calls = 0;
    m_opener->RegisterOnCreateWindowHandler(
        [this, &calls](LWE::WebContainer*,
                       const LWE::WindowOpenRequest&) -> LWE::WebContainer* {
            LWE::WebContainer* created = create();
            created->AddJavaScriptInterface("embedder", "echo",
                                            [&calls](const std::string& value) {
                                                calls++;
                                                return value;
                                            });
            closeOnRequest(created);
            return created;
        });
    write("child.html",
          "<script>window.callEmbedder = () => "
          "embedder.echo('own');</script>");
    serve(m_opener, "opener.html", "<p>opener</p>");
    m_opener->EvaluateJavaScript("window.w = window.open('child.html')");
    ASSERT_TRUE(spinUntil(m_opener, "w.callEmbedder"));
    EXPECT_EQ("open", m_opener->EvaluateJavaScript("w.embedder.echo('open')"));
    EXPECT_EQ(1, calls);

    m_opener->EvaluateJavaScript(
        "window.echo = w.embedder.echo; window.call = w.callEmbedder;"
        "w.close()");
    spin();
    ASSERT_EQ(1u, m_containers.size());
    EXPECT_EQ("undefined", m_opener->EvaluateJavaScript(
                               "String(w.embedder.echo('closed'))"));
    EXPECT_EQ("undefined",
              m_opener->EvaluateJavaScript("String(echo('closed'))"));
    EXPECT_EQ("undefined", m_opener->EvaluateJavaScript("String(call())"));
    EXPECT_EQ(1, calls);
}

TEST_F(WindowOpenTest, OpenerLeftAloneGetsAnEnginePerDocument)
{
    // Each document registers symbols no other one uses. An engine that
    // outlives its documents keeps all of them.
    auto residentKB = [] {
        std::ifstream status("/proc/self/status");
        std::string line;
        while (std::getline(status, line)) {
            if (line.rfind("VmRSS:", 0) == 0) {
                return std::stol(line.substr(6));
            }
        }
        return 0L;
    };
    createOnRequest(m_opener);
    write("child.html", "<p>child</p>");
    write("keys.html",
          "<script>const p = location.search + 'x'.repeat(4000);"
          "for (let i = 0; i < 500; i++) Symbol.for(i + p);"
          "window.done = true;</script>");
    serve(m_opener, "opener.html", "<p>opener</p>");
    m_opener->EvaluateJavaScript("window.w = window.open('child.html')");
    spin();
    ASSERT_EQ(1u, m_created.size());
    closeOnRequest(m_created[0]);
    spin();
    m_opener->EvaluateJavaScript("w.close()");
    spin();
    ASSERT_EQ(1u, m_containers.size());

    long before = 0;
    for (int i = 0; i < 16; i++) {
        SCOPED_TRACE(i);
        std::string query = "?" + std::to_string(i);
        m_opener->LoadURL(http("keys.html" + query));
        ASSERT_TRUE(spinUntil(m_opener, "location.search == '" + query + "' && window.done"));
        if (!i) {
            before = residentKB();
        }
    }
    EXPECT_LT(residentKB() - before, 20 * 1024);
}

TEST_F(WindowOpenTest, ScriptCannotCloseAWindowWithHistory)
{
    int closed = 0;
    m_opener->RegisterOnCloseWindowHandler(
        [&closed](LWE::WebContainer*) { closed++; });
    load(m_opener, "one.html", "<p>one</p>");
    load(m_opener, "two.html", "<p>two</p>");
    EXPECT_EQ("false", m_opener->EvaluateJavaScript(
                           "window.close(); String(window.closed)"));
    spin();
    EXPECT_EQ(0, closed);
}

TEST_F(WindowOpenTest, OpenReturnsTheWindowAndItsOpener)
{
    createOnRequest(m_opener);
    write("child.html",
          "<script>window.loaded = 'child:' + window.name;"
          "</script>");
    serve(m_opener, "opener.html", "<title>opener</title>");
    // At once the window shows its initial about:blank document, which has
    // the opener's origin.
    EXPECT_EQ("about:blank true true",
              m_opener->EvaluateJavaScript(
                  "window.w = window.open('child.html', 'c');"
                  "w.document.URL + ' ' + (w.opener === window) + ' ' +"
                  "(w.document.body !== undefined)"));
    spin();
    ASSERT_EQ(1u, m_created.size());
    LWE::WebContainer* child = m_created[0];
    EXPECT_EQ(http("child.html"), child->GetURL());
    // The same WindowProxy now shows the loaded document.
    EXPECT_EQ("child:c true true",
              m_opener->EvaluateJavaScript(
                  "w.loaded + ' ' + (w.opener === window) + ' ' +"
                  "(window.open('', 'c') === w)"));
    EXPECT_EQ("opener",
              child->EvaluateJavaScript("window.opener.document.title"));
    // Objects pass between the windows as they are.
    EXPECT_EQ("true",
              child->EvaluateJavaScript("var o = {}; window.opener.shared = o; "
                                        "String(window.opener.shared === o)"));
    // And keep working after the window that made them navigates.
    write("next.html", "<script>window.loaded = 'next';</script>");
    m_opener->EvaluateJavaScript(
        "window.kept = w.Object; "
        "w.location.href = 'next.html'");
    spin();
    EXPECT_EQ(http("next.html"), child->GetURL());
    EXPECT_EQ("next true object",
              m_opener->EvaluateJavaScript(
                  "w.loaded + ' ' + (w.opener === window) + ' ' +"
                  "typeof new kept()"));
    EXPECT_EQ("null", child->EvaluateJavaScript(
                          "window.opener = null; String(window.opener)"));
}

TEST_F(WindowOpenTest, OpenWithoutURLKeepsTheInitialDocument)
{
    createOnRequest(m_opener);
    serve(m_opener, "opener.html", "<title>opener</title>");
    // With no URL the window stays on its initial about:blank document, so
    // what the opener writes there is kept and stays reachable.
    // https://html.spec.whatwg.org/multipage/nav-history-apis.html#window-open-steps
    EXPECT_EQ("about:blank", m_opener->EvaluateJavaScript(
                                 "window.w = window.open();"
                                 "w.marker = 'kept';"
                                 "w.document.body.textContent = 'written';"
                                 "w.document.URL"));
    spin();
    ASSERT_EQ(1u, m_created.size());
    EXPECT_EQ("about:blank", m_created[0]->GetURL());
    EXPECT_EQ("kept written true",
              m_opener->EvaluateJavaScript(
                  "w.marker + ' ' + w.document.body.textContent + ' ' +"
                  "(w.opener === window)"));
}

TEST_F(WindowOpenTest, NoopenerOpensAnUnrelatedWindow)
{
    createOnRequest(m_opener);
    write("child.html", "<p>child</p>");
    serve(m_opener, "opener.html", "<p>opener</p>");
    EXPECT_EQ("null",
              m_opener->EvaluateJavaScript(
                  "String(window.open('child.html', 'c', 'noopener'))"));
    spin();
    ASSERT_EQ(1u, m_created.size());
    EXPECT_EQ("null",
              m_created[0]->EvaluateJavaScript("String(window.opener)"));
    // It runs in an engine of its own: the opener cannot get it by name
    // either, though it can still navigate it.
    EXPECT_EQ("null",
              m_opener->EvaluateJavaScript("String(window.open('', 'c'))"));
}

TEST_F(WindowOpenTest, WindowsPostMessagesToEachOther)
{
    createOnRequest(m_opener);
    write("child.html",
          "<script>window.opener.postMessage('ready', '*');"
          "onmessage = (e) => { window.got = e.data; };</script>");
    serve(m_opener, "opener.html",
          "<script>window.got = [];"
          "onmessage = (e) => { got.push(e.data + ':' + (e.source === w)); "
          "e.source.postMessage('back', '*'); };</script>");
    m_opener->EvaluateJavaScript("window.w = window.open('child.html')");
    spin();
    ASSERT_EQ(1u, m_created.size());
    EXPECT_EQ("ready:true", m_opener->EvaluateJavaScript("got.join()"));
    EXPECT_EQ("back", m_created[0]->EvaluateJavaScript("window.got"));
}

TEST_F(WindowOpenTest, CrossOriginWindowIsOnlyPartlyReachable)
{
    createOnRequest(m_opener);
    write("other.html", "<p>other</p>");
    write("back.html", "<p>back</p>");
    serve(m_opener, "opener.html", "<p>opener</p>");
    m_opener->EvaluateJavaScript("window.w = window.open('" +
                                 http("other.html", "localhost") + "')");
    spin();
    ASSERT_EQ(1u, m_created.size());
    EXPECT_EQ("SecurityError false",
              m_opener->EvaluateJavaScript(
                  "var r; try { w.document; r = 'none' } catch (e) "
                  "{ r = e.name } r + ' ' + w.closed"));
    EXPECT_EQ("SecurityError", m_created[0]->EvaluateJavaScript(
                                   "var r; try { opener.document; r = 'none' } "
                                   "catch (e) { r = e.name } r"));
    // A cross-origin window can still be navigated, here back to the
    // opener's origin.
    m_opener->EvaluateJavaScript("w.location.href = '" + http("back.html") +
                                 "'");
    spin();
    EXPECT_EQ(http("back.html"), m_created[0]->GetURL());
    EXPECT_EQ("back", m_opener->EvaluateJavaScript(
                          "w.document.querySelector('p').textContent"));
}

TEST_F(WindowOpenTest, ClosedWindowStaysSafeToTouch)
{
    createOnRequest(m_opener);
    write("child.html", "<p>child</p>");
    serve(m_opener, "opener.html", "<p>opener</p>");
    m_opener->EvaluateJavaScript("window.w = window.open('child.html')");
    spin();
    ASSERT_EQ(1u, m_created.size());
    closeOnRequest(m_created[0]);
    spin();
    m_opener->EvaluateJavaScript(
        "window.d = w.document; window.f = w.Object;"
        "window.g = w.setTimeout; w.close()");
    EXPECT_EQ("true", m_opener->EvaluateJavaScript("String(w.closed)"));
    spin();
    EXPECT_EQ(1u, m_containers.size());
    // What the opener still holds of the closed window must not crash.
    EXPECT_EQ("true", m_opener->EvaluateJavaScript("String(w.closed)"));
    m_opener->EvaluateJavaScript(
        "try { w.document.body.appendChild(w.document.createElement('p')); }"
        "catch (e) {}"
        "try { w.location.href; } catch (e) {}"
        "try { w.location.href = 'child.html'; } catch (e) {}"
        "try { w.postMessage('x', '*'); } catch (e) {}"
        "try { w.close(); } catch (e) {}"
        "try { w.open('child.html'); } catch (e) {}"
        "try { d.body.innerHTML = '<p>x</p>'; d.body.offsetWidth; }"
        "catch (e) {}"
        "try { new f(); } catch (e) {}"
        "try { g.call(w, () => {}, 0); } catch (e) {}");
    spin();
    EXPECT_EQ("alive", m_opener->EvaluateJavaScript("'alive'"));
    EXPECT_EQ(1u, m_containers.size());
}

TEST_F(WindowOpenTest, OpenerGoneLeavesTheWindowWithoutOpener)
{
    createOnRequest(m_opener);
    write("child.html", "<p>child</p>");
    serve(m_opener, "opener.html", "<p>opener</p>");
    m_opener->EvaluateJavaScript("window.open('child.html')");
    spin();
    ASSERT_EQ(1u, m_created.size());
    LWE::WebContainer* child = m_created[0];
    child->EvaluateJavaScript("window.o = window.opener");
    destroy(m_opener);
    m_opener = nullptr;
    spin();
    EXPECT_EQ("null", child->EvaluateJavaScript("String(window.opener)"));
    EXPECT_EQ("true", child->EvaluateJavaScript("String(o.closed)"));
    child->EvaluateJavaScript(
        "try { o.document.title = 'x'; } catch (e) {}"
        "try { o.postMessage('x', '*'); } catch (e) {}");
    // The window keeps working, through navigations too.
    write("next.html", "<script>window.v = 6 * 7;</script>");
    child->EvaluateJavaScript("location.href = 'next.html'");
    spin();
    EXPECT_EQ("42", child->EvaluateJavaScript("String(window.v)"));
}

TEST_F(WindowOpenTest, ClosedWindowsDocumentKeepsWorking)
{
    createOnRequest(m_opener);
    write("child.html", "<p id=p>child</p>");
    serve(m_opener, "opener.html", "<p>opener</p>");
    m_opener->EvaluateJavaScript("window.w = window.open('child.html')");
    ASSERT_TRUE(spinUntil(m_opener, "w.document.getElementById('p')"));
    closeOnRequest(m_created[0]);
    spin();
    m_opener->EvaluateJavaScript("window.d = w.document; w.close()");
    spin();
    ASSERT_EQ(1u, m_containers.size());
    // A discarded document stays a document: it builds, styles and lays
    // out, as one a navigation left behind does.
    // https://html.spec.whatwg.org/multipage/document-lifecycle.html#destroy-a-document
    EXPECT_EQ("ok 30px",
              m_opener->EvaluateJavaScript(
                  "const p = d.getElementById('p');"
                  "p.appendChild(d.createElement('b')).textContent = 'x';"
                  "p.style.fontSize = '30px';"
                  "'ok ' + d.defaultView.getComputedStyle(p).fontSize"));
    EXPECT_EQ("true", m_opener->EvaluateJavaScript(
                          "const c = d.createElement('canvas');"
                          "d.body.appendChild(c);"
                          "const g = c.getContext('2d'); g.font = '20px serif';"
                          "g.fillText('x', 1, 20);"
                          "String(g.measureText('x').width > 0 && "
                          "d.body.offsetWidth >= 0)"));
}

TEST_F(WindowOpenTest, EveryWindowGoesWhileTheirObjectsAreHeld)
{
    createOnRequest(m_opener);
    write("child.html", "<p id=p>child</p>");
    serve(m_opener, "opener.html", "<p>opener</p>");
    m_opener->EvaluateJavaScript("window.w = window.open('child.html')");
    ASSERT_TRUE(spinUntil(m_opener, "w.document.getElementById('p')"));
    LWE::WebContainer* child = m_created[0];
    child->EvaluateJavaScript("window.o = opener.document.body");
    m_opener->EvaluateJavaScript("window.c = w.document.body");
    destroy(child);
    spin();
    m_opener->EvaluateJavaScript("c.textContent = 'x'");
    destroy(m_opener);
    m_opener = nullptr;
    spin();
    // A view of its own engine still runs after both went.
    LWE::WebContainer* other = create();
    other->LoadData(
        "<script>for (let i = 0; i < 50; i++) "
        "new Array(100000).fill(i); window.ok = 1;</script>");
    spin();
    EXPECT_EQ("1", other->EvaluateJavaScript("String(window.ok)"));
}

TEST_F(WindowOpenTest, ClosedWindowCannotNavigateItsOpener)
{
    createOnRequest(m_opener);
    write("child.html",
          "<p>child</p><form action='next.html'></form>"
          "<a href='next.html'>a</a>");
    write("next.html", "<p>next</p>");
    serve(m_opener, "opener.html", "<p>opener</p>");
    m_opener->EvaluateJavaScript("window.w = window.open('child.html')");
    ASSERT_TRUE(spinUntil(m_opener, "w.document.forms[0]"));
    closeOnRequest(m_created[0]);
    spin();
    m_opener->EvaluateJavaScript(
        "window.d = w.document; window.l = w.location; w.close()");
    spin();
    ASSERT_EQ(1u, m_containers.size());
    // A closed window has no navigable left; nothing it still holds may
    // navigate the window that held it.
    // https://html.spec.whatwg.org/multipage/nav-history-apis.html#dom-location-href
    m_opener->EvaluateJavaScript(
        "window.mark = 1; l.reload(); l.href = 'next.html';"
        "l.replace('next.html'); d.forms[0].submit(); d.links[0].click();"
        "d.links[0].target = '_blank'; d.links[0].click()");
    spin();
    EXPECT_EQ(http("opener.html"), m_opener->GetURL());
    EXPECT_EQ("1", m_opener->EvaluateJavaScript("String(window.mark)"));
    EXPECT_EQ(1u, m_created.size());
}

} // namespace StarfishShell
