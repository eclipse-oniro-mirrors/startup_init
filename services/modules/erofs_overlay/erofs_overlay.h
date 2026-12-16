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

#ifndef EROFS_OVERLAY_H
#define EROFS_OVERLAY_H

enum {
    OVERLAY_CLEANUP_INCOMPLETE = -2,
    OVERLAY_ERROR = -1,
    OVERLAY_OK = 0,
};

#ifdef __cplusplus
#if __cplusplus
extern "C" {
#endif
#endif

/* Prepare the F2FS store directory and verify the three-target overlay transaction.
 * OVERLAY_OK: disabled, store-only, or verified overlay view.
 * OVERLAY_ERROR: failure; new overlays rolled back, store/pre-existing mounts may remain.
 * OVERLAY_CLEANUP_INCOMPLETE: cleanup incomplete; no automatic retry in this boot. */
int ErofsOverlayBoot(void);

/* Republish the cached error/success after private persist parameters load.
 * No-op until a boot result was recorded; never retries filesystem operations. */
void ErofsOverlayPublishLastError(void);

#ifdef __cplusplus
#if __cplusplus
}
#endif
#endif

#endif  /* EROFS_OVERLAY_H */
