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

#include "le_loop.h"

static int g_taskAddFailure = 0;

static LE_STATUS TestAddTask(EventLoop *loop, BaseTask *task)
{
    if (g_taskAddFailure) {
        return LE_FAILURE;
    }
    return AddTask(loop, task);
}

#define AddTask TestAddTask
#include "../../../../services/loopevent/task/le_task.c"
#undef AddTask

BaseTask *TestCreateTaskWithAddFailure(
    const LoopHandle loop, int fd, const LE_BaseInfo *info, uint32_t size);

BaseTask *TestCreateTaskWithAddFailure(
    const LoopHandle loop, int fd, const LE_BaseInfo *info, uint32_t size)
{
    g_taskAddFailure = 1;
    BaseTask *task = CreateTask(loop, fd, info, size);
    g_taskAddFailure = 0;
    return task;
}
