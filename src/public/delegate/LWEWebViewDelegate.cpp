/*
 * Copyright (c) 2018-present Samsung Electronics Co., Ltd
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

#include "StarfishConfig.h"

#include "public/contract/LWEWebViewDelegate.h"

// The windowed WebView is implemented by the platform bridges in
// src/public/bridge/. Builds without one (embedders that only use
// WebContainer, headless builds, Windows, Android) get this stub so the public
// API library still links.
#if !defined(STARFISH_SHELL_X11) && !defined(STARFISH_SHELL_ECORE_X) &&   \
    !defined(STARFISH_SHELL_ECORE_WL2) && !defined(STARFISH_SHELL_EFL) && \
    !defined(STARFISH_SHELL_TCORE_WL) && !defined(PORT_WEBVIEW_BRIDGE_FLUTTER)

namespace LWEDelegate {

WebView* WebView::Create(void* win, unsigned x, unsigned y, unsigned width,
                         unsigned height, float devicePixelRatio,
                         const char* defaultFontName, const char* locale,
                         const char* timezoneID)
{
    // No windowed WebView in this build; use WebContainer instead.
    return nullptr;
}

} // namespace LWEDelegate
#endif

extern "C" {

uintptr_t LWEDelegate_WebView_Create(void* win, unsigned x, unsigned y,
                                     unsigned width, unsigned height,
                                     float devicePixelRatio,
                                     const char* defaultFontName,
                                     const char* locale, const char* timezoneID)
{
    return reinterpret_cast<uintptr_t>(
        LWEDelegate::WebView::Create(win, x, y, width, height, devicePixelRatio,
                                     defaultFontName, locale, timezoneID));
}
}
