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

#ifndef __StarfishNewWindow__
#define __StarfishNewWindow__

#include "core/page/WindowFeatures.h"

namespace Starfish {

class ReferrerURL;
class Renderer;
class ResourceURL;
class Starfish;
class WebView;
class Window;
struct ScreenInfo;
enum class StarfishRendererType;

// What a script asked for when the rules for choosing a navigable ended in a
// new top-level window.
struct NewWindowRequest : public gc {
    // Absolute; empty when the page gave none.
    String* url;
    String* target;
    WindowFeatures features;
};

// The windows scripts opened, from the request until their first load
// starts. The embedder names one by its id, which is never used again, so a
// late call for a window that is gone finds nothing.
class NewWindowRegistry : public gc {
public:
    // More windows than this waiting for a container, per opener, and
    // window.open() returns null: a page must not be able to grow the
    // process without the embedder showing anything.
    static constexpr size_t maxWaitingWindowsPerOpener = 8;

    // The OnNewWindow handler's parameter.
    struct HandlerParam {
        NewWindowRequest* request;
        uintptr_t id;
        bool isAccepted;
    };

    static NewWindowRegistry* from(Starfish* starfish);

    // Asks the opener's embedder and creates the window. The window loads
    // url, if any, once a container adopted it.
    Optional<WebView*> open(Window* creator, NewWindowRequest* request,
                            Optional<ResourceURL*> url, ReferrerURL* referrer);

    // The embedder made a container for the window: gives the window's view
    // sized as the container asks. Empty when the window is gone or has its
    // container, or when the container renders another way than the view.
    // adopter names the embedder's call that made the container.
    Optional<WebView*> adopt(uintptr_t id, uintptr_t adopter,
                             StarfishRendererType type, uint32_t width,
                             uint32_t height, const ScreenInfo& info);
    // A container can still adopt the window.
    bool isWaiting(uintptr_t id);
    // The view of a window a container of adopter adopted, until
    // finishAdoption().
    Optional<WebView*> adoptedView(uintptr_t id, uintptr_t adopter);
    // Starts the first load of an adopted window.
    void finishAdoption(uintptr_t id);
    void discard(uintptr_t id);

    // The first load waits for the container, whose handlers and settings
    // must apply to it. A later request replaces the waiting one.
    void holdNavigation(WebView* view, ResourceURL* url, ReferrerURL* referrer);
    // window.close() of a window whose first load has not started. False
    // for any other window: its embedder is asked to close it.
    bool close(WebView* view);
    void willDestroy(WebView* view);

private:
    struct Entry : public gc {
        uintptr_t id;
        WebView* opener;
        // The Window whose script asked, while open() runs.
        Optional<Window*> creator;
        NewWindowRequest* request;
        // None until a container adopts the window, when the window was
        // opened with noopener.
        Optional<WebView*> view;
        Optional<ResourceURL*> url;
        ReferrerURL* referrer;
        // The call of the embedder whose container adopted the window; 0
        // while the window waits.
        uintptr_t adopter;
        // open() is still running; the load starts when it returns.
        bool isOpening;
        bool isAdoptionFinished;
        bool isClosing;
        // A script closed the window while its container was being set up.
        bool isCloseRequested;
        // url is a javascript: URL the opener gave, so it runs in the initial
        // document. One that another script set as the location meanwhile
        // must not: that script need not have the origin of the document.
        bool isScriptURLOfOpener;
    };

    Optional<Entry*> find(uintptr_t id);
    Optional<Entry*> find(WebView* view);
    void erase(Entry* entry);
    size_t waitingWindowCount(WebView* opener);
    void createView(Entry* entry, Renderer* renderer, const ScreenInfo& info);
    void startFirstLoad(Entry* entry);
    void destroyLater(Entry* entry);

    GCVector<Entry*> m_entries;
};

} // namespace Starfish

#endif
