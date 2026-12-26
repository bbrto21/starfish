/*
 * Copyright (c) 2020-present Samsung Electronics Co., Ltd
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
#include "WindowProxy.h"

#include "binding/CrossOriginObject.h"
#include "binding/ScriptBindingInstance.h"
#include "core/page/Window.h"

#include <EscargotPublic.h>

using namespace Escargot;

namespace Starfish {

WindowProxy::WindowProxy(Window* window)
    : ScriptWrappable(this)
{
    updateSource(window);
}

void WindowProxy::updateSource(Window* window)
{
    m_window = window;
    scriptObject()->setExtraData(m_window);
    m_window->scriptBindingInstance()->scriptContext()->setGlobalObjectProxy(
        scriptObject());
    m_object->asGlobalObjectProxyObject()->setTarget(
        window->scriptBindingInstance()->scriptContext()->globalObject());
}

void WindowProxy::init(ScriptBindingInstance* instance, void* domObjectPointer)
{
    Evaluator::execute(
        instance->scriptContext(),
        [](ExecutionStateRef* state, WindowProxy* self) -> ValueRef* {
            self->m_object =
                GlobalObjectProxyObjectRef::createWithCrossOriginHandler(
                    state, state->context()->globalObject(),
                    CrossOriginObject::windowHandler());
            return ValueRef::createUndefined();
        },
        this);

    postInit(instance);
}

ScriptBindingInstance* WindowProxy::scriptBindingInstance()
{
    return m_window->scriptBindingInstance();
}
} // namespace Starfish
