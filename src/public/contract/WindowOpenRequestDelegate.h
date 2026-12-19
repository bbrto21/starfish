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

#ifndef __WindowOpenRequestDelegate__
#define __WindowOpenRequestDelegate__

#include "LWEDelegateConfig.h"

#include <string>

namespace LWEDelegate {

// A request for a new window as the implementation hands it to the API
// layer. It lives on the stack of the call that reports it, so neither side
// owns or deletes it. What a request can tell grows by appending a virtual.
class EXPORT_UNMANAGED_API WindowOpenRequest {
public:
    WindowOpenRequest() = default;
    virtual ~WindowOpenRequest() = default;

    virtual std::string GetURL() const = 0;
    virtual std::string GetTargetName() const = 0;
    virtual bool IsPopup() const = 0;
    virtual bool IsNoOpener() const = 0;
    virtual bool GetLeft(int& left) const = 0;
    virtual bool GetTop(int& top) const = 0;
    virtual bool GetWidth(int& width) const = 0;
    virtual bool GetHeight(int& height) const = 0;
};

} // namespace LWEDelegate

#endif
