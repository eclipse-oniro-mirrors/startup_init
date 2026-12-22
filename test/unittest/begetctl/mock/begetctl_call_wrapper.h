/*
 * Copyright (c) 2026 Huawei Device Co., Ltd.
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#ifndef INIT_BEGETCTL_CALL_WRAPPER_H
#define INIT_BEGETCTL_CALL_WRAPPER_H

// CFI/LTO can resolve direct calls before linker --wrap is applied.
#pragma redefine_extname SystemSetParameter __wrap_SystemSetParameter
#pragma redefine_extname SystemWaitParameter __wrap_SystemWaitParameter
#pragma redefine_extname SystemWriteParam __wrap_SystemWriteParam
#pragma redefine_extname SystemCheckParamExist __wrap_SystemCheckParamExist
#pragma redefine_extname SystemReadParam __wrap_SystemReadParam
#pragma redefine_extname SystemSaveParameters __wrap_SystemSaveParameters
#pragma redefine_extname InitDefaultNamespace __wrap_InitDefaultNamespace
#pragma redefine_extname InitSandboxWithName __wrap_InitSandboxWithName
#pragma redefine_extname DumpSandboxByName __wrap_DumpSandboxByName
#pragma redefine_extname PrepareSandbox __wrap_PrepareSandbox
#pragma redefine_extname EnterDefaultNamespace __wrap_EnterDefaultNamespace
#pragma redefine_extname CloseDefaultNamespace __wrap_CloseDefaultNamespace
#pragma redefine_extname EnterSandbox __wrap_EnterSandbox
#pragma redefine_extname CmdClientInit __wrap_CmdClientInit
#pragma redefine_extname InitPtyInterface __wrap_InitPtyInterface
#pragma redefine_extname LE_GetDefaultLoop __wrap_LE_GetDefaultLoop
#pragma redefine_extname LE_RunLoop __wrap_LE_RunLoop
#pragma redefine_extname LE_CloseLoop __wrap_LE_CloseLoop
#ifdef execve
#undef execve
#endif
#pragma redefine_extname execve __wrap_execve
#pragma redefine_extname calloc __wrap_calloc
#pragma redefine_extname strdup __wrap_strdup
#pragma redefine_extname strcpy_s __wrap_strcpy_s
#pragma redefine_extname memcpy_s __wrap_memcpy_s

#endif
