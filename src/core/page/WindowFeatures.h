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

#ifndef __StarfishWindowFeatures__
#define __StarfishWindowFeatures__

namespace Starfish {

class String;

// What the features argument of window.open() asks for.
// https://html.spec.whatwg.org/multipage/nav-history-apis.html#window-open-steps
struct WindowFeatures {
    static WindowFeatures parse(String* features);

    bool noopener = false;
    bool noreferrer = false;
    bool popup = false;
    // CSS pixels;
    // https://drafts.csswg.org/cssom-view/#the-features-argument-to-the-open()-method
    Optional<int> left;
    Optional<int> top;
    Optional<int> width;
    Optional<int> height;
};

} // namespace Starfish

#endif
