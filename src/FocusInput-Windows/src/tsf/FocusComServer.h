#ifndef FOCUS_TSF_FOCUS_COM_SERVER_H_
#define FOCUS_TSF_FOCUS_COM_SERVER_H_

#include <string>
#include <windows.h>

namespace focus {

void ModuleObjectCreated();
void ModuleObjectDestroyed();
std::wstring ModulePath();
HINSTANCE ModuleInstance();

}  // namespace focus

#endif  // FOCUS_TSF_FOCUS_COM_SERVER_H_
